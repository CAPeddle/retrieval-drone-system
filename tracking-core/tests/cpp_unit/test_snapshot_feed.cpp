// TRK-036: a camera that stops, is late, or never starts must lead to a published
// safe_for_control=false. The Loop below mirrors main.cpp's order of calls on a
// synthetic clock and reads what reaches the export ring, not internal state.

#include "snapshot_feed.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <zmq.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "calibration_fixture.hpp"
#include "config.hpp"
#include "coordinate_mapper.hpp"
#include "export_thread.hpp"
#include "zmq_publisher.hpp"

namespace {

namespace fx = calibration_fixture;

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kFrameNs = 16'666'667;  // 60 fps
constexpr std::int64_t kStart = 1'000 * kMs;

tracking::Observation observation_at(tracking::ObjectType type, double x_m, double z_m,
                                     std::int64_t t_ns) {
    const cv::Point2d px = fx::pixel_of_world({x_m, 2.0, z_m});
    tracking::Observation obs;
    obs.type = type;
    obs.centroid_px = {static_cast<float>(px.x), static_cast<float>(px.y)};
    obs.radius_px = 10.0;
    obs.capture_timestamp_ns = t_ns;
    return obs;
}

class Loop {
public:
    explicit Loop(std::int64_t start_ns = kStart) : now_ns(start_ns) {}

    // One main-loop iteration without a frame.
    void poll(std::int64_t t_ns) {
        now_ns = t_ns;
        feed.check_overdue(tracker, now_ns);
        tracker.age(now_ns);
        drain();
    }

    // One iteration that pops a frame captured `age_ns` ago, showing the laser on
    // the resting ball, and takes `processing_ns` to process it.
    void frame(std::int64_t t_ns, std::int64_t age_ns = 0, std::int64_t processing_ns = 0) {
        now_ns = t_ns;
        const std::int64_t capture_ns = t_ns - age_ns;
        feed.check_overdue(tracker, now_ns);
        builder.mark_frame_admitted(/*grace_complete=*/true);
        builder.note_frame_processed();
        const auto& tracks =
            tracker.update({observation_at(tracking::ObjectType::Ball, 0.0, 0.03, capture_ns),
                            observation_at(tracking::ObjectType::Laser, 0.01, 0.0, capture_ns)},
                           now_ns);
        now_ns += processing_ns;
        feed.publish_frame(tracks, capture_ns, now_ns);
        last_capture_ns = capture_ns;
        drain();
    }

    // Polls every millisecond up to and including `t_ns`.
    void idle_until(std::int64_t t_ns) {
        while (now_ns + kMs < t_ns) {
            poll(now_ns + kMs);
        }
        poll(t_ns);
    }

    // Frames at 60 fps with idle polls between them, until `duration_ns` has passed.
    void run(std::int64_t duration_ns) {
        const std::int64_t end_ns = now_ns + duration_ns;
        while (now_ns < end_ns) {
            const std::int64_t next_ns = now_ns + kFrameNs;
            idle_until(next_ns - kMs);
            frame(next_ns);
        }
    }

    void drain() {
        while (const auto snapshot = ring.try_pop()) {
            published.push_back(*snapshot);
        }
    }

    bool wire_safe() const { return !published.empty() && published.back().safety.safe; }

