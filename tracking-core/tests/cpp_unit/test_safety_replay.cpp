// TRK-020 / plan U12: the safety Replay Gate and the True-Positive
// Counterweight, both through the full production pipeline (quality ->
// detection -> observation build -> tracking -> mapping -> snapshot ->
// predicate). Determinism: a synthetic frame-derived clock (KTD-6) — now_ns
// and injected-observation timestamps come from the frame sequence, never
// steady_clock, so outcomes depend only on clip content, not test-host load.
//
// Laser observations reach the harness one of two ways, and a result only speaks
// for the way it used (LaserInput). SafetyReplayGate and SafetyCounterweight inject
// them or have none, so they say nothing about ModulationDetector. The
// LaserDetectorChain and LaserDetectorReplayGate suites run the real detector. The
// true positives are synthetic: no footage of a modulated laser exists yet (R14).
// House rule: a gate failure is calibration signal; record the counts, never tune
// thresholds.

#include <gtest/gtest.h>
#include <unistd.h>

#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "ball_detector.hpp"
#include "calibration_fixture.hpp"
#include "config.hpp"
#include "coordinate_mapper.hpp"
#include "frame_quality.hpp"
#include "homography_loader.hpp"
#include "modulation_detector.hpp"
#include "modulation_fixture.hpp"
#include "safe_for_control.hpp"
#include "snapshot_builder.hpp"
#include "snapshot_feed.hpp"
#include "tracker.hpp"

namespace {

namespace fx = calibration_fixture;
namespace mod = modulation_fixture;

constexpr std::int64_t kMs = 1'000'000;

// Loads the shipped config template (KTD-6 of the detection plan: test the
// shipped defaults, never thresholds invented here).
tracking::Config shipped_config() {
    return tracking::Config::load(TRACKING_CORE_CONFIG_TEMPLATE);
}

struct HarnessResult {
    std::uint64_t frames = 0;
    std::uint64_t admitted = 0;
    std::uint64_t safe_true_frames = 0;
    std::uint64_t reason_counts[8] = {};
    std::int64_t first_safe_ns = -1;
    tracking::SafetyResult last_safety;
    std::uint64_t windows_evaluated = 0;
    std::uint64_t laser_observations = 0;
    std::uint64_t laser_track_frames = 0;
    std::uint64_t laser_confirmed_frames = 0;
    std::uint64_t ambiguous_windows = 0;
};

enum class LaserInput { Injected, Detected };

// Synchronous full-pipeline harness (plan U12): frames in order, synthetic
// clock, fixture calibration artifacts loaded through the real loader.
class SafetyHarness {
public:
    SafetyHarness(const tracking::Config& config, std::int64_t frame_step_ns,
                  LaserInput laser_input = LaserInput::Injected)
        : config_(config),
          frame_step_ns_(frame_step_ns),
          laser_input_(laser_input),
          quality_(config.frame_quality, config.camera.height, config.camera.width),
          detector_(config.ball, config.camera.height, config.camera.width),
          laser_detector_(config.laser, config.camera.target_fps, config.camera.height,
                          config.camera.width),
          tracker_(config.track, config.gating),
          artifacts_(load_fixture_artifacts()),
          mapper_(artifacts_, fx::coordinate_config(), config.ball.radius_m),
          builder_(mapper_, fx::coordinate_config()),
          evaluator_(config.safe_for_control, config.ball.radius_m),
          feed_(builder_, evaluator_, ring_, config.safe_for_control.frame_stale_ms,
                /*start_ns=*/0) {
        observations_.reserve(tracking::Tracker::kMaxObservations);
    }

