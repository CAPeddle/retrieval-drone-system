// TRK-009b/c (U3/U4/U5): ModulationDetector unit + rejection suite. Drives the
// detector with the shared synthetic modulation fixture (U1). The rejection
// scenarios (step at every offset, translating edge, off-bin interferer) are
// first-class gates: the two-period window plus the purity floor must produce
// ZERO detections on any transient a naive single-period detector would fire on
// (KTD-1). Thresholds and frame rate come from the shipped tracking_core.yaml, never
// from numbers repeated here: they are provisional (R14), and re-deriving them must
// re-run this suite against the new values.

#include "config.hpp"
#include "modulation_detector.hpp"
#include "modulation_fixture.hpp"

#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <optional>
#include <vector>

namespace {

using modulation_fixture::DotSpec;
using modulation_fixture::Frame;
using tracking::LaserObservation;
using tracking::ModulationDetector;

constexpr int kRows = modulation_fixture::kRows;
constexpr int kCols = modulation_fixture::kCols;

const tracking::Config& Shipped() {
    static const tracking::Config config =
        tracking::Config::load(TRACKING_CORE_CONFIG_TEMPLATE);
    return config;
}

ModulationDetector MakeDetector(const tracking::LaserConfig& laser = Shipped().laser) {
    return ModulationDetector(laser, Shipped().camera.target_fps, kRows, kCols);
}

// Dot amplitude whose centre power is `factor` times the shipped power floor. A
// two-period 50/50 square wave of amplitude a carries |X2|^2 = 8 a^2 at N = 8.
double AmplitudeAtPowerFloorTimes(double factor) {
    return std::sqrt(factor * Shipped().laser.psd_power_min / 8.0);
}

// Pushes every frame and records detect() after each — the per-frame sliding
// window the live loop drives.
std::vector<std::optional<LaserObservation>> RunDetector(ModulationDetector& d,
                                                 const std::vector<Frame>& frames) {
    std::vector<std::optional<LaserObservation>> out;
    out.reserve(frames.size());
    for (const Frame& f : frames) {
        d.push_frame(f.image, f.meta);
        out.push_back(d.detect());
    }
    return out;
}

int CountDetections(const std::vector<std::optional<LaserObservation>>& r) {
    int n = 0;
    for (const auto& o : r) {
        if (o.has_value()) {
            ++n;
        }
    }
    return n;
}

// Rejection means nothing was admitted at all, not that something was admitted and
// then discarded: the area cap is lifted to the whole frame so it cannot absorb a
// mass admission, and zero ambiguity is required so scattered leakage cannot pass
// as fail-closed.
void ExpectNothingAdmitted(const std::vector<Frame>& frames) {
    tracking::LaserConfig cfg = Shipped().laser;
    cfg.max_cluster_size_px = kRows * kCols;
    ModulationDetector d = MakeDetector(cfg);
    EXPECT_EQ(CountDetections(RunDetector(d, frames)), 0);
    EXPECT_EQ(d.ambiguous_detections(), 0u);
    EXPECT_TRUE(d.grace_complete()) << "no window was ever evaluated";
}

// A synchronized second disc painted onto ON frames — a second modulated cluster
// for the fail-closed test. Painted opaque so it forms its own component.
void PaintSecondDot(std::vector<Frame>& frames, cv::Point centre, int radius,
                    int value, double freq) {
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (modulation_fixture::square_on(freq, 0.0, static_cast<int>(i))) {
            cv::circle(frames[i].image, centre, radius, cv::Scalar(value), -1);
        }
    }
}

// ─── U3: detection and rejection ─────────────────────────────────────────────

TEST(ModulationDetector, ShippedFrameRateMatchesTheFixture) {
    // The fixture samples its square waves at a fixed rate. If the shipped capture
    // rate moves, every sequence below stops representing 15 Hz.
    EXPECT_DOUBLE_EQ(Shipped().camera.target_fps, modulation_fixture::kFps);
}

TEST(ModulationDetector, DetectsTrueModulatedDot) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::modulated_dot(1, spec, 16));

    ASSERT_GT(CountDetections(r), 0);
    // Steady-state window (frame 15) must place the dot at ground truth.
    ASSERT_TRUE(r[15].has_value());
    EXPECT_NEAR(r[15]->centroid_px.x, spec.cx, 1.0);
    EXPECT_NEAR(r[15]->centroid_px.y, spec.cy, 1.0);
    // A clean on-bin tone scores purity 1 and carries 8 a^2 at the dot centre.
    EXPECT_NEAR(r[15]->purity, 1.0, 0.05);
    EXPECT_NEAR(r[15]->psd_power / (8.0 * spec.amplitude * spec.amplitude), 1.0, 0.25);
}

