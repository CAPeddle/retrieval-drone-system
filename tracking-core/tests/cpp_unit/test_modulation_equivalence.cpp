// TRK-009d / U8: the sped-up laser detector must report exactly what the frozen
// reference reports, without a tolerance at the shipped window of 8 samples: 8-bit
// input keeps every sum an integer below 2^24 (or an eighth of one), which float holds
// without rounding, so evaluation order cannot matter. (The reference also adds taps of
// about 6e-17; they can only leave about 1e-13 where a sum is exactly zero.) At other
// windows the taps round; see OtherWindowLengths.
//
// Agreement on "no detection" proves little, so the synthetic tests require that
// detections or ambiguous windows really occurred.

#include "config.hpp"
#include "modulation_detector.hpp"
#include "modulation_detector_reference.hpp"
#include "modulation_fixture.hpp"

#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace mod = modulation_fixture;
using modulation_reference::ReferenceModulationDetector;
using tracking::LaserConfig;
using tracking::LaserObservation;
using tracking::ModulationDetector;

const tracking::Config& Shipped() {
    static const tracking::Config config =
        tracking::Config::load(TRACKING_CORE_CONFIG_TEMPLATE);
    return config;
}

// Any admitted pixels form an observation as long as they are one component.
LaserConfig AnyArea(LaserConfig laser = Shipped().laser) {
    laser.min_cluster_size_px = 1;
    laser.max_cluster_size_px = mod::kRows * mod::kCols;
    return laser;
}

// Both detectors side by side; every push compares everything they expose.
class Pair {
public:
    // `tolerance` is relative; the default demands equality.
    Pair(const LaserConfig& laser, int target_fps, cv::Size size, double tolerance = 0.0)
        : reference_(laser, target_fps, size.height, size.width),
          shipped_(laser, target_fps, size.height, size.width),
          tolerance_(tolerance) {}

    void push(const cv::Mat& frame, const tracking::FrameMetadata& meta) {
        reference_.push_frame(frame, meta);
        shipped_.push_frame(frame, meta);
        const std::optional<LaserObservation> want = reference_.detect();
        const std::optional<LaserObservation> got = shipped_.detect();
        SCOPED_TRACE(meta.sequence_number);
        ASSERT_EQ(got.has_value(), want.has_value());
        ASSERT_EQ(shipped_.ambiguous_detections(), reference_.ambiguous_detections());
        ASSERT_EQ(shipped_.flush_count(), reference_.flush_count());
        ASSERT_EQ(shipped_.grace_complete(), reference_.grace_complete());
        if (want.has_value()) {
            ++detections;
            expect_close(got->centroid_px.x, want->centroid_px.x);
            expect_close(got->centroid_px.y, want->centroid_px.y);
            expect_close(got->psd_power, want->psd_power);
            expect_close(got->purity, want->purity);
            EXPECT_EQ(got->peak_brightness, want->peak_brightness);
            EXPECT_EQ(got->cluster_area_px, want->cluster_area_px);
            EXPECT_EQ(got->capture_timestamp_ns, want->capture_timestamp_ns);
        }
    }

    void push_all(const std::vector<mod::Frame>& frames) {
        for (const mod::Frame& f : frames) {
            ASSERT_NO_FATAL_FAILURE(push(f.image, f.meta));
        }
    }

    std::uint64_t ambiguous() const { return reference_.ambiguous_detections(); }

    int detections = 0;

private:
    void expect_close(double got, double want) const {
        EXPECT_NEAR(got, want, tolerance_ * std::abs(want));
    }

    ReferenceModulationDetector reference_;
    ModulationDetector shipped_;
    double tolerance_;
};

Pair MakePair(const LaserConfig& laser) {
    return Pair(laser, Shipped().camera.target_fps, {mod::kCols, mod::kRows});
}