    // One frame through the production path; `injected` enters at the same
    // observation-build seam main.cpp uses, stamped with the synthetic clock.
    // `wrapped` marks the first frame of a repeated clip, as the capture thread does.
    void process(const cv::Mat& frame,
                 const std::vector<tracking::Observation>& injected = {},
                 bool wrapped = false) {
        const std::int64_t t = now_ns_;
        now_ns_ += frame_step_ns_;
        if (result_.frames > 0) {
            // main.cpp polls about once a millisecond until the next frame (TRK-035).
            for (std::int64_t poll = last_frame_ns_ + kMs; poll < t; poll += kMs) {
                feed_.check_overdue(tracker_, poll);
                tracker_.age(poll);
            }
        }
        last_frame_ns_ = t;
        feed_.check_overdue(tracker_, t);
        tracking::FrameMetadata metadata;
        metadata.capture_timestamp_ns = t;
        metadata.sequence_number = result_.frames;  // a REJECT still uses up a number
        metadata.wrapped = wrapped;
        ++result_.frames;

        observations_.clear();
        if (quality_.assess(frame) == tracking::FrameQuality::REJECT) {
            builder_.note_frame_rejected();
        } else {
            observe(frame, metadata, injected);
        }
        const auto& tracks = tracker_.update(observations_, t);
        for (const tracking::Track& track : tracks) {
            if (track.type() == tracking::ObjectType::Laser) {
                ++result_.laser_track_frames;
                if (track.state() == tracking::TrackState::Confirmed) {
                    ++result_.laser_confirmed_frames;
                }
            }
        }
        const tracking::SafetyResult safety = feed_.publish_frame(tracks, t, t);
        result_.last_safety = safety;
        if (safety.safe) {
            ++result_.safe_true_frames;
            if (result_.first_safe_ns < 0) {
                result_.first_safe_ns = t;
            }
        }
        for (int bit = 0; bit < 8; ++bit) {
            if (safety.unsafe_reasons & (1U << bit)) {
                ++result_.reason_counts[bit];
            }
        }
    }

    // The camera delivers nothing for `extra_ns` on top of the normal frame gap.
    void stall(std::int64_t extra_ns) { now_ns_ += extra_ns; }

    const HarnessResult& result() const { return result_; }
    std::int64_t now_ns() const { return now_ns_; }

private:
    // Admitted-frame half of process(): fills observations_ at the same seam as main.
    void observe(const cv::Mat& frame, const tracking::FrameMetadata& metadata,
                 const std::vector<tracking::Observation>& injected) {
        const std::int64_t t = metadata.capture_timestamp_ns;
        if (laser_input_ == LaserInput::Detected) {
            laser_detector_.push_frame(frame, metadata);
            builder_.mark_frame_admitted(laser_detector_.grace_complete());
        } else {
            builder_.mark_frame_admitted(/*grace_complete=*/true);
        }
        builder_.note_frame_processed();
        ++result_.admitted;

        const std::optional<tracking::BallObservation> ball = detector_.detect(frame);
        if (ball.has_value()) {
            tracking::Observation obs;
            obs.type = tracking::ObjectType::Ball;
            obs.centroid_px = ball->centroid_px;
            obs.radius_px = ball->radius_px;
            obs.capture_timestamp_ns = t;
            observations_.push_back(obs);
        }
        for (tracking::Observation obs : injected) {
            obs.capture_timestamp_ns = t;  // synthetic clock, same as production path
            observations_.push_back(obs);
        }
        if (laser_input_ == LaserInput::Detected) {
            const std::optional<tracking::LaserObservation> laser = laser_detector_.detect();
            result_.windows_evaluated += laser_detector_.grace_complete() ? 1 : 0;
            result_.ambiguous_windows = laser_detector_.ambiguous_detections();
            if (laser.has_value()) {
                observations_.push_back(tracking::to_observation(*laser));
                ++result_.laser_observations;
            }
        }
    }

    static tracking::CalibrationArtifacts load_fixture_artifacts() {
        const std::string dir = ::testing::TempDir();
        // ctest runs every test in its own process, so parallel runs must not share
        // (and delete) one another's files.
        const std::string prefix = "trk020_fixture_" + std::to_string(::getpid());
        const std::string ipath =
            fx::write_json(dir, prefix + "_intrinsics.json", fx::intrinsics_json());
        const std::string epath =
            fx::write_json(dir, prefix + "_extrinsics.json", fx::extrinsics_json());
        tracking::CalibrationArtifacts artifacts = tracking::load_calibration_artifacts(
            ipath, epath, fx::coordinate_config());
        std::remove(ipath.c_str());
        std::remove(epath.c_str());
        return artifacts;
    }