TEST(ModulationDetector, ColourFramesDetectTheSameAsGray) {
    // The camera path delivers BGR; every other test here feeds single-channel.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(1, spec, 8);
    ModulationDetector gray = MakeDetector();
    const auto expected = RunDetector(gray, frames).back();
    for (Frame& f : frames) {
        cv::cvtColor(f.image, f.image, cv::COLOR_GRAY2BGR);
    }
    ModulationDetector colour = MakeDetector();
    const auto actual = RunDetector(colour, frames).back();

    ASSERT_TRUE(expected.has_value());
    ASSERT_TRUE(actual.has_value());
    EXPECT_EQ(actual->centroid_px, expected->centroid_px);
    EXPECT_DOUBLE_EQ(actual->psd_power, expected->psd_power);
}

TEST(ModulationDetector, FindsDimDotBesideBrighterStaticBlob) {
    // ADR-005: the brightest pixel is not the laser. A brightness prefilter would
    // lock onto the saturated blob and miss the dot.
    DotSpec dim;
    dim.cx = 200.0;
    dim.cy = 240.0;
    dim.amplitude = AmplitudeAtPowerFloorTimes(2.9);
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::bright_clutter_scene(19, dim, 16));
    ASSERT_TRUE(r[15].has_value());
    EXPECT_NEAR(r[15]->centroid_px.x, dim.cx, 1.0);
    EXPECT_NEAR(r[15]->centroid_px.y, dim.cy, 1.0);
}

TEST(ModulationDetector, NoOutputBeforeGraceComplete) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::modulated_dot(1, spec, 16));
    // detection_start == 8: no observation is possible before the 8th push.
    for (int i = 0; i < 7; ++i) {
        EXPECT_FALSE(r[i].has_value()) << "frame " << i << " fired before grace complete";
    }
    EXPECT_EQ(d.window_length(), 8);
    EXPECT_EQ(d.detection_start(), 8);
}

TEST(ModulationDetector, RejectsStaticScene) {
    // static_step with an offset beyond the clip is a constant field — no
    // modulation, no detection.
    ExpectNothingAdmitted(modulation_fixture::static_step(2, /*offset=*/100, 16));
}

TEST(ModulationDetector, RejectsThirtyHzAlternation) {
    // 30 Hz at 60 fps alternates every frame -> bin 4, zero power at the
    // modulation bin (bin 2).
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    spec.freq_hz = 30.0;
    ExpectNothingAdmitted(modulation_fixture::modulated_dot(3, spec, 16));
}

TEST(ModulationDetector, RejectsStepAtEveryWindowOffset) {
    // The KTD-1 gate: a single luminance step, wherever it lands in the window,
    // must never be admitted. Sliding the window across the step at each start
    // offset places the transition at every in-window position. This holds for the
    // fixture's 78-level step; ambient changes close to the power floor do leak
    // (LaserDetectorChain.DimLuminanceStep... and RepeatingDimFlash...).
    for (int offset = 8; offset <= 16; ++offset) {
        SCOPED_TRACE(offset);
        ExpectNothingAdmitted(modulation_fixture::static_step(4, offset, 24));
    }
}

TEST(ModulationDetector, RejectsTranslatingEdge) {
    ExpectNothingAdmitted(modulation_fixture::translating_edge(5, 16));
}

TEST(ModulationDetector, RejectsOffFrequencyInterferer) {
    // 20 Hz decoheres across two 15 Hz periods -> fails the purity gate.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ExpectNothingAdmitted(modulation_fixture::off_frequency_dot(6, spec, 16, 20.0));
}

TEST(ModulationDetector, DimDotAtFloorBoundary) {
    DotSpec below;
    below.cx = 200.0;
    below.cy = 240.0;
    below.amplitude = AmplitudeAtPowerFloorTimes(0.6);
    ModulationDetector d_below = MakeDetector();
    EXPECT_EQ(CountDetections(RunDetector(d_below, modulation_fixture::modulated_dot(7, below, 16))), 0);

    DotSpec above = below;
    above.amplitude = AmplitudeAtPowerFloorTimes(2.9);
    ModulationDetector d_above = MakeDetector();
    EXPECT_GT(CountDetections(RunDetector(d_above, modulation_fixture::modulated_dot(7, above, 16))), 0);
}

TEST(ModulationDetector, DetectsFractionalPhaseDot) {
    // Worst-case edge-in-exposure schedule [a,a/2,0,a/2] — ~3 dB down but still a
    // clean on-bin tone, so it must detect at the provisional thresholds (R3).
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 100.0;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::fractional_phase_dot(8, spec, 16));
    EXPECT_GT(CountDetections(r), 0);
}

TEST(ModulationDetector, DetectsOnBinInterfererAsExpected) {
    // 45 Hz aliases onto the 15 Hz bin: DETECTED is the correct behaviour (R3),
    // recorded as a residual exposure in the ADR-005 amendment (U9).
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::on_bin_interferer(9, spec, 16, 45.0));
    EXPECT_GT(CountDetections(r), 0);
}

