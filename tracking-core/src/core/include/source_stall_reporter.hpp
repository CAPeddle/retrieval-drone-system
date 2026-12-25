#pragma once

// Reports a frame source that stops delivering, whether its grabs keep failing
// or one grab blocks and never returns.

#include <cstdint>
#include <optional>

namespace tracking {

// Consumer-thread only. Call poll() on every loop iteration, including those
// where try_pop returned nothing: a stopped source never fills the buffer.
class SourceStallReporter {
public:
    // now_ns is steady_clock.
    explicit SourceStallReporter(std::int64_t now_ns) : last_frame_ns_(now_ns) {}

    // Takes CaptureThread's frames_captured() and grab_failures(). Logs an ERROR
    // once no frame has been captured for 1 s (5 s before the first frame, for
    // camera start-up), repeats it every 10 s, and logs one WARN when frames
    // return. Frames the ring buffer refuses count as captured, so they are not
    // a stall; RingRejectReporter covers those.
    void poll(std::int64_t now_ns, std::uint64_t frames_captured,
              std::uint64_t grab_failures);

private:
    std::int64_t last_frame_ns_;  // start-up time until the first frame
    std::optional<std::int64_t> last_report_ns_;  // set while stalled
    std::uint64_t frames_captured_ = 0;
    std::uint64_t failures_at_last_frame_ = 0;
    std::uint64_t failures_at_last_report_ = 0;
};

}  // namespace tracking
