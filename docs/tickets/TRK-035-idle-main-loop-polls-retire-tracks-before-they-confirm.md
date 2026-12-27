---
id: TRK-035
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

`main.cpp` calls `tracker.update()` with no observations on every empty ring-buffer
poll, about once per millisecond. A Provisional track is deleted after two consecutive
missed cycles (`kProvisionalMissLimit`), so at 60 fps a new track normally dies before
the next frame can observe it. It confirms only when frames happen to queue up. Ball and
laser are both affected. The failure is in the safe direction (`safe_for_control` stays
false), and it predates the laser detector: the replay harnesses tick once per frame, so
they never see it.

Measured 2026-12-24 on the dev host, running the real binary with `--replay` on a
synthetic clip of a static ball and an aligned modulated laser: the shipped loop reached
`safe_for_control=true` in 2 of 6 runs of 3.8 s, after 2.0 s and 2.6 s. With the idle
update removed it did so in 4 of 4 runs, after 0.34-0.36 s.

The fix changes which cycles count as a miss (v0.3 slice plan R3/R4) and makes
`safe_for_control=true` reachable in the live process, so it needs the user's decision.

## Acceptance

- A track observed on every captured frame confirms after `confirm_threshold` frames,
  however many empty polls fall between them.
- Confirmed, Predicted, Occluded and Lost tracks still decay on the capture clock while
  no frame arrives (plan R4).
- A test drives empty polls between frames and fails on the current behaviour.

## Plan

U1. Agree the semantics with the user. Suggested: an empty poll ages tracks by time but
    does not count as a missed cycle for a Provisional track.
U2. Write the failing test: empty polls between frames, track must still confirm.
U3. Make the change in `Tracker`/`Track`.
U4. Re-run the replay gates and the `--replay` measurement above.

## Log

- 2026-12-24: created. Status: backlog. Found while running the real binary for TRK-009d.
- 2026-12-27: backlog → in-progress. The owner agreed that an empty poll is not a missed cycle; implemented in a draft PR.
- 2026-12-27: status unchanged. **Empty polls no longer count as missed cycles.** `Tracker::age()` replaces the empty `update()` in the idle branch. Confirmed and later states decay on the capture clock as before. A Provisional track is deleted after two frames without it, as before, or once it is `occlude_timeout_ms` (200 ms) old while no frame arrives, so that a sighting from before a camera stall cannot count towards confirmation after it. Using that existing limit is an implementation choice, not a measured value.
  - **Tests.** `SafetyHarness` now polls once per millisecond between frames, like `main.cpp`. With the old behaviour that alone fails six existing safety tests; it ticked once per frame before, which hid the fault.
  - **Measured on the development host** (x86, Release, `--replay`, 60 fps, 3.8 s runs, synthetic clips): still ball with an aligned 15 Hz laser, safe in 0 of 6 runs before and 6 of 6 after, 0.35-0.38 s from the calibration log line. Laser 30 cm from the ball: never safe, 3 runs before and 3 after.
  - No threshold, default or `safe_for_control` rule changed. But the live process now does reach `safe_for_control=true`, so the open hole in TRK-036 (a stalled camera leaves the last `safe: true` on the wire) matters more.
  - **Review fix.** `Tracker::update()` now applies the same 200 ms limit before it matches observations. Until then, a frame arriving after the limit but before the next empty poll could still add to an old sighting.
  - **Still to run on the Pi 5:** `tools/pi5-remote-test.sh` with the recorded clips; the 20 tests that need footage or its library skip on the development host.