// ─── U3: window-integrity discipline (KTD-3) ─────────────────────────────────

TEST(ModulationDetector, SequenceGapFlushesAndRefills) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(10, spec, 16);
    modulation_fixture::inject_sequence_gap(frames, /*at_index=*/8, /*missing=*/3);

    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, frames);
    EXPECT_GE(d.flush_count(), 1u);
    // The push at frame 8 breaks contiguity -> flush; the next full window is
    // frames 8..15, so detection cannot resume until frame 15.
    for (int i = 8; i <= 14; ++i) {
        EXPECT_FALSE(r[i].has_value()) << "frame " << i << " fired during refill";
    }
    EXPECT_TRUE(r[15].has_value());
}

TEST(ModulationDetector, SequenceGapAloneFlushes) {
    // A dropped frame whose timestamps still look nominal. inject_sequence_gap also
    // moves the clock, so there the gap ceiling would hide a missing sequence check.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(10, spec, 16);
    for (std::size_t i = 8; i < frames.size(); ++i) {
        ++frames[i].meta.sequence_number;
    }
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, frames);
    EXPECT_EQ(d.flush_count(), 1u);
    for (int i = 8; i <= 14; ++i) {
        EXPECT_FALSE(r[i].has_value()) << "frame " << i << " fired during refill";
    }
    EXPECT_TRUE(r[15].has_value());
}

TEST(ModulationDetector, CaptureGapOverCeilingFlushes) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(11, spec, 16);
    // A 2x-period stall at frame 8 exceeds the 1.5x gap ceiling.
    modulation_fixture::inject_capture_stall(frames, /*at_index=*/8,
                                             2 * modulation_fixture::kFramePeriodNs);
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, frames);
    EXPECT_GE(d.flush_count(), 1u);
    for (int i = 8; i <= 14; ++i) {
        EXPECT_FALSE(r[i].has_value()) << "frame " << i << " fired during refill";
    }
    EXPECT_TRUE(r[15].has_value());
}

// Frames the detector was not built for. The correlation reads raw rows, so a smaller
// one in the window would be read out of bounds.
std::vector<cv::Mat> FramesOfAnotherShape() {
    const int three_dims[] = {kRows, kCols, 2};
    return {cv::Mat(kRows / 2, kCols, CV_8UC1, cv::Scalar(0)),
            cv::Mat(kRows, kCols / 2, CV_8UC3, cv::Scalar::all(0)),
            cv::Mat(kRows, kCols, CV_16UC1, cv::Scalar(0)),
            cv::Mat(kRows, kCols, CV_8UC4, cv::Scalar::all(0)),
            cv::Mat(3, three_dims, CV_8UC1, cv::Scalar(0)),
            cv::Mat()};
}

TEST(ModulationDetector, WrongShapedFrameIsDroppedAndStartsANewWindow) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    const auto frames = modulation_fixture::modulated_dot(10, spec, 24);

    for (const cv::Mat& bad : FramesOfAnotherShape()) {
        SCOPED_TRACE(testing::Message() << "dims " << bad.dims << ", " << bad.rows << "x"
                                        << bad.cols << ", type " << bad.type());
        ModulationDetector d = MakeDetector();
        ASSERT_TRUE(RunDetector(d, {frames.begin(), frames.begin() + 12}).back().has_value());

        ASSERT_NO_THROW(d.push_frame(bad, frames[12].meta));
        EXPECT_EQ(d.dropped_frames(), 1u);
        EXPECT_EQ(d.flush_count(), 1u);
        EXPECT_FALSE(d.grace_complete());
        EXPECT_FALSE(d.detect().has_value()) << "reported the window from before the drop";

        // The good frames run on from the last good one, so no sequence or time gap can
        // stand in for the flush. The new window is frames 12..19.
        for (int i = 12; i < 24; ++i) {
            d.push_frame(frames[i].image, frames[i].meta);
            EXPECT_EQ(d.detect().has_value(), i >= 19) << "frame " << i;
        }
        EXPECT_EQ(d.flush_count(), 1u) << "the frame after the drop flushed again";
    }
}

TEST(ModulationDetector, SteadyWrongShapedFramesNeverFillTheWindow) {
    // The main loop reports both counters once a second. One discarded window is one
    // flush, however many bad frames follow it.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    const auto frames = modulation_fixture::modulated_dot(10, spec, 48);
    const cv::Mat bad(kRows / 2, kCols, CV_8UC1, cv::Scalar(0));

    ModulationDetector d = MakeDetector();
    for (int i = 0; i < 40; ++i) {
        const bool good = i < 4;
        d.push_frame(good ? frames[i].image : bad, frames[i].meta);
        EXPECT_FALSE(d.grace_complete()) << "frame " << i;
        EXPECT_FALSE(d.detect().has_value()) << "frame " << i;
    }
    EXPECT_EQ(d.dropped_frames(), 36u);
    EXPECT_EQ(d.flush_count(), 1u);

    const auto r = RunDetector(d, {frames.begin() + 40, frames.end()});
    EXPECT_EQ(CountDetections(r), 1);
    EXPECT_TRUE(r.back().has_value());
}

