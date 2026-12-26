#include "ring_reject_reporter.hpp"

#include "logging.hpp"

#include <opencv2/core.hpp>

namespace tracking {

namespace {
constexpr std::int64_t kReportIntervalNs = 1'000'000'000;
}  // namespace

std::uint64_t RingRejectReporter::poll(std::int64_t now_ns) {
    if (now_ns - last_report_ns_ < kReportIntervalNs) {
        return 0;
    }
    last_report_ns_ = now_ns;

    const std::uint64_t rejected = buffer_.rejected();
    const std::uint64_t refused = rejected - rejected_at_last_report_;
    rejected_at_last_report_ = rejected;
    if (refused == 0) {
        return 0;
    }
    const FrameRingBuffer::FrameShape got = buffer_.last_rejected_shape();
    LOG_WARN("capture buffer: refused {} frame(s) in the last second: expected {}x{}, "
             "{} channel(s), depth {}; last received {}x{}, {} channel(s), depth {}",
             refused, buffer_.cols(), buffer_.rows(), CV_MAT_CN(buffer_.type()),
             CV_MAT_DEPTH(buffer_.type()), got.cols, got.rows, CV_MAT_CN(got.type),
             CV_MAT_DEPTH(got.type));
    return refused;
}

}  // namespace tracking