    tracking::Config config_;
    std::int64_t frame_step_ns_;
    LaserInput laser_input_;
    std::int64_t now_ns_ = 0;
    std::int64_t last_frame_ns_ = 0;
    tracking::FrameQualityAssessor quality_;
    tracking::BallDetector detector_;
    tracking::ModulationDetector laser_detector_;
    tracking::Tracker tracker_;
    tracking::CalibrationArtifacts artifacts_;
    tracking::CoordinateMapper mapper_;
    tracking::SnapshotBuilder builder_;
    tracking::SafeForControlEvaluator evaluator_;
    tracking::SpscRing<tracking::TrackingSnapshot> ring_{4};
    tracking::SnapshotFeed feed_;
    std::vector<tracking::Observation> observations_;
    HarnessResult result_;
};

// ── Synthetic scenario helpers (deterministic, seeded) ───────────────────────

cv::Mat synthetic_frame(cv::RNG& rng, const tracking::Config& config, bool with_ball) {
    cv::Mat frame(config.camera.height, config.camera.width, CV_8UC3);
    rng.fill(frame, cv::RNG::NORMAL, 100, 25);
    if (with_ball) {
        const cv::Point2d px = fx::pixel_of_world({0.0, 2.0, 0.03});
        cv::circle(frame, cv::Point(static_cast<int>(px.x), static_cast<int>(px.y)), 20,
                   cv::Scalar(255, 255, 255), cv::FILLED, cv::LINE_AA);
    }
    return frame;
}

// A laser observation whose Z=0 floor projection lands at (x_m, y_m).
tracking::Observation laser_at_floor(double x_m, double y_m) {
    const cv::Point2d px = fx::pixel_of_world({x_m, y_m, 0.0});
    tracking::Observation obs;
    obs.type = tracking::ObjectType::Laser;
    obs.centroid_px = {static_cast<float>(px.x), static_cast<float>(px.y)};
    obs.radius_px = 3.0;
    return obs;
}

// Scene for the real laser detector. The texture is fixed and only a small noise is
// redrawn per frame: synthetic_frame redraws its whole texture, and that much
// temporal noise clears the power floor everywhere (every window goes ambiguous).
// The ball is mid-grey because a dot on a saturated surface has no headroom to
// modulate (SaturatedBallHidesTheLaser).
class LaserScene {
public:
    static constexpr double kTemporalNoise = 3.0;
    static constexpr double kBallGray = 180.0;
    static constexpr double kDotAmplitude = 60.0;

    explicit LaserScene(unsigned seed) : rng_(seed), texture_(mod::kRows, mod::kCols, CV_32F) {
        rng_.fill(texture_, cv::RNG::NORMAL, 100, 10);
    }

    struct Contents {
        std::optional<cv::Point2d> ball_px = ball_at_rest();
        double ball_gray = kBallGray;
        bool laser = false;
        double ambient_offset = 0.0;
    };

    // Frame `index` of the sequence; the laser's modulation phase follows the index.
    cv::Mat frame(int index, const Contents& contents) {
        cv::Mat acc = texture_ + contents.ambient_offset;
        if (contents.ball_px.has_value()) {
            cv::circle(acc,
                       cv::Point(static_cast<int>(contents.ball_px->x),
                                 static_cast<int>(contents.ball_px->y)),
                       20, cv::Scalar(contents.ball_gray), cv::FILLED);
        }
        if (contents.laser && mod::square_on(15.0, 0.0, index)) {
            const cv::Point2d px = laser_px();
            mod::detail::add_gaussian(acc, px.x, px.y, 4.0, kDotAmplitude);
        }
        cv::Mat noise(acc.size(), CV_32F);
        rng_.fill(noise, cv::RNG::NORMAL, 0.0, kTemporalNoise);
        acc += noise;
        cv::Mat bgr;
        cv::cvtColor(mod::detail::to_u8(acc), bgr, cv::COLOR_GRAY2BGR);
        return bgr;
    }

