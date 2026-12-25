#include "modulation_detector.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tracking {

namespace {

// Small floor on per-pixel AC power so the purity ratio never divides by ~0 on a
// flat region. A flat region has near-zero bin power too, so it fails the power
// gate regardless — the floor only prevents inf/NaN, it does not admit anything.
constexpr float kAcFloor = 1e-3F;

// Correlation taps below this are zero in exact arithmetic: std::cos(pi/2) returns
// about 6e-17, so comparing with 0.0 would skip almost none of them.
constexpr float kZeroTap = 1e-6F;

// Hot loops: kept free of branches and calls so that the compiler can vectorise them.

void add_scaled(const std::uint8_t* samples, float coef, float* acc, int cols) {
    for (int x = 0; x < cols; ++x) {
        acc[x] += coef * static_cast<float>(samples[x]);
    }
}

void add_sums(const std::uint8_t* samples, int* sum, int* sumsq, int cols) {
    for (int x = 0; x < cols; ++x) {
        const int v = samples[x];
        sum[x] += v;
        sumsq[x] += v * v;
    }
}

// AC power = sum(x^2) - sum(x)^2 / N, floored so the purity ratio stays finite.
inline float ac_power(int sum, int sumsq, float inv_window) {
    const float s = static_cast<float>(sum);
    return std::max(static_cast<float>(sumsq) - s * s * inv_window, kAcFloor);
}

// Smallest box holding every set pixel of a 0/255 mask, empty if there is none. Not
// cv::boundingRect: OpenCV 4.6 loses set pixels in the first columns of a mask whose
// width is not a multiple of 4, and a lost cluster could hide an ambiguity (KTD-6).
cv::Rect admitted_bounds(const cv::Mat& mask) {
    int left = mask.cols;
    int right = -1;
    int top = -1;
    int bottom = -1;
    for (int y = 0; y < mask.rows; ++y) {
        const std::uint8_t* row = mask.ptr<std::uint8_t>(y);
        const void* first = std::memchr(row, 255, static_cast<std::size_t>(mask.cols));
        if (first == nullptr) {
            continue;
        }
        const int first_x = static_cast<int>(static_cast<const std::uint8_t*>(first) - row);
        left = std::min(left, first_x);
        right = std::max(right, first_x);
        for (int x = mask.cols - 1; x > right; --x) {
            if (row[x] != 0) {
                right = x;
            }
        }
        top = top < 0 ? y : top;
        bottom = y;
    }
    return right < 0 ? cv::Rect() : cv::Rect(left, top, right - left + 1, bottom - top + 1);
}

}  // namespace

Observation to_observation(const LaserObservation& laser) {
    Observation obs;
    obs.type = ObjectType::Laser;
    obs.centroid_px = laser.centroid_px;
    obs.radius_px = std::sqrt(laser.cluster_area_px / CV_PI);
    obs.capture_timestamp_ns = laser.capture_timestamp_ns;
    return obs;
}

ModulationDetector::ModulationDetector(const LaserConfig& config, int target_fps,
                                       int rows, int cols)
    : config_(config) {
    // Window and cadence derive from the capture rate and modulation frequency;
    // config load has already validated the ratio is integral and >= 8 (KTD-1),
    // so the rounding here is exact.
    window_ = static_cast<int>(std::lround(2.0 * target_fps / config.modulation_frequency_hz));
    frames_per_cycle_ =
        static_cast<int>(std::lround(target_fps / config.modulation_frequency_hz));
    detection_start_ = std::max(config.grace_period_cycles * frames_per_cycle_, window_);
    gap_ceiling_ns_ =
        static_cast<std::int64_t>(1.5 * 1.0e9 / static_cast<double>(target_fps));
    // Normalised two-sided purity is 2*|X2|^2 / (N * AC). Comparing the raw ratio
    // |X2|^2 / AC against psd_purity_min * N / 2 is the same test without scaling
    // the whole purity map each frame.
    purity_ratio_threshold_ = static_cast<float>(config.psd_purity_min * window_ / 2.0);
    power_threshold_ = static_cast<float>(config.psd_power_min);

    // Modulation sits at bin 2 of the window (two periods by construction), so
    // the per-frame rotation is exp(-j * 2pi * 2 * n / N). At N=8 this is the
    // four-phase set {1, -j, -1, j, ...}; computing the general coefficients keeps
    // the code correct for any validated N without a complex library.
    coef_cos_.resize(window_);
    coef_negsin_.resize(window_);
    for (int n = 0; n < window_; ++n) {
        const double theta = 2.0 * CV_PI * 2.0 * n / window_;
        coef_cos_[n] = static_cast<float>(std::cos(theta));
        coef_negsin_[n] = static_cast<float>(-std::sin(theta));
    }

    ring_.resize(window_);
    for (cv::Mat& slot : ring_) {
        slot.create(rows, cols, CV_8UC1);
    }
    re_.resize(cols);
    im_.resize(cols);
    sum_.resize(cols);
    sumsq_.resize(cols);
    power_.create(rows, cols, CV_32F);
    mask_.create(rows, cols, CV_8UC1);
    labels_.create(rows, cols, CV_32S);
    morph_kernel_ = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
}

