// Unit tests for the capture ring buffer's refused-frame warning. Time is
// injected; no camera and no sleeping.
#include "frame_ring_buffer.hpp"
#include "logging.hpp"
#include "ring_reject_reporter.hpp"

#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <spdlog/sinks/ostream_sink.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

namespace {

constexpr int kRows = 48;
constexpr int kCols = 64;
constexpr std::int64_t kSecond = 1'000'000'000;
constexpr std::int64_t kStart = 5 * kSecond;

class RingRejectReporterTest : public ::testing::Test {
protected:
    void SetUp() override {
        previous_ = spdlog::default_logger();
        spdlog::set_default_logger(std::make_shared<spdlog::logger>(
            "reject_test", std::make_shared<spdlog::sinks::ostream_sink_mt>(log_)));
    }
    void TearDown() override { spdlog::set_default_logger(previous_); }

    // Nothing ever pops in these tests: the case where every frame is refused.
    void refuse(int count) {
        const cv::Mat wrong(kRows / 2, kCols / 4, CV_8UC1, cv::Scalar(1));
        for (int i = 0; i < count; ++i) {
            buffer_.try_push(wrong, tracking::FrameMetadata{});
        }
    }

    std::ostringstream log_;
    tracking::FrameRingBuffer buffer_{4, kRows, kCols, CV_8UC3};
    tracking::RingRejectReporter reporter_{buffer_, kStart};

private:
    std::shared_ptr<spdlog::logger> previous_;
};

TEST_F(RingRejectReporterTest, WarnsWithCountAndShapesWhenEveryFrameIsRefused) {
    refuse(3);
    EXPECT_EQ(reporter_.poll(kStart + kSecond), 3u);
    const std::string log = log_.str();
    EXPECT_NE(log.find("[warning]"), std::string::npos) << log;
    EXPECT_NE(log.find("refused 3 frame(s)"), std::string::npos) << log;
    EXPECT_NE(log.find("expected 64x48, 3 channel(s)"), std::string::npos) << log;
    EXPECT_NE(log.find("last received 16x24, 1 channel(s)"), std::string::npos) << log;
}

TEST_F(RingRejectReporterTest, ReportsAtMostOncePerSecond) {
    std::uint64_t reported = 0;
    int reports = 0;
    // 2.5 s of 1 ms polls with a refusal before each one.
    for (std::int64_t ms = 1; ms <= 2500; ++ms) {
        refuse(1);
        const std::uint64_t n = reporter_.poll(kStart + ms * 1'000'000);
        reported += n;
        reports += n > 0 ? 1 : 0;
    }
    EXPECT_EQ(reports, 2);
    EXPECT_EQ(reported, 2000u);  // the last half second is still pending
}

TEST_F(RingRejectReporterTest, CountsOnlyRefusalsSinceTheLastReport) {
    refuse(3);
    EXPECT_EQ(reporter_.poll(kStart + kSecond), 3u);
    refuse(2);
    EXPECT_EQ(reporter_.poll(kStart + 2 * kSecond), 2u);
}

TEST_F(RingRejectReporterTest, SilentWhenNothingNewWasRefused) {
    buffer_.try_push(cv::Mat(kRows, kCols, CV_8UC3, cv::Scalar::all(1)),
                     tracking::FrameMetadata{});
    EXPECT_EQ(reporter_.poll(kStart + kSecond), 0u);
    EXPECT_EQ(log_.str(), "");
    refuse(1);
    EXPECT_EQ(reporter_.poll(kStart + 2 * kSecond), 1u);
    const std::string after_first = log_.str();
    EXPECT_EQ(reporter_.poll(kStart + 3 * kSecond), 0u);
    EXPECT_EQ(log_.str(), after_first);
}

// The producer refuses frames while the consumer polls; run under TSan.
TEST_F(RingRejectReporterTest, NoRefusalIsLostAcrossThreads) {
    constexpr int kFrames = 20000;
    std::atomic<bool> done{false};
    std::thread producer([&] {
        refuse(kFrames);
        done.store(true);
    });
    std::uint64_t reported = 0;
    std::int64_t now = kStart;
    while (!done.load()) {
        reported += reporter_.poll(now += kSecond);
        std::this_thread::yield();
    }
    producer.join();
    reported += reporter_.poll(now + kSecond);
    EXPECT_EQ(reported, static_cast<std::uint64_t>(kFrames));
    // Catches a missing shape. A wrong store order would almost never show up here;
    // that rests on the release/acquire pair in FrameRingBuffer.
    EXPECT_EQ(log_.str().find("last received 0x0"), std::string::npos);
}

}  // namespace