TEST(ModulationEquivalence, SyntheticScenes) {
    mod::DotSpec dot;
    dot.cx = 200.3;
    dot.cy = 240.7;
    dot.amplitude = 80.0;
    mod::DotSpec dim = dot;
    dim.amplitude = 24.0;
    mod::DotSpec corner = dot;  // clipped by two image borders
    corner.cx = 0.0;
    corner.cy = mod::kRows - 1.0;

    struct Scene {
        const char* name;
        std::vector<mod::Frame> frames;
        bool laser;
    };
    std::vector<Scene> scenes = {
        {"dot", mod::modulated_dot(1, dot, 20), true},
        {"dim dot", mod::modulated_dot(2, dim, 20), true},
        {"corner dot", mod::modulated_dot(3, corner, 20), true},
        {"fractional phase", mod::fractional_phase_dot(4, dot, 20), true},
        {"on-bin interferer", mod::on_bin_interferer(5, dot, 20, 45.0), true},
        {"clutter", mod::bright_clutter_scene(6, dim, 20), true},
        {"saturated", mod::saturated_dot(7, dot, 20), true},
        {"departing", mod::departing_dot(8, dot, 12, 24), true},
        {"step", mod::static_step(9, 10, 24), false},
        {"edge", mod::translating_edge(10, 24), false},
    };
    mod::inject_sequence_gap(scenes[0].frames, 9, 2);
    mod::inject_capture_stall(scenes[1].frames, 9, 2 * mod::kFramePeriodNs);
    scenes[2].frames[9].meta.wrapped = true;

    for (const Scene& scene : scenes) {
        for (const LaserConfig& laser : {Shipped().laser, AnyArea()}) {
            SCOPED_TRACE(scene.name);
            Pair pair = MakePair(laser);
            ASSERT_NO_FATAL_FAILURE(pair.push_all(scene.frames));
            EXPECT_EQ(pair.detections > 0, scene.laser);
        }
    }
}

// The loader accepts any whole window of 8 or more. Most of those taps are not whole
// numbers and the reference may use fused multiply-adds, so the last float digits can
// differ. This dot agrees to a relative 1e-5; dim signals on bright backgrounds lose more
// in either implementation (the AC power is a small difference of large sums), so a
// pixel sitting on a gate can fall the other way. Only the window of 8 is exact.
TEST(ModulationEquivalence, OtherWindowLengths) {
    for (const double freq_hz : {12.0, 10.0, 7.5, 5.0}) {  // windows of 10, 12, 16, 24
        SCOPED_TRACE(freq_hz);
        LaserConfig laser = Shipped().laser;
        laser.modulation_frequency_hz = freq_hz;
        mod::DotSpec dot;
        dot.amplitude = 80.0;
        dot.freq_hz = freq_hz;
        Pair pair(laser, Shipped().camera.target_fps, {mod::kCols, mod::kRows}, 1e-5);
        ASSERT_NO_FATAL_FAILURE(pair.push_all(mod::modulated_dot(15, dot, 32)));
        EXPECT_GT(pair.detections, 0);
    }
}

// The known leak (TRK-009d log): a dim step puts scattered pixels right on the purity
// gate. Those false admissions are existing behaviour and must not change here.
TEST(ModulationEquivalence, DimStepLeak) {
    std::uint64_t admitted = 0;
    for (unsigned seed = 0; seed < 6; ++seed) {
        SCOPED_TRACE(seed);
        Pair pair = MakePair(AnyArea());
        ASSERT_NO_FATAL_FAILURE(
            pair.push_all(mod::static_step(seed, 10, 20, 100.0, 136.0)));
        admitted += pair.ambiguous() + static_cast<std::uint64_t>(pair.detections);
    }
    EXPECT_GT(admitted, 0U) << "the scene no longer reaches the gate";
}

TEST(ModulationEquivalence, AmbiguousWindows) {
    mod::DotSpec dot;
    dot.cx = 200.0;
    dot.amplitude = 80.0;
    std::vector<mod::Frame> frames = mod::modulated_dot(11, dot, 16);
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (mod::square_on(15.0, 0.0, static_cast<int>(i))) {
            cv::circle(frames[i].image, {500, 100}, 5, cv::Scalar(120), cv::FILLED);
        }
    }
    Pair pair = MakePair(Shipped().laser);
    ASSERT_NO_FATAL_FAILURE(pair.push_all(frames));
    EXPECT_GT(pair.ambiguous(), 0U);
}

