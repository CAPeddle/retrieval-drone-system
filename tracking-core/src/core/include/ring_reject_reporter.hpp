#pragma once

// Warns when the capture ring buffer refuses frames for their size or type.
// Such frames never reach the consumer, so without this a camera that sends
// nothing else looks the same as one that sends nothing at all.

#include "frame_ring_buffer.hpp"

#include <cstdint>

namespace tracking {

// Consumer-thread only. Call poll() on every loop iteration, including those
// where try_pop returned nothing.
class RingRejectReporter {
public:
    // Non-owning: the buffer must outlive the reporter. now_ns is steady_clock.
    RingRejectReporter(const FrameRingBuffer& buffer, std::int64_t now_ns)
        : buffer_(buffer), last_report_ns_(now_ns) {}

    // At most once a second, logs one WARN covering the frames refused since
    // the previous check. Returns the number logged, 0 when nothing was.
    std::uint64_t poll(std::int64_t now_ns);

private:
    const FrameRingBuffer& buffer_;
    std::int64_t last_report_ns_;
    std::uint64_t rejected_at_last_report_ = 0;
};

}  // namespace tracking
