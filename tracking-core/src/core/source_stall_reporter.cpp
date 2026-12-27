#include "source_stall_reporter.hpp"

#include "logging.hpp"

namespace tracking {

namespace {
constexpr std::int64_t kNsPerSecond = 1'000'000'000;
constexpr std::int64_t kStallNs = 1 * kNsPerSecond;
constexpr std::int64_t kFirstFrameNs = 5 * kNsPerSecond;
constexpr std::int64_t kRepeatNs = 10 * kNsPerSecond;
}  // namespace

void SourceStallReporter::poll(std::int64_t now_ns, std::uint64_t frames_captured,
                               std::uint64_t grab_failures) {
    const std::int64_t silent_ns = now_ns - last_frame_ns_;
    if (frames_captured != frames_captured_) {
        if (last_report_ns_.has_value()) {
            LOG_WARN("camera source recovered: frames arriving after {} s without any",
                     silent_ns / kNsPerSecond);
        }
        last_report_ns_.reset();
        frames_captured_ = frames_captured;
        last_frame_ns_ = now_ns;
        failures_at_last_frame_ = grab_failures;
        failures_at_last_report_ = grab_failures;
        return;
    }

    const std::int64_t limit_ns = frames_captured == 0 ? kFirstFrameNs : kStallNs;
    if (last_report_ns_.has_value() ? now_ns - *last_report_ns_ < kRepeatNs
                                    : silent_ns < limit_ns) {
        return;
    }
    // The capture thread retries a failed grab after 1 ms, so a count that has
    // not moved since the last report means the current grab is blocked.
    if (grab_failures != failures_at_last_report_) {
        LOG_ERROR("camera source stalled: no frames for {} s, {} failed grab(s) in that "
                  "time",
                  silent_ns / kNsPerSecond, grab_failures - failures_at_last_frame_);
    } else {
        LOG_ERROR("camera source stalled: no frames for {} s, grab call has not returned",
                  silent_ns / kNsPerSecond);
    }
    last_report_ns_ = now_ns;
    failures_at_last_report_ = grab_failures;
}

}  // namespace tracking