// Each pixel is its own experiment: in a 1x1 image an observation IS that pixel's
// gate decision, and it carries the pixel's power, purity and brightness. This is the
// test that notices a gate moved by one unit; whole scenes sit far from the edge.
TEST(ModulationEquivalence, SinglePixelGates) {
    cv::RNG rng(12);
    const LaserConfig laser = AnyArea();
    Pair pair(laser, Shipped().camera.target_fps, {1, 1});
    cv::Mat pixel(1, 1, CV_8UC1);
    int evaluated = 0;
    const auto push = [&](int value) {
        pixel.at<std::uint8_t>(0, 0) = static_cast<std::uint8_t>(value);
        pair.push(pixel, mod::detail::make_meta(static_cast<std::uint64_t>(evaluated),
                                                evaluated * mod::kFramePeriodNs));
        ++evaluated;
    };
    // Re = 50, Im = 0 and Re = 30, Im = 40 both land on the shipped floor of 2500.
    ASSERT_DOUBLE_EQ(laser.psd_power_min, 2500.0);
    for (const std::vector<int>& window :
         {std::vector<int>{125, 100, 100, 100, 125, 100, 100, 100},
          std::vector<int>{126, 100, 100, 100, 125, 100, 100, 100},
          std::vector<int>{115, 80, 100, 100, 115, 80, 100, 100},
          std::vector<int>{0, 0, 0, 0, 0, 0, 0, 0},
          // Re is exactly zero, so which frames count as ON (and so the brightness)
          // hangs on the 6e-17 taps.
          std::vector<int>{170, 76, 137, 166, 100, 23, 133, 136},
          std::vector<int>{255, 255, 0, 0, 255, 255, 0, 0}}) {
        for (const int value : window) {
            ASSERT_NO_FATAL_FAILURE(push(value));
        }
    }
    // A square wave whose strength and noise wander across both gates.
    for (int run = 0; run < 4000; ++run) {
        const int base = rng.uniform(0, 200);
        const int amplitude = rng.uniform(0, 60);
        const double sigma = rng.uniform(0.0, 25.0);
        for (int i = 0; i < 12; ++i) {
            const double v = base + (i % 4 < 2 ? amplitude : 0) + rng.gaussian(sigma);
            ASSERT_NO_FATAL_FAILURE(push(cv::saturate_cast<std::uint8_t>(v)));
        }
    }
    EXPECT_GT(pair.detections, evaluated / 10);
    EXPECT_LT(pair.detections, evaluated * 9 / 10);
}

// Two lone pixels on the left border. cv::boundingRect (OpenCV 4.6) loses the second one
// at widths that are not a multiple of 4, which would turn this ambiguous window into a
// detection: the unsafe direction.
TEST(ModulationEquivalence, BorderPixelsAtOddWidths) {
    for (const int width : {5, 6, 7, 641, 642, 643}) {
        for (const int first : {0, width - 3}) {
            SCOPED_TRACE(width);
            SCOPED_TRACE(first);
            Pair pair(AnyArea(), Shipped().camera.target_fps, {width, 10});
            for (int i = 0; i < 8; ++i) {
                cv::Mat frame(10, width, CV_8UC1, cv::Scalar(100));
                if (mod::square_on(15.0, 0.0, i)) {
                    frame.at<std::uint8_t>(9, first) = 160;
                    frame.at<std::uint8_t>(9, first + 2) = 160;
                }
                ASSERT_NO_FATAL_FAILURE(
                    pair.push(frame, mod::detail::make_meta(static_cast<std::uint64_t>(i),
                                                            i * mod::kFramePeriodNs)));
            }
            EXPECT_EQ(pair.ambiguous(), 1U);
        }
    }
}