void ModulationDetector::flush() {
    fill_ = 0;
    write_index_ = 0;
    have_last_ = false;
    ++flushes_;
}

void ModulationDetector::push_frame(const cv::Mat& frame, const FrameMetadata& metadata) {
    // correlate() walks raw rows of the window, so a frame of another shape must not
    // get into it. Dropping one leaves a hole, so the window it interrupts goes too.
    // rows and cols rather than size(), which is not defined for more than 2 dimensions.
    if (frame.rows != mask_.rows || frame.cols != mask_.cols ||
        (frame.type() != CV_8UC1 && frame.type() != CV_8UC3)) {
        ++dropped_;
        if (have_last_) {
            flush();
        }
        return;
    }

    // Window integrity (KTD-3): the window is only valid over contiguous admitted
    // frames with no oversized inter-frame capture gap. A break flushes so a
    // window can never span a discontinuity. A replay wrap has to be checked by its
    // marker: the capture thread keeps sequence numbers and timestamps continuous
    // across the loop restart, so neither other check can see it.
    if (have_last_) {
        const bool window_intact =
            !metadata.wrapped &&
            metadata.sequence_number == last_sequence_ + 1 &&
            metadata.capture_timestamp_ns >= last_timestamp_ns_ &&
            (metadata.capture_timestamp_ns - last_timestamp_ns_) <= gap_ceiling_ns_;
        if (!window_intact) {
            flush();
        }
    }

    if (frame.channels() == 3) {
        cv::cvtColor(frame, ring_[write_index_], cv::COLOR_BGR2GRAY);
    } else {
        frame.copyTo(ring_[write_index_]);
    }
    write_index_ = (write_index_ + 1) % window_;
    if (fill_ < detection_start_) {
        ++fill_;  // saturates at detection_start_; only the >= comparisons matter
    }
    have_last_ = true;
    last_sequence_ = metadata.sequence_number;
    last_timestamp_ns_ = metadata.capture_timestamp_ns;
}

std::optional<LaserObservation> ModulationDetector::detect() {
    if (fill_ < detection_start_) {
        return std::nullopt;  // window not full / grace not complete (KTD-7)
    }
    correlate();
    return extract();
}

void ModulationDetector::correlate() {
    const int cols = mask_.cols;
    const float inv_window = 1.0F / static_cast<float>(window_);
    for (int y = 0; y < mask_.rows; ++y) {
        std::fill(re_.begin(), re_.end(), 0.0F);
        std::fill(im_.begin(), im_.end(), 0.0F);
        std::fill(sum_.begin(), sum_.end(), 0);
        std::fill(sumsq_.begin(), sumsq_.end(), 0);
        for (int n = 0; n < window_; ++n) {
            const std::uint8_t* samples = window_frame(n).ptr<std::uint8_t>(y);
            if (std::abs(coef_cos_[n]) > kZeroTap) {
                add_scaled(samples, coef_cos_[n], re_.data(), cols);
            }
            if (std::abs(coef_negsin_[n]) > kZeroTap) {
                add_scaled(samples, coef_negsin_[n], im_.data(), cols);
            }
            add_sums(samples, sum_.data(), sumsq_.data(), cols);
        }

        // KTD-2 dual gate: power must EXCEED the floor AND the raw purity ratio must
        // exceed purity_min*N/2 (R2 "exceeds" — a pixel exactly at a floor fails, the
        // conservative direction for a safety detector).
        const float* re = re_.data();
        const float* im = im_.data();
        const int* sum = sum_.data();
        const int* sumsq = sumsq_.data();
        const float power_threshold = power_threshold_;
        const float ratio_threshold = purity_ratio_threshold_;
        float* power_row = power_.ptr<float>(y);
        std::uint8_t* mask_row = mask_.ptr<std::uint8_t>(y);
        for (int x = 0; x < cols; ++x) {
            const float power = re[x] * re[x] + im[x] * im[x];  // |X2|^2
            const float ratio = power / ac_power(sum[x], sumsq[x], inv_window);
            power_row[x] = power;
            mask_row[x] = ((power > power_threshold) & (ratio > ratio_threshold)) ? 255 : 0;
        }
    }
}