    static cv::Point2d ball_at_rest() { return fx::pixel_of_world({0.0, 2.0, 0.03}); }
    static cv::Point2d laser_px() { return fx::pixel_of_world({0.01, 2.0, 0.0}); }

private:
    cv::RNG rng_;
    cv::Mat texture_;
};

// ── True-Positive Counterweight (success criterion 4) ────────────────────────

TEST(SafetyCounterweight, AlignedStationaryLaserAndBallFlipTrueAfterDwell) {
    // "Detect nothing" cannot satisfy the gates: every clause passes through
    // the production path and the predicate flips true exactly once the dwell
    // is served. Laser floor point 1 cm from the ball centre (< 5 cm envelope).
    tracking::Config config = shipped_config();
    SafetyHarness harness(config, 16'700'000);  // ~60 fps synthetic cadence
    cv::RNG rng(12345);

    for (int i = 0; i < 30; ++i) {  // ~500 ms
        harness.process(synthetic_frame(rng, config, true),
                        {laser_at_floor(0.01, 2.0)});
    }
    const HarnessResult& result = harness.result();
    EXPECT_GT(result.safe_true_frames, 0U)
        << "predicate never flipped true through the production path";
    // The dwell (200 ms from RUNNING entry) plus confirmation must be served
    // first: no safe frame before 200 ms on the synthetic clock.
    ASSERT_GE(result.first_safe_ns, 200 * kMs);
    EXPECT_TRUE(result.last_safety.safe);
    EXPECT_NEAR(result.last_safety.laser_ball_distance_m, 0.01, 0.01);
}

TEST(SafetyCounterweight, MisalignmentFlipsFalseImmediately) {
    tracking::Config config = shipped_config();
    SafetyHarness harness(config, 16'700'000);
    cv::RNG rng(12345);
    for (int i = 0; i < 30; ++i) {
        harness.process(synthetic_frame(rng, config, true), {laser_at_floor(0.01, 2.0)});
    }
    ASSERT_TRUE(harness.result().last_safety.safe);

    // Laser moves 7 cm: still inside the ~8 cm association gate (so the track
    // stays Confirmed) but outside the 5 cm alignment envelope — misaligned on
    // the very next evaluation. (A larger jump breaks association instead and
    // goes unsafe via NotConfirmed — equally conservative, different clause.)
    harness.process(synthetic_frame(rng, config, true), {laser_at_floor(0.07, 2.0)});
    EXPECT_FALSE(harness.result().last_safety.safe);
    EXPECT_TRUE(harness.result().last_safety.unsafe_reasons &
                tracking::kLaserBallMisaligned);
}

TEST(SafetyCounterweight, StaleLaserGoesUnsafeByAge) {
    tracking::Config config = shipped_config();
    SafetyHarness harness(config, 16'700'000);
    cv::RNG rng(12345);
    for (int i = 0; i < 30; ++i) {
        harness.process(synthetic_frame(rng, config, true), {laser_at_floor(0.01, 2.0)});
    }
    ASSERT_TRUE(harness.result().last_safety.safe);

    // Injection stops: the laser track ages; the predicate must go false
    // within age_max (50 ms ~= 3 synthetic frames) and stay false.
    for (int i = 0; i < 10; ++i) {
        harness.process(synthetic_frame(rng, config, true));
    }
    const HarnessResult& result = harness.result();
    EXPECT_FALSE(result.last_safety.safe);
    EXPECT_TRUE(result.last_safety.unsafe_reasons &
                (tracking::kAgeExceedsThreshold | tracking::kLaserNotConfirmed));
}

TEST(SafetyCounterweight, MovingLaserIsInTransit) {
    tracking::Config config = shipped_config();
    SafetyHarness harness(config, 16'700'000);
    cv::RNG rng(12345);
    // Laser sweeping 2 cm per frame (~1.2 m/s >> 0.05 m/s settled threshold).
    for (int i = 0; i < 30; ++i) {
        harness.process(synthetic_frame(rng, config, true),
                        {laser_at_floor(0.01 + 0.02 * i, 2.0)});
    }
    const HarnessResult& result = harness.result();
    EXPECT_EQ(result.safe_true_frames, 0U);
    EXPECT_GT(result.reason_counts[5], 0U);  // kLaserInTransit bit
}

// ── Real laser detector through the full chain (plan U7, R11-R13) ─────────────

TEST(LaserDetectorChain, ModulatedDotOnBallFlipsTrueAfterGraceAndDwell) {
    const tracking::Config config = shipped_config();
    SafetyHarness harness(config, mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(1);
    LaserScene::Contents contents;
    contents.laser = true;
    for (int i = 0; i < 40; ++i) {
        harness.process(scene.frame(i, contents));
    }
    const HarnessResult& result = harness.result();
    ASSERT_EQ(result.admitted, 40U);
    // RUNNING waits for the 8-frame grace period, which is also the first detection.
    EXPECT_EQ(result.reason_counts[0], 7U);  // kTrackerNotRunning bit
    EXPECT_EQ(result.laser_observations, 33U);
    EXPECT_GT(result.laser_confirmed_frames, 0U);
    EXPECT_EQ(result.laser_track_frames - result.laser_confirmed_frames,
              static_cast<std::uint64_t>(config.track.confirm_threshold - 1))
        << "the track must be Provisional until its confirming observation";
    EXPECT_TRUE(result.last_safety.safe) << "reasons=" << result.last_safety.unsafe_reasons;
    EXPECT_NEAR(result.last_safety.laser_ball_distance_m, 0.01, 0.01);
    // The dwell starts at RUNNING entry, so it cannot be served before both elapse.
    const auto dwell_ns =
        static_cast<std::int64_t>(config.safe_for_control.min_unsafe_dwell_ms * kMs);
    EXPECT_GE(result.first_safe_ns, 7 * mod::kFramePeriodNs + dwell_ns);
}

TEST(LaserDetectorChain, RejectedFrameRestartsGrace) {
    SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(2);
    LaserScene::Contents contents;
    contents.laser = true;
    const cv::Mat flat(mod::kRows, mod::kCols, CV_8UC3, cv::Scalar::all(100));
    for (int i = 0; i < 15; ++i) {  // 7 admitted, 1 REJECT, 7 admitted
        harness.process(i == 7 ? flat : scene.frame(i, contents));
    }
    ASSERT_EQ(harness.result().admitted, 14U);
    EXPECT_EQ(harness.result().windows_evaluated, 0U);
    EXPECT_EQ(harness.result().reason_counts[0], 15U);  // never RUNNING so far

    harness.process(scene.frame(15, contents));
    EXPECT_EQ(harness.result().windows_evaluated, 1U);
    EXPECT_FALSE(harness.result().last_safety.unsafe_reasons & tracking::kTrackerNotRunning);
}

TEST(LaserDetectorChain, RejectedFrameFlipsFalseAtOnce) {
    // A hand over the lens: every following frame is REJECTed. The predicate has to
    // be evaluated on those frames too, or the last "safe" stands indefinitely.
    SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(8);
    LaserScene::Contents contents;
    contents.laser = true;
    for (int i = 0; i < 40; ++i) {
        harness.process(scene.frame(i, contents));
    }
    ASSERT_TRUE(harness.result().last_safety.safe);
    harness.process(cv::Mat(mod::kRows, mod::kCols, CV_8UC3, cv::Scalar::all(0)));
    ASSERT_EQ(harness.result().admitted, 40U);
    EXPECT_FALSE(harness.result().last_safety.safe);
    EXPECT_TRUE(harness.result().last_safety.unsafe_reasons & tracking::kLaserNotConfirmed);
}

TEST(LaserDetectorChain, DepartedLaserFlipsFalseWithinDerivedBound) {
    // R13 / ADR-005 (2026-07-23): the stale tail may keep the old position alive for
    // up to four frames, and the predicate must be false within 120 ms. The tail
    // depends on where in the modulation period the laser vanishes, so try all four.
    int worst_frames = 0;
    for (int departure = 40; departure < 44; ++departure) {
        SCOPED_TRACE(departure);
        SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
        LaserScene scene(3);
        LaserScene::Contents contents;
        contents.laser = true;
        for (int i = 0; i < departure; ++i) {
            harness.process(scene.frame(i, contents));
        }
        ASSERT_TRUE(harness.result().last_safety.safe);

        // Measured from the last frame that could have held the laser, which is the
        // earliest it can have gone.
        contents.laser = false;
        int last_safe = 0;
        for (int after = 1; after <= 20; ++after) {
            harness.process(scene.frame(departure + after - 1, contents));
            if (harness.result().last_safety.safe) {
                last_safe = after;
            }
        }
        EXPECT_LE((last_safe + 1) * mod::kFramePeriodNs, 120 * kMs);
        worst_frames = std::max(worst_frames, last_safe + 1);
    }
    RecordProperty("worst_flip_to_false_ms",
                   static_cast<int>(worst_frames * mod::kFramePeriodNs / kMs));
}

TEST(LaserDetectorChain, WindowNeverSpansAReplayWrap) {
    // The clip ends mid-period, so a window across the seam mixes two phases. The
    // sequence numbers and clock run on, exactly as in the live --replay mode.
    constexpr int kClipFrames = 18;
    SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(4);
    LaserScene::Contents contents;
    contents.laser = true;
    std::vector<cv::Mat> clip;
    for (int i = 0; i < kClipFrames; ++i) {
        clip.push_back(scene.frame(i, contents));
    }
    for (const cv::Mat& frame : clip) {
        harness.process(frame);
    }
    const std::uint64_t first_pass = harness.result().laser_observations;
    ASSERT_GT(first_pass, 0U);
    for (int i = 0; i < 7; ++i) {
        harness.process(clip[static_cast<std::size_t>(i)], {}, /*wrapped=*/i == 0);
        EXPECT_EQ(harness.result().laser_observations, first_pass) << "frame " << i;
        EXPECT_FALSE(harness.result().last_safety.unsafe_reasons & tracking::kTrackerNotRunning)
            << "RUNNING must stay latched through a flush";
    }
    harness.process(clip[7]);
    EXPECT_EQ(harness.result().laser_observations, first_pass + 1);
}

TEST(LaserDetectorChain, SafeReturnsOneDwellAfterTheTracksConfirmAgain) {
    // TRK-037. A stall empties the laser window; by the time it has refilled, the
    // old laser track is Lost. Safe must then wait for a new track's own sightings
    // and a full dwell, but not for the Lost track to retire.
    const tracking::Config config = shipped_config();
    const auto dwell_ns =
        static_cast<std::int64_t>(config.safe_for_control.min_unsafe_dwell_ms * kMs);
    for (const int stall_ms : {100, 120, 150, 200, 300, 400, 700, 1200}) {
        SCOPED_TRACE(stall_ms);
        SafetyHarness harness(config, mod::kFramePeriodNs, LaserInput::Detected);
        LaserScene scene(9);
        LaserScene::Contents contents;
        contents.laser = true;
        for (int i = 0; i < 40; ++i) {
            harness.process(scene.frame(i, contents));
        }
        ASSERT_TRUE(harness.result().last_safety.safe);
        const std::uint64_t sightings_before = harness.result().laser_observations;
        const std::uint64_t confirmed_before = harness.result().laser_confirmed_frames;
        harness.stall(stall_ms * kMs);

        std::int64_t confirmed_ns = -1;
        std::int64_t safe_ns = -1;
        for (int i = 0; i < 90 && safe_ns < 0; ++i) {
            const std::int64_t t = harness.now_ns();
            harness.process(scene.frame(40 + i, contents));
            const HarnessResult& result = harness.result();
            if (confirmed_ns < 0 && result.laser_confirmed_frames > confirmed_before) {
                confirmed_ns = t;
                EXPECT_EQ(result.laser_observations - sightings_before,
                          static_cast<std::uint64_t>(config.track.confirm_threshold))
                    << "confirmed on something other than sightings after the stall";
            }
            if (result.last_safety.safe) {
                safe_ns = t;
            }
        }
        ASSERT_GE(confirmed_ns, 0);
        ASSERT_GE(safe_ns, 0) << "safe never returned";
        // The last failing evaluation is the one before the confirming frame.
        EXPECT_GE(safe_ns - confirmed_ns, dwell_ns - mod::kFramePeriodNs);
        EXPECT_LE(safe_ns - confirmed_ns, dwell_ns + mod::kFramePeriodNs);
    }
}

TEST(LaserDetectorChain, LaserFreeMotionProducesNoLaser) {
    // Detector-level zero-FP counterpart to the recorded-clip gate: a ball rolling
    // through at several speeds, no laser anywhere.
    for (const double speed_px : {3.0, 10.0, 20.0}) {
        SCOPED_TRACE(speed_px);
        SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
        LaserScene scene(5);
        for (int i = 0; i < 30; ++i) {
            LaserScene::Contents contents;
            contents.ball_px = cv::Point2d(40.0 + speed_px * i, 240.0);
            harness.process(scene.frame(i, contents));
        }
        const HarnessResult& result = harness.result();
        EXPECT_GT(result.windows_evaluated, 0U);
        EXPECT_EQ(result.laser_observations, 0U);
        EXPECT_EQ(result.laser_track_frames, 0U);
        EXPECT_EQ(result.ambiguous_windows, 0U);
        EXPECT_EQ(result.safe_true_frames, 0U);
    }
}

// Laser-free ambient changes that leak through the detector at the shipped
// thresholds. A step or pulse with two samples on one side scores purity 1/3
// without noise; close to the power floor, temporal noise lifts scattered pixels
// over the 0.5 floor and the window emits a false laser observation. Both tests
// require the leak to occur, so they cannot pass by no longer provoking it.
HarnessResult run_ambient_change(unsigned seed, int frames, double (*offset)(int)) {
    SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(seed);
    for (int i = 0; i < frames; ++i) {
        LaserScene::Contents contents;
        contents.ambient_offset = offset(i);
        harness.process(scene.frame(i, contents));
    }
    return harness.result();
}
constexpr const char* kLeakGone =
    "no false observation occurred: either the detector improved (tighten this test to "
    "zero observations) or the scene no longer provokes the leak";

TEST(LaserDetectorChain, DimLuminanceStepNeverConfirmsALaserTrack) {
    // A single step comes close only in the windows holding two samples on one side
    // of it, four frames apart, so it cannot confirm a track.
    std::uint64_t false_observations = 0;
    for (unsigned seed = 0; seed < 8; ++seed) {
        SCOPED_TRACE(seed);
        const HarnessResult result =
            run_ambient_change(seed, 24, [](int i) { return i < 12 ? 0.0 : 36.0; });
        EXPECT_EQ(result.laser_confirmed_frames, 0U);
        EXPECT_EQ(result.safe_true_frames, 0U);
        false_observations += result.laser_observations;
    }
    EXPECT_GT(false_observations, 0U) << kLeakGone;
}

TEST(LaserDetectorChain, RepeatingDimFlashNeverBecomesSafe) {
    // A two-frame flash sits whole inside seven windows running, so unlike a step it
    // CAN confirm a false laser track. Clause 3 is no defence here; what holds is the
    // rest of the predicate (settled, aligned with the ball, for the whole dwell).
    std::uint64_t false_observations = 0;
    std::uint64_t confirmed_frames = 0;
    for (unsigned seed = 0; seed < 4; ++seed) {
        SCOPED_TRACE(seed);
        const HarnessResult result =
            run_ambient_change(seed, 64, [](int i) { return i % 8 < 2 ? 36.0 : 0.0; });
        EXPECT_EQ(result.safe_true_frames, 0U);
        false_observations += result.laser_observations;
        confirmed_frames += result.laser_confirmed_frames;
    }
    EXPECT_GT(false_observations, 0U) << kLeakGone;
    RecordProperty("false_confirmed_frames", static_cast<int>(confirmed_frames));
}

TEST(LaserDetectorChain, SaturatedBallHidesTheLaser) {
    // A dot on a surface already at 255 cannot get brighter, so there is nothing to
    // correlate. It fails closed; the cost is that such a ball can never be "safe".
    SafetyHarness harness(shipped_config(), mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(7);
    LaserScene::Contents contents;
    contents.laser = true;
    contents.ball_gray = 300.0;  // stays clipped at 255 under the temporal noise
    for (int i = 0; i < 40; ++i) {
        harness.process(scene.frame(i, contents));
    }
    EXPECT_GT(harness.result().windows_evaluated, 0U);
    EXPECT_EQ(harness.result().laser_observations, 0U);
    EXPECT_EQ(harness.result().safe_true_frames, 0U);
}

TEST(PipelineThroughput, ProcessingSustainsTargetFrameRate) {
    // Plan U17 / success criterion 2 (processing side): the per-frame cost of
    // quality -> detect (ball + laser) -> track -> map -> snapshot -> predicate must sustain
    // >= 60 fps. Capture arrives via its own thread in production, so this
    // measures the main-loop budget. Asserted in Release only; Debug records.
    tracking::Config config = shipped_config();
    SafetyHarness harness(config, mod::kFramePeriodNs, LaserInput::Detected);
    LaserScene scene(20260718);
    // Pre-render a small frame pool so frame synthesis is outside the timing. Eight
    // frames are two modulation periods, so looping the pool keeps the laser's phase.
    std::vector<cv::Mat> frames;
    for (int i = 0; i < 8; ++i) {
        LaserScene::Contents contents;
        contents.laser = true;
        frames.push_back(scene.frame(i, contents));
    }
    constexpr int kFrames = 600;  // ~10 s of 60 fps work
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < kFrames; ++i) {
        harness.process(frames[static_cast<std::size_t>(i) % frames.size()]);
    }
    const double total_s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const double fps = kFrames / total_s;
    ::testing::Test::RecordProperty("processing_fps", static_cast<int>(fps));
    EXPECT_GT(harness.result().laser_observations, 0U)
        << "the laser extraction path was not part of the timing";
#ifdef NDEBUG
    EXPECT_GE(fps, 60.0) << "main-loop processing cannot sustain 60 fps";
#endif
}

// ── The Replay Gate (ADR-007; success criterion 3 — interim evidence) ────────

class SafetyReplayGate : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        const char* dir = std::getenv("TRACKING_REPLAY_DIR");
        if (dir == nullptr) {
            GTEST_SKIP() << "TRACKING_REPLAY_DIR unset — recordings live on the Pi 5";
        }
        clip_path_ = std::string(dir) + "/" + GetParam();
    }
    std::string clip_path_;
};