// Small random images, so the closing and the labelling see every kind of ragged
// cluster, including ones that touch the borders.
TEST(ModulationEquivalence, RaggedClusters) {
    cv::RNG rng(13);
    LaserConfig laser = AnyArea();
    laser.psd_power_min = 4000.0;
    int detections = 0;
    std::uint64_t ambiguous = 0;
    for (int run = 0; run < 300; ++run) {
        SCOPED_TRACE(run);
        const cv::Size size(rng.uniform(1, 14), rng.uniform(1, 14));
        Pair pair(laser, Shipped().camera.target_fps, size);
        cv::Mat lit(size, CV_8UC1);
        rng.fill(lit, cv::RNG::UNIFORM, 0, 100);
        const cv::Mat on = lit < rng.uniform(5, 95);
        for (int i = 0; i < 10; ++i) {
            cv::Mat frame(size, CV_8UC1);
            rng.fill(frame, cv::RNG::NORMAL, 100.0, 4.0);
            if (i % 4 < 2) {
                cv::add(frame, 40, frame, on);
            }
            cv::Mat bgr;
            cv::cvtColor(frame, bgr, cv::COLOR_GRAY2BGR);
            ASSERT_NO_FATAL_FAILURE(
                pair.push(run % 2 == 0 ? frame : bgr,
                          mod::detail::make_meta(static_cast<std::uint64_t>(i),
                                                 i * mod::kFramePeriodNs)));
        }
        detections += pair.detections;
        ambiguous += pair.ambiguous();
    }
    EXPECT_GT(detections, 100);
    EXPECT_GT(ambiguous, 100U);
}

// Real colour input: the grey conversion is part of the detector.
TEST(ModulationEquivalence, ColourInput) {
    cv::RNG rng(14);
    Pair pair = MakePair(AnyArea());
    for (int i = 0; i < 16; ++i) {
        cv::Mat frame(mod::kRows, mod::kCols, CV_8UC3);
        rng.fill(frame, cv::RNG::NORMAL, cv::Scalar(60, 90, 120), cv::Scalar(3, 3, 3));
        if (mod::square_on(15.0, 0.0, i)) {
            cv::circle(frame, {321, 123}, 6, cv::Scalar(70, 100, 240), cv::FILLED);
        }
        ASSERT_NO_FATAL_FAILURE(
            pair.push(frame, mod::detail::make_meta(static_cast<std::uint64_t>(i),
                                                    i * mod::kFramePeriodNs)));
    }
    EXPECT_GT(pair.detections, 0);
}

// The recorded clips, where they exist (tools/pi5-remote-test.sh sets the variable).
TEST(ModulationEquivalence, RecordedClips) {
    const char* dir = std::getenv("TRACKING_REPLAY_DIR");
    if (dir == nullptr) {
        GTEST_SKIP() << "TRACKING_REPLAY_DIR unset — recordings live on the Pi 5";
    }
    int clips = 0;
    std::uint64_t admitted_windows = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".avi") {
            continue;
        }
        SCOPED_TRACE(entry.path().filename().string());
        cv::VideoCapture capture(entry.path().string());
        cv::Mat frame;
        if (!capture.read(frame)) {
            continue;
        }
        ++clips;
        Pair shipped(Shipped().laser, Shipped().camera.target_fps, frame.size());
        // No clip holds a laser, so the shipped gates only show agreement on silence.
        // With the gates almost open, sensor noise supplies the admitted pixels.
        LaserConfig open_gates = AnyArea();
        open_gates.psd_power_min = 50.0;
        open_gates.psd_purity_min = 0.41;
        Pair any_area(open_gates, Shipped().camera.target_fps, frame.size());
        std::uint64_t i = 0;
        do {
            const tracking::FrameMetadata meta =
                mod::detail::make_meta(i, static_cast<std::int64_t>(i) * mod::kFramePeriodNs);
            ASSERT_NO_FATAL_FAILURE(shipped.push(frame, meta));
            ASSERT_NO_FATAL_FAILURE(any_area.push(frame, meta));
            ++i;
        } while (capture.read(frame));
        admitted_windows +=
            any_area.ambiguous() + static_cast<std::uint64_t>(any_area.detections);
    }
    RecordProperty("admitted_windows", std::to_string(admitted_windows));
    EXPECT_GT(clips, 0) << "no readable clip in " << dir;
    EXPECT_GT(admitted_windows, 0U) << "the clips only showed agreement on silence";
}

}  // namespace
