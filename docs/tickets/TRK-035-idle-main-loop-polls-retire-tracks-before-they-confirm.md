---
id: TRK-035
status: backlog
subsystem: tracking-core
tier: design
created: 2026-12-24
updated: 2026-12-24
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