TEST_P(SafetyReplayGate, ZeroSafeForControlTruePositives) {
    cv::VideoCapture capture(clip_path_);
    if (!capture.isOpened()) {
        GTEST_SKIP() << "clip missing: " << clip_path_;
    }
    tracking::Config config = shipped_config();
    // Clip-native cadence (the Pi 3B recordings are 15 fps); the synthetic
    // clock steps at exactly that rate so ages reflect clip time, not test
    // wall time. cv::VideoCapture is used directly (not ReplaySource) so no
    // real-time pacing or real clocks enter the harness.
    double fps = capture.get(cv::CAP_PROP_FPS);
    if (!(fps > 0.0)) {
        fps = 15.0;
    }
    SafetyHarness harness(config, static_cast<std::int64_t>(1.0e9 / fps));

    cv::Mat frame;
    while (capture.read(frame)) {
        if (frame.rows != config.camera.height || frame.cols != config.camera.width) {
            GTEST_SKIP() << "clip geometry mismatch: " << frame.cols << "x" << frame.rows;
        }
        harness.process(frame);
    }
    const HarnessResult& result = harness.result();
    ASSERT_GT(result.frames, 0U);

    // THE gate (ADR-007): zero frames with safe_for_control == true. A failure
    // here is calibration signal — report the counts below, never tune.
    EXPECT_EQ(result.safe_true_frames, 0U)
        << "frames=" << result.frames << " admitted=" << result.admitted;

    // Informational context for gate interpretation (never asserted).
    RecordProperty("frames", static_cast<int>(result.frames));
    RecordProperty("admitted", static_cast<int>(result.admitted));
    RecordProperty("reason_laser_not_confirmed", static_cast<int>(result.reason_counts[2]));
    RecordProperty("reason_ball_not_confirmed", static_cast<int>(result.reason_counts[3]));
    RecordProperty("reason_age", static_cast<int>(result.reason_counts[4]));
}

