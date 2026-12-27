#pragma once

// TRK-036: turns the tracker's state into published snapshots. A processed frame
// always produces one. When frames stop, are late, or never arrive, the feed
// evaluates and publishes on its own, so the last safe_for_control=true cannot
// stand on the wire.

#include <cstdint>
#include <optional>
#include <vector>

#include "safe_for_control.hpp"
#include "snapshot_builder.hpp"
#include "spsc_ring.hpp"
#include "track.hpp"
#include "tracker.hpp"
#include "tracking_snapshot.hpp"

namespace tracking {

// Main-loop thread only. All times are steady_clock ns, the clock that stamps
// FrameMetadata::capture_timestamp_ns when a grab returns. A driver that hands
// over an old image as a new frame therefore cannot be detected here.
class SnapshotFeed {
public:
    // Non-owning references, which must outlive the feed. `start_ns` stands in for
    // the newest frame until one arrives.
    SnapshotFeed(SnapshotBuilder& builder, SafeForControlEvaluator& evaluator,
                 SpscRing<TrackingSnapshot>& ring, double frame_stale_ms,
                 std::int64_t start_ns);

    // Call every loop iteration, before processing a frame popped in it: a frame
    // that ends a gap must not hide the gap. Does nothing until the newest
    // processed frame is frame_stale_ms old. From then on it ages the tracks, which
    // leaves none Confirmed, so the ADR-007 predicate fails. Every call re-anchors
    // the dwell; a snapshot is published at once and then every frame_stale_ms.
    void check_overdue(Tracker& tracker, std::int64_t now_ns);

    // Publishes the state after a processed frame, rejected frames included, and
    // returns its safety result. `now_ns` is read after processing, so the frame's
    // age includes the time that took.
    SafetyResult publish_frame(const std::vector<Track>& tracks,
                               std::int64_t frame_capture_ns, std::int64_t now_ns);

private:
    TrackingSnapshot evaluate(const std::vector<Track>& tracks, std::int64_t now_ns);

    SnapshotBuilder& builder_;
    SafeForControlEvaluator& evaluator_;
    SpscRing<TrackingSnapshot>& ring_;
    std::int64_t frame_stale_ns_ = 0;
    std::int64_t start_ns_ = 0;
    std::optional<std::int64_t> newest_frame_ns_;           // capture time
    std::optional<std::int64_t> last_overdue_publish_ns_;   // set while overdue
    bool last_safe_ = false;
};

}  // namespace tracking
