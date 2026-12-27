#include "snapshot_feed.hpp"

#include <cmath>

#include "logging.hpp"

namespace tracking {

SnapshotFeed::SnapshotFeed(SnapshotBuilder& builder, SafeForControlEvaluator& evaluator,
                           SpscRing<TrackingSnapshot>& ring, double frame_stale_ms,
                           std::int64_t start_ns)
    : builder_(builder),
      evaluator_(evaluator),
      ring_(ring),
      frame_stale_ns_(static_cast<std::int64_t>(std::llround(frame_stale_ms * 1.0e6))),
      start_ns_(start_ns) {}

void SnapshotFeed::check_overdue(Tracker& tracker, std::int64_t now_ns) {
    // Ties are overdue (>=): the unsafe side wins, as in the predicate.
    if (now_ns - newest_frame_ns_.value_or(start_ns_) < frame_stale_ns_) {
        return;
    }
    tracker.age(now_ns);
    const TrackingSnapshot snapshot = evaluate(tracker.tracks(), now_ns);
    if (!last_overdue_publish_ns_.has_value() ||
        now_ns - *last_overdue_publish_ns_ >= frame_stale_ns_) {
        ring_.try_push(snapshot);
        last_overdue_publish_ns_ = now_ns;
    }
}

SafetyResult SnapshotFeed::publish_frame(const std::vector<Track>& tracks,
                                         std::int64_t frame_capture_ns,
                                         std::int64_t now_ns) {
    newest_frame_ns_ = frame_capture_ns;
    last_overdue_publish_ns_.reset();
    const TrackingSnapshot snapshot = evaluate(tracks, now_ns);
    ring_.try_push(snapshot);  // freshest-wins; never blocks
    return snapshot.safety;
}

TrackingSnapshot SnapshotFeed::evaluate(const std::vector<Track>& tracks,
                                        std::int64_t now_ns) {
    TrackingSnapshot snapshot =
        builder_.build(tracks, newest_frame_ns_.value_or(kNoFrameCaptured), now_ns);
    const SafetyResult safety = evaluator_.evaluate(snapshot, now_ns);
    if (safety.safe != last_safe_) {  // flips only, never per frame
        LOG_INFO("safe_for_control -> {} (reasons=0x{:02x})", safety.safe,
                 safety.unsafe_reasons);
        last_safe_ = safety.safe;
    }
    return snapshot;
}

}  // namespace tracking
