// Unit tests for the stopped-source error. Time and counters are injected
// except where a real CaptureThread is named; no camera.
#include "capture_thread.hpp"
#include "frame_ring_buffer.hpp"
#include "logging.hpp"
#include "source_stall_reporter.hpp"

#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <spdlog/sinks/ostream_sink.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

namespace {

constexpr std::int64_t kMs = 1'000'000;
constexpr std::int64_t kSecond = 1000 * kMs;
constexpr std::int64_t kStart = 5 * kSecond;

class SourceStallReporterTest : public ::testing::Test {
protected:
    void SetUp() override {
        previous_ = spdlog::default_logger();
        spdlog::set_default_logger(std::make_shared<spdlog::logger>(
            "stall_test", std::make_shared<spdlog::sinks::ostream_sink_mt>(log_)));
    }
    void TearDown() override { spdlog::set_default_logger(previous_); }

    // Polls every millisecond, as the main loop does while no frame is waiting.
    void run_for(std::int64_t duration_ns, std::uint64_t failures_per_ms = 0) {
        for (std::int64_t t = 0; t < duration_ns; t += kMs) {
            now_ += kMs;
            failures_ += failures_per_ms;
            reporter_.poll(now_, frames_, failures_);
        }
    }
    void deliver_frame() {
        ++frames_;
        run_for(kMs);
    }
    int count(const std::string& text) const {
        const std::string log = log_.str();
        int n = 0;
        for (auto at = log.find(text); at != std::string::npos;
             at = log.find(text, at + text.size())) {
            ++n;
        }
        return n;
    }

    std::ostringstream log_;
    std::int64_t now_ = kStart;
    std::uint64_t frames_ = 0;
    std::uint64_t failures_ = 0;
    tracking::SourceStallReporter reporter_{kStart};

private:
    std::shared_ptr<spdlog::logger> previous_;
};

TEST_F(SourceStallReporterTest, ReportsFailingGrabsWithTheirCount) {
    failures_ = 7;  // before the last frame, so not part of this stall
    deliver_frame();
    run_for(kSecond - kMs, 1);
    EXPECT_EQ(log_.str(), "");
    run_for(kMs, 1);
    EXPECT_EQ(count("[error]"), 1) << log_.str();
    EXPECT_EQ(count("camera source stalled: no frames for 1 s, "
                    "1000 failed grab(s) in that time"),
              1)
        << log_.str();
}

TEST_F(SourceStallReporterTest, ReportsABlockedGrab) {
    deliver_frame();
    run_for(kSecond);
    EXPECT_EQ(count("[error]"), 1) << log_.str();
    EXPECT_EQ(count("camera source stalled: no frames for 1 s, grab call has not returned"), 1)
        << log_.str();
}

// A grab that fails once and then blocks must not keep reading as failing.
TEST_F(SourceStallReporterTest, EachReportNamesWhatWasSeenSinceThePreviousOne) {
    deliver_frame();
    ++failures_;
    run_for(kSecond);
    EXPECT_EQ(count("1 failed grab(s)"), 1) << log_.str();
    run_for(10 * kSecond);
    EXPECT_EQ(count("no frames for 11 s, grab call has not returned"), 1) << log_.str();
    run_for(10 * kSecond, 1);
    EXPECT_EQ(count("no frames for 21 s, 10001 failed grab(s)"), 1) << log_.str();
}

TEST_F(SourceStallReporterTest, LongStallRepeatsEveryTenSeconds) {
    deliver_frame();
    run_for(60 * kSecond, 1);
    EXPECT_EQ(count("stalled"), 6) << log_.str();  // at 1, 11, 21, 31, 41 and 51 s
}

TEST_F(SourceStallReporterTest, WarnsOnceWhenFramesReturnThenDetectsTheNextStall) {
    deliver_frame();
    run_for(3 * kSecond);
    deliver_frame();
    deliver_frame();
    EXPECT_EQ(count("[warning]"), 1) << log_.str();
    EXPECT_EQ(count("camera source recovered: frames arriving after 3 s without any"), 1) << log_.str();
    run_for(kSecond);
    EXPECT_EQ(count("stalled"), 2) << log_.str();
}

TEST_F(SourceStallReporterTest, AllowsFiveSecondsForTheFirstFrame) {
    run_for(5 * kSecond - kMs, 1);
    EXPECT_EQ(log_.str(), "");
    run_for(kMs, 1);
    EXPECT_EQ(count("camera source stalled: no frames for 5 s"), 1) << log_.str();
}

TEST_F(SourceStallReporterTest, GrabBlockedSinceStartUpIsReportedAndCanRecover) {
    run_for(7 * kSecond);
    EXPECT_EQ(count("no frames for 5 s, grab call has not returned"), 1) << log_.str();
    deliver_frame();
    EXPECT_EQ(count("camera source recovered: frames arriving after 7 s without any"), 1)
        << log_.str();
}

TEST_F(SourceStallReporterTest, SilentWhileFramesKeepComing) {
    for (int i = 0; i < 10; ++i) {
        deliver_frame();
        run_for(900 * kMs, 1);  // slow and failing between frames, but alive
    }
    EXPECT_EQ(log_.str(), "");
}

class WrongShapeSource final : public tracking::FrameSource {
public:
    bool grab(cv::Mat& out) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        out.create(24, 16, CV_8UC1);
        return true;
    }
};

TEST_F(SourceStallReporterTest, SilentWhenTheBufferRefusesEveryFrame) {
    WrongShapeSource source;
    tracking::FrameRingBuffer buffer(4, 48, 64, CV_8UC3);
    tracking::CaptureThread capture(source, buffer, {});
    capture.start();
    for (int i = 0; i < 3; ++i) {
        const std::uint64_t before = buffer.rejected();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        // Two more refusals: the first one's captured count is then visible.
        while (buffer.rejected() < before + 2 &&
               std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_GE(buffer.rejected(), before + 2);
        now_ += 2 * kSecond;
        reporter_.poll(now_, capture.frames_captured(), capture.grab_failures());
    }
    capture.stop();
    EXPECT_EQ(count("stalled"), 0) << log_.str();
}

}  // namespace
