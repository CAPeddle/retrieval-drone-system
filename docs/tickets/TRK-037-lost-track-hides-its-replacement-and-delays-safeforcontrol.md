---
id: TRK-037
status: in-progress
subsystem: tracking-core
tier: small
created: 2026-12-27
updated: 2026-12-27
spec: null
plan: null
blockers: []
---
## Context

After a camera stall of about 90 ms or more, `safe_for_control` came back only about 1200 ms after the last sighting before the stall, however soon the objects were tracked again. The laser window needs 8 new frames, so by the first new laser sighting the old laser track is over `occlude_timeout_ms` (200) old and Lost. A new track replaces it and confirms, but `SnapshotBuilder` used the first track of each type, and the Lost one comes first until it retires at `retire_timeout_ms` (1000). The predicate therefore judged a dead track. The failure is in the safe direction. The same happens to the ball once a gap reaches 200 ms, and after any other loss of that length (covered lens, ball moved beyond the gate). Noticed in TRK-036.

## Acceptance

- The snapshot shows the live track of a type when there is one, and otherwise the newest Lost track.
- After a stall, safe returns one dwell after the tracks are Confirmed again, whatever the length of the stall.
- The replacement confirms on `track.confirm_threshold` sightings of its own; none of the Lost track's sightings count.
- No threshold, clause, dwell or existing assertion changes.

## Plan

U1. Measure the real binary over several stall lengths, repeated, and record which clause holds safe back.
U2. Write failing tests: slot selection in `SnapshotBuilder`, and stalls through the real laser detector.
U3. Select the live track in `SnapshotBuilder::build()`.
U4. Clarify ADR-007 (which track a clause reads), plan R3 and CONCEPTS.
U5. Full tests in Release and Debug, then repeat U1.

## Log

- 2026-12-27: created. Status: backlog.
- 2026-12-27: backlog → in-progress. The owner asked for the cause and a fix in a draft PR.
- 2026-12-27: status unchanged. **The snapshot now shows the live track instead of a Lost one.** `SnapshotBuilder::build()` picks the live track of each type, or the newest Lost one when there is none. Tracker, predicate, thresholds and dwell are unchanged; ADR-007 now says which track a clause reads.
  - **Measured on the development host** (x86, Release, `--replay` on a named pipe, 60 fps synthetic frames, still ball with aligned 15 Hz laser, 12 stalls per length before and after). Time from the first frame after the stall to the first `safe: true` received, median (min-max) in ms:

    | Stall | Before | After |
    |---|---|---|
    | 60 | 309 (304-325) | 313 (304-334) |
    | 90 | 1138 (1122-1151) | 359 (337-362) |
    | 120 | 1101 (1088-1109) | 355 (338-364) |
    | 150 | 1071 (1061-1079) | 357 (338-362) |
    | 200 | 1022 (1004-1031) | 352 (337-364) |
    | 300 | 922 (912-929) | 359 (344-366) |
    | 400 | 818 (804-825) | 358 (351-363) |
    | 600 | 621 (604-627) | 360 (338-367) |
    | 900 | 361 (340-403) | 356 (340-366) |
    | 1200 | 355 (337-363) | 361 (338-363) |

  - **Alternatives ruled out as the cause of the excess.** Laser window refill, confirmation (3 sightings) and dwell are all still there and add up to the remaining 360 ms or so. Before the change `LaserNotConfirmed` was reported until the old track retired, while the tracker already held a Confirmed replacement; the excess shrank one for one with the stall length, which only a timer started before the stall explains.
  - No `safe: true` was received during a stall. With the laser 30 cm from the ball: 0 safe messages in 4044, over 24 stalls.
  - **Unchanged, and worth knowing:** a track that is only Predicted or Occluded returns to Confirmed on one sighting (plan R3). A ball after a gap under 200 ms does so; the laser window refill and the dwell still have to pass before safe.
  - **Still to run on the Pi 5:** `tools/pi5-remote-test.sh` and a stall with the real camera.