    tracking::Config config = tracking::Config::load(TRACKING_CORE_CONFIG_TEMPLATE);
    tracking::CalibrationArtifacts artifacts = [] {
        tracking::CalibrationArtifacts a;
        a.intrinsics.camera_matrix = fx::camera_matrix();
        a.intrinsics.dist_coeffs = {0.0, 0.0, 0.0, 0.0, 0.0};
        a.intrinsics.image_width = 640;
        a.intrinsics.image_height = 480;
        a.extrinsics.homography = fx::pixel_to_floor();
        return a;
    }();
    tracking::CoordinateMapper mapper{artifacts, fx::coordinate_config(),
                                      config.ball.radius_m};
    tracking::SnapshotBuilder builder{mapper, fx::coordinate_config()};
    tracking::SafeForControlEvaluator evaluator{config.safe_for_control,
                                                config.ball.radius_m};
    tracking::SpscRing<tracking::TrackingSnapshot> ring{4};
    std::int64_t now_ns;
    std::int64_t last_capture_ns = 0;
    std::int64_t limit_ns =
        static_cast<std::int64_t>(config.safe_for_control.frame_stale_ms * 1.0e6);
    tracking::Tracker tracker{config.track, config.gating};
    tracking::SnapshotFeed feed{builder, evaluator, ring,
                                config.safe_for_control.frame_stale_ms, now_ns};
    std::vector<tracking::TrackingSnapshot> published;
};

TEST(SnapshotFeedTest, ShippedLimitIsTheAgreed100Ms) {
    EXPECT_EQ(Loop().limit_ns, 100 * kMs);
}

TEST(SnapshotFeedTest, StallPublishesUnsafeAtTheLimitAndNotBefore) {
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    const std::size_t before = loop.published.size();

    loop.idle_until(loop.last_capture_ns + loop.limit_ns - 1);
    EXPECT_EQ(loop.published.size(), before) << "a gap under the limit published";
    EXPECT_TRUE(loop.wire_safe());

    loop.poll(loop.last_capture_ns + loop.limit_ns);
    ASSERT_EQ(loop.published.size(), before + 1);
    const tracking::TrackingSnapshot& stale = loop.published.back();
    EXPECT_FALSE(stale.safety.safe);
    EXPECT_NE(stale.safety.unsafe_reasons, 0U);
    EXPECT_EQ(stale.frame_capture_timestamp_ns, loop.last_capture_ns);
    EXPECT_EQ(stale.snapshot_timestamp_ns, loop.now_ns);
}

TEST(SnapshotFeedTest, LimitCountsFromCaptureNotFromProcessing) {
    // The newest frame was already 40 ms old when it was processed.
    Loop loop;
    loop.run(500 * kMs);
    loop.frame(loop.now_ns + 45 * kMs, 40 * kMs);
    ASSERT_TRUE(loop.wire_safe());

    loop.poll(loop.last_capture_ns + loop.limit_ns - 1);
    EXPECT_TRUE(loop.wire_safe());
    loop.poll(loop.last_capture_ns + loop.limit_ns);
    EXPECT_FALSE(loop.wire_safe());
}

TEST(SnapshotFeedTest, LongStallStaysUnsafeAndRepeatsAtTheLimit) {
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    const std::size_t before = loop.published.size();

    loop.idle_until(loop.last_capture_ns + 2'000 * kMs);
    ASSERT_GE(loop.published.size(), before + 15);
    EXPECT_LE(loop.published.size(), before + 20) << "one message per limit, not per poll";
    for (std::size_t i = before; i < loop.published.size(); ++i) {
        EXPECT_FALSE(loop.published[i].safety.safe) << i;
    }
}

TEST(SnapshotFeedTest, RecoveryServesTheFullDwellAfterFreshFrames) {
    // Short stall: the tracks survive it, so only the dwell delays safe.
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    loop.idle_until(loop.last_capture_ns + 180 * kMs);
    ASSERT_FALSE(loop.wire_safe());
    const std::int64_t stall_end_ns = loop.now_ns;
    const std::size_t before = loop.published.size();

    loop.run(400 * kMs);
    EXPECT_TRUE(loop.wire_safe());
    const auto dwell_ns = static_cast<std::int64_t>(
        loop.config.safe_for_control.min_unsafe_dwell_ms * 1.0e6);
    for (std::size_t i = before; i < loop.published.size(); ++i) {
        if (loop.published[i].safety.safe) {
            EXPECT_GE(loop.published[i].snapshot_timestamp_ns, stall_end_ns + dwell_ns);
            break;
        }
    }
}

TEST(SnapshotFeedTest, FrameEndingAnOverdueGapCannotStaySafe) {
    // The loop itself was held up too, so no idle poll saw the gap.
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    const std::size_t before = loop.published.size();

    loop.frame(loop.last_capture_ns + loop.limit_ns);
    ASSERT_EQ(loop.published.size(), before + 2);  // the gap, then the frame
    EXPECT_FALSE(loop.published[before].safety.safe);
    EXPECT_FALSE(loop.published[before + 1].safety.safe);
}

TEST(SnapshotFeedTest, GapJustUnderTheLimitNeverFlips) {
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    const std::size_t before = loop.published.size();
    const std::int64_t next_ns = loop.last_capture_ns + loop.limit_ns - 1;
    loop.idle_until(next_ns - kMs);
    loop.frame(next_ns);
    EXPECT_EQ(loop.published.size(), before + 1);
    EXPECT_TRUE(loop.wire_safe());
}

TEST(SnapshotFeedTest, FramesThatArriveStaleAreNeverSafe) {
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    const std::size_t before = loop.published.size();
    for (int i = 0; i < 60; ++i) {
        loop.frame(loop.now_ns + kFrameNs, loop.limit_ns);
    }
    for (std::size_t i = before; i < loop.published.size(); ++i) {
        EXPECT_FALSE(loop.published[i].safety.safe) << i;
    }
}

TEST(SnapshotFeedTest, FrameThatGoesStaleDuringProcessingIsNotSafe) {
    Loop loop;
    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    loop.frame(loop.now_ns + kFrameNs, 0, loop.limit_ns);
    EXPECT_FALSE(loop.wire_safe());
}

TEST(SnapshotFeedTest, NoFrameEverPublishesUnsafe) {
    Loop loop;
    loop.idle_until(kStart + loop.limit_ns - 1);
    EXPECT_TRUE(loop.published.empty());
    loop.idle_until(kStart + 1'000 * kMs);
    ASSERT_FALSE(loop.published.empty());
    for (const tracking::TrackingSnapshot& snapshot : loop.published) {
        EXPECT_FALSE(snapshot.safety.safe);
        EXPECT_TRUE(snapshot.safety.unsafe_reasons & tracking::kTrackerNotRunning);
        EXPECT_EQ(snapshot.frame_capture_timestamp_ns, tracking::kNoFrameCaptured);
    }
}

TEST(SnapshotFeedTest, StallReachesASubscriberAsUnsafe) {
    // Through the real export thread and socket: what a consumer last receives.
    Loop loop;
    tracking::ZmqConfig zmq_config;
    zmq_config.bind_address = "tcp://127.0.0.1:25550";
    tracking::ZmqPublisher publisher(zmq_config, loop.config.safe_for_control,
                                     loop.config.ball.radius_m);
    zmq::context_t context(1);
    zmq::socket_t sub(context, zmq::socket_type::sub);
    sub.set(zmq::sockopt::subscribe, "");
    sub.set(zmq::sockopt::rcvtimeo, 2000);
    sub.connect(zmq_config.bind_address);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // slow joiner

    const auto receive = [&]() -> std::optional<nlohmann::json> {
        zmq::message_t message;
        if (!sub.recv(message, zmq::recv_flags::none).has_value()) {
            return std::nullopt;
        }
        return nlohmann::json::parse(message.to_string());
    };

    loop.run(500 * kMs);
    ASSERT_TRUE(loop.wire_safe());
    loop.ring.try_push(loop.published.back());
    tracking::ExportThread export_thread(loop.ring, publisher);
    export_thread.start();
    auto message = receive();
    ASSERT_TRUE(message.has_value());
    ASSERT_TRUE((*message)["safety"]["safe"].get<bool>());

    // The camera stops. Only the feed touches the ring from here on.
    loop.feed.check_overdue(loop.tracker, loop.last_capture_ns + loop.limit_ns);
    message = receive();
    ASSERT_TRUE(message.has_value()) << "nothing published after the stall";
    EXPECT_FALSE((*message)["safety"]["safe"].get<bool>());
    for (const auto& object : (*message)["objects"]) {
        EXPECT_FALSE(object["safe_for_control"].get<bool>());
    }
    export_thread.stop();
}

}  // namespace