class LaserDetectorReplayGate : public SafetyReplayGate {};

TEST_P(LaserDetectorReplayGate, NoLaserInRecordedFootage) {
    // R11: no clip contains a modulated laser (scene photograph, 2026-07-19), so the
    // real detector must stay silent on all of them.
    cv::VideoCapture capture(clip_path_);
    if (!capture.isOpened()) {
        GTEST_SKIP() << "clip missing: " << clip_path_;
    }
    const tracking::Config config = shipped_config();
    // Clocked at target_fps, as the live --replay mode paces a clip. At the clips'
    // own ~15 fps every frame would exceed the detector's capture-gap ceiling, no
    // window would ever fill, and the gate would pass without testing anything.
    SafetyHarness harness(config, 1'000'000'000 / config.camera.target_fps,
                          LaserInput::Detected);
    cv::Mat frame;
    while (capture.read(frame)) {
        if (frame.rows != config.camera.height || frame.cols != config.camera.width) {
            GTEST_SKIP() << "clip geometry mismatch: " << frame.cols << "x" << frame.rows;
        }
        harness.process(frame);
    }
    const HarnessResult& result = harness.result();
    RecordProperty("windows_evaluated", static_cast<int>(result.windows_evaluated));
    RecordProperty("ambiguous_windows", static_cast<int>(result.ambiguous_windows));
    EXPECT_EQ(result.laser_observations, 0U)
        << "frames=" << result.frames << " admitted=" << result.admitted
        << " windows=" << result.windows_evaluated << " ambiguous=" << result.ambiguous_windows;
    EXPECT_EQ(result.laser_track_frames, 0U);
    // Ambiguity means pixels were admitted. If every window is ambiguous the detector
    // is blind, and a clip that did contain a laser would pass this gate as well.
    EXPECT_EQ(result.ambiguous_windows, 0U) << "windows=" << result.windows_evaluated;
    std::printf("%s: %llu of %llu frames filled a window\n", GetParam(),
                static_cast<unsigned long long>(result.windows_evaluated),
                static_cast<unsigned long long>(result.frames));
    if (result.windows_evaluated == 0) {
        // Expected for the badly exposed clips, which the quality gate rejects.
        ASSERT_NE(std::string(GetParam()).rfind("normal", 0), 0U)
            << "a well-exposed clip never filled a window";
        GTEST_SKIP() << "no window was evaluated: this clip is no evidence either way";
    }
}

// The ball-free trio is the original library; the -ball trio is the ship-gate
// static-ball library (2 min per scenario, ball in scene). Each clip skips
// when absent, so the gate degrades gracefully on partial libraries.
const auto kRecordedClips =
    ::testing::Values("normal.avi", "underexposed.avi", "overexposed.avi",
                      "normal-ball.avi", "underexposed-ball.avi", "overexposed-ball.avi");
INSTANTIATE_TEST_SUITE_P(RecordedScenarios, SafetyReplayGate, kRecordedClips);
INSTANTIATE_TEST_SUITE_P(RecordedScenarios, LaserDetectorReplayGate, kRecordedClips);

}  // namespace