TEST(ModulationDetector, WrapMarkerStartsANewWindow) {
    // A replay loop restart as the capture thread stamps it: sequence numbers and
    // timestamps run straight on, so the marker is the only evidence of the seam.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(12, spec, 24);
    frames[12].meta.wrapped = true;

    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, frames);
    EXPECT_EQ(d.flush_count(), 1u);
    EXPECT_TRUE(r[11].has_value());  // detecting normally before the wrap
    for (int i = 12; i <= 18; ++i) {
        EXPECT_FALSE(r[i].has_value()) << "frame " << i << " used a window spanning the wrap";
    }
    EXPECT_TRUE(r[19].has_value());  // the wrapped frame is frame 1 of the new window
}

TEST(ModulationDetector, SweepAwayTailCeasesWithinFourFrames) {
    // Settled dot for 12 frames then instant departure. Residual window power may
    // sustain detections for a few frames; they must cease within 4 (R13).
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    const int present = 12;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::departing_dot(13, spec, present, 24));

    EXPECT_GT(CountDetections(r), 0);  // it did detect while present
    for (int i = present + 4; i < 24; ++i) {
        EXPECT_FALSE(r[i].has_value())
            << "frame " << i << " still firing > 4 frames after departure";
    }
}

// ─── U4: clustering, centroid, fail-closed disambiguation ────────────────────

TEST(ModulationDetector, TwoModulatedClustersFailClosed) {
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    auto frames = modulation_fixture::modulated_dot(14, spec, 16);
    // A second synchronized modulated disc far from the first.
    PaintSecondDot(frames, cv::Point(450, 240), /*radius=*/5, /*value=*/110, 15.0);

    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, frames);
    EXPECT_TRUE(r[15].has_value() == false)
        << "two clusters must fail closed (no observation)";
    EXPECT_GT(d.ambiguous_detections(), 0u);
}

TEST(ModulationDetector, ClusterBelowMinAreaRejected) {
    // A normal dot's cluster (~tens of px) is below a 500 px minimum -> rejected.
    tracking::LaserConfig cfg = Shipped().laser;
    cfg.min_cluster_size_px = 500;
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ModulationDetector d = MakeDetector(cfg);
    EXPECT_EQ(CountDetections(RunDetector(d, modulation_fixture::modulated_dot(15, spec, 16))), 0);
}

TEST(ModulationDetector, ClusterAboveMaxAreaRejected) {
    tracking::LaserConfig cfg = Shipped().laser;
    cfg.max_cluster_size_px = 10;  // any real dot exceeds this
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ModulationDetector d = MakeDetector(cfg);
    EXPECT_EQ(CountDetections(RunDetector(d, modulation_fixture::modulated_dot(16, spec, 16))), 0);
}

TEST(ModulationDetector, SaturatedBloomCentroidBiasBounded) {
    // The saturated, +x-bloomed dot biases the power-weighted centroid toward +x;
    // the clipped core dominates the power, so the bias stays small. Bound pinned
    // from the synthetic (the plan's <1 px estimate was pre-implementation).
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::saturated_dot(17, spec, 16, /*aniso_x=*/2.0));
    ASSERT_TRUE(r[15].has_value());
    EXPECT_LT(std::abs(r[15]->centroid_px.x - spec.cx), 3.0);
    EXPECT_LT(std::abs(r[15]->centroid_px.y - spec.cy), 1.5);
}

TEST(ModulationDetector, PeakBrightnessSampledFromOnFrames) {
    // At frame 15 (phase 0) the newest frame is OFF (dot absent), so peak
    // brightness must come from an earlier ON frame, not the dark newest frame.
    DotSpec spec;
    spec.cx = 200.0;
    spec.cy = 240.0;
    spec.amplitude = 80.0;
    ASSERT_FALSE(modulation_fixture::square_on(15.0, 0.0, 15));  // newest is OFF
    ModulationDetector d = MakeDetector();
    const auto r = RunDetector(d, modulation_fixture::modulated_dot(18, spec, 16));
    ASSERT_TRUE(r[15].has_value());
    // ON-frame brightness ~ background(12) + amplitude(80); a dark-frame read
    // would be ~12.
    EXPECT_GT(r[15]->peak_brightness, 50.0);
    EXPECT_GT(r[15]->cluster_area_px, 0.0);
}

}  // namespace
