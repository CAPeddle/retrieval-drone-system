---
id: TRK-036
status: in-progress
subsystem: tracking-core
tier: design
created: 2026-12-24
updated: 2026-12-27
spec: null
plan: null
blockers: []
---
## Context

The core publishes a snapshot only when it processes a frame. If the camera stops
delivering frames while `safe_for_control` is true, tracks decay internally but nothing
more is published, so the last message on the wire keeps saying `safe: true` with a
frozen `age_ms`. Only the consumer's own staleness timeout covers this (ADR-002: stale
data is worse than missing data), and the >=1 Hz heartbeat ADR-002 calls for is not
implemented. Found by review of TRK-009d, which fixed the same hole for rejected frames.
A stall needs a rule for when a frame counts as overdue, which is a timing decision.

## Acceptance

- With `safe_for_control` true, a camera that stops delivering frames leads to a
  published `safe: false` within an agreed bound.
- Normal gaps between frames never cause a flip to false.
- A test stalls the source and checks the published message, not only internal state.

## Plan

U1. Agree the overdue bound with the user, together with TRK-035 (same idle branch). Agreed: 100 ms.
U2. Write the failing stall test.
U3. Evaluate and publish from the idle branch once a frame is overdue.

## Log

- 2026-12-24: created. Status: backlog.
- 2026-12-27: backlog → in-progress. The owner agreed a 100 ms limit; implemented in a draft PR stacked on TRK-035.
- 2026-12-27: status unchanged. **A stopped camera now leads to a published `safe: false`.** `SnapshotFeed` builds, evaluates and queues every snapshot. Each loop iteration it also checks the age of the newest processed frame; from `safe_for_control.frame_stale_ms` (100) on it publishes without a frame, then repeats every 100 ms. The check runs before a popped frame is processed, so a frame that ends a gap cannot carry `safe: true` across it. Every frame is now evaluated with a clock reading taken after processing, so a frame that goes stale inside a held-up loop is not published as safe. Before the first frame, age counts from loop start and `frame_capture_timestamp_ms` is 0.
  - 100 ms is about six frames at 60 fps, an estimate and not a measurement. No ADR-007 clause changed (see its 2026-12-27 clarification). The new config field is required, so an older config file fails at startup.
  - **Measured on the development host** (x86, Release, `--replay` on a named pipe, still ball with aligned laser, pipe stopped for 2 s so that the grab blocks): before, the last message stayed `safe: true`; after, the first `safe: false` was published 100 ms after the last capture, no later message in the stall was safe. After a 2 s stall safe returned 344-360 ms after frames resumed. After stalls of 120-400 ms it took 0.8-1.5 s, before and after this change (single runs), probably because a Lost track hides its replacement in the snapshot until it retires.
  - Freezing the whole process for 300 ms while safe: before, 4 `safe: true` messages for frames over 100 ms old in 25 freezes; after, 0 in 26.
  - **Not covered:** a snapshot already queued when the export thread is held up, an old image that the driver delivers as a new frame, and a core that exits or hangs while safe (TRK-022 heartbeat, consumer staleness rule).
  - No automated test runs `main.cpp`: the tests repeat its order of calls, so removing the `check_overdue` call there would not fail them. The live path was checked by hand with the runs above.
  - **Still to run on the Pi 5:** `tools/pi5-remote-test.sh`, and a stall with the real camera, whose normal frame gaps have not been measured.