std::optional<LaserObservation> ModulationDetector::extract() {
    // Closing and labelling only need the admitted pixels' bounding box. A closing
    // never grows past that box; the margin of 2 gives the 3x3 dilation and erosion
    // the empty surroundings they would have seen in the full frame.
    const cv::Rect admitted = admitted_bounds(mask_);
    if (admitted.empty()) {
        return std::nullopt;
    }
    const cv::Rect roi = cv::Rect(admitted.x - 2, admitted.y - 2, admitted.width + 4,
                                  admitted.height + 4) &
                         cv::Rect(0, 0, mask_.cols, mask_.rows);
    cv::Mat mask = mask_(roi);
    cv::Mat labels = labels_(roi);  // a view of the right size, so nothing is allocated
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, morph_kernel_);

    const int ncomp =
        cv::connectedComponentsWithStats(mask, labels, stats_, centroids_, 8, CV_32S);

    // Area-filter survivors. Fail closed on more than one (KTD-6): a modulated
    // specular ghost is indistinguishable by PSD (R-04), so ambiguity is unsafe.
    int survivor = -1;
    int survivor_count = 0;
    for (int label = 1; label < ncomp; ++label) {
        const int area = stats_.at<int>(label, cv::CC_STAT_AREA);
        if (area < config_.min_cluster_size_px || area > config_.max_cluster_size_px) {
            continue;
        }
        ++survivor_count;
        survivor = label;
    }
    if (survivor_count == 0) {
        return std::nullopt;
    }
    if (survivor_count > 1) {
        ++ambiguous_;
        return std::nullopt;
    }

    // Single survivor: PSD-power-weighted sub-pixel centroid over the component,
    // and the peak-power pixel for phase / purity / brightness.
    const int left = roi.x + stats_.at<int>(survivor, cv::CC_STAT_LEFT);
    const int top = roi.y + stats_.at<int>(survivor, cv::CC_STAT_TOP);
    const int width = stats_.at<int>(survivor, cv::CC_STAT_WIDTH);
    const int height = stats_.at<int>(survivor, cv::CC_STAT_HEIGHT);

    double weight_sum = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    double peak_power = 0.0;
    int peak_x = left;
    int peak_y = top;
    for (int y = top; y < top + height; ++y) {
        const int* lrow = labels_.ptr<int>(y);
        const float* prow = power_.ptr<float>(y);
        for (int x = left; x < left + width; ++x) {
            if (lrow[x] != survivor) {
                continue;
            }
            const double p = prow[x];
            weight_sum += p;
            cx += p * x;
            cy += p * y;
            if (p > peak_power) {
                peak_power = p;
                peak_x = x;
                peak_y = y;
            }
        }
    }

    LaserObservation obs;
    if (weight_sum > 0.0) {
        obs.centroid_px = cv::Point2f(static_cast<float>(cx / weight_sum),
                                      static_cast<float>(cy / weight_sum));
    } else {  // degenerate (all-zero power in the component) — fall back to CC centroid
        obs.centroid_px =
            cv::Point2f(static_cast<float>(roi.x + centroids_.at<double>(survivor, 0)),
                        static_cast<float>(roi.y + centroids_.at<double>(survivor, 1)));
    }
    // correlate() keeps only the power, so redo the peak pixel's other sums. All taps
    // are added here, the near-zero ones too: they settle the phase of a signal in exact
    // quadrature, and with it which frames count as ON below.
    float re = 0.0F;
    float im = 0.0F;
    int sum = 0;
    int sumsq = 0;
    for (int n = 0; n < window_; ++n) {
        const std::uint8_t* sample = window_frame(n).ptr<std::uint8_t>(peak_y) + peak_x;
        add_scaled(sample, coef_cos_[n], &re, 1);
        add_scaled(sample, coef_negsin_[n], &im, 1);
        add_sums(sample, &sum, &sumsq, 1);
    }
    const float ac = ac_power(sum, sumsq, 1.0F / static_cast<float>(window_));
    obs.psd_power = peak_power;
    obs.purity = 2.0 * peak_power / (window_ * static_cast<double>(ac));
    obs.cluster_area_px = static_cast<double>(stats_.at<int>(survivor, cv::CC_STAT_AREA));
    obs.capture_timestamp_ns = last_timestamp_ns_;

    // Peak brightness over the ON frames only (the latest frame is dark half the
    // time). The bin-2 reconstruction at the peak pixel is proportional to
    // cos(2pi*2*n/N + arg(X2)); frames where that is positive are the ON phase.
    const double phase = std::atan2(static_cast<double>(im), static_cast<double>(re));
    double peak_brightness = 0.0;
    for (int n = 0; n < window_; ++n) {
        if (std::cos(2.0 * CV_PI * 2.0 * n / window_ + phase) <= 0.0) {
            continue;
        }
        const double v = window_frame(n).at<std::uint8_t>(peak_y, peak_x);
        peak_brightness = std::max(peak_brightness, v);
    }
    obs.peak_brightness = peak_brightness;
    return obs;
}

}  // namespace tracking
