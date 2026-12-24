---
id: TRK-009d
status: backlog
subsystem: tracking-core
tier: small
created: 2026-05-31
updated: 2026-12-24
depends_on:
  - "TRK-009c"
spec: null
plan: null
blockers: []
---

## Context

Child of TRK-009. Implements the startup grace period (ADR-005: 2 full modulation cycles = ~134 ms before any detections emitted) and integrates the complete modulation detector into the pipeline's frame-processing loop. Runs the parent ticket's full acceptance validation.

## Acceptance

- Grace period: first `2 × (fps / modulation_freq)` frames (default: 8 frames at 60fps/15Hz) produce no detections regardless of input.
- Grace period state reflected in `system_health.tracker_state = INITIALISING` until complete.
- Detector integrated into pipeline: consumer thread calls `push_frame()` then `detect()` after quality assessment passes.
- End-to-end test: synthetic modulated sequence → correct detection after grace period, no detection during grace period.
- Performance test: full detect cycle (push + correlate + cluster + centroid) ≤ 4 ms on Pi 5.
- All parent TRK-009 acceptance criteria validated.
- Config field: `laser.grace_period_cycles` (default 2).

## Plan

U1. Add frame counter to `ModulationDetector`; suppress `detect()` output until counter exceeds `grace_period_cycles × frames_per_cycle`.
U2. Surface grace period state via a `is_initialising() -> bool` method for system health to read.
U3. Integrate detector into the pipeline's frame-processing loop (after frame quality assessment, before tracking).
U4. End-to-end unit test: full synthetic sequence through quality → detect → output.
U5. Performance benchmark: time the full `detect()` path on Pi 5 representative frames, assert ≤ 4 ms.
U6. Validate all TRK-009 parent acceptance criteria; update parent Log on completion.

## Log

- 2026-05-31: created. Status: backlog. Final child of TRK-009; integrates everything.
- 2026-12-24: status unchanged (the board tooling cannot track lettered ids; same as 009a-c). Plan U6 and U7 implemented and verified on the dev host only, against synthetic laser footage. Outstanding: `tools/pi5-remote-test.sh`, the recorded-clip gates, and the 4 ms budget (U8), all of which need the Pi 5. Deviations and findings:
  - **Step rejection is not absolute at the shipped `psd_purity_min` of 0.5.** The 1/3 worst-case step purity (KTD-2) is noise-free arithmetic. With temporal noise of sigma 3 grey levels, a 30-level luminance step produced a false laser observation in 73 of 150 synthetic runs (160x120 crop, area cap lifted), and at a floor of 0.41, which the loader accepts, the suite's own 78-level step gets through as well. No single step out of 6000 (sigma 2-6, 25-60 levels) confirmed a track, but a two-frame flash of 34-38 levels did in 2 of 120 runs, and one repeating every 8 frames in 5 of 6 (reviewer's measurement). `safe_for_control` stayed false throughout, held by the speed, alignment and dwell clauses rather than by clause 3. Threshold choice left to TRK-034.
  - **Noise ceiling.** At `psd_power_min` 2500 a true dot is found up to about sigma 6 and lost to fail-closed ambiguity from about sigma 8. The real sensor's temporal noise is unmeasured.
  - **A saturated ball hides the laser.** A dot on a surface already at 255 has no headroom to modulate, so that scene can never become safe.
  - **Ambiguity and flush counts are logged at 1 Hz, not published in `system_health`** (plan R6): that is a wire-schema change, left to TRK-023.
  - The live loop rarely confirms any track; see TRK-035.
  - **Rejected frames now go through the predicate and the publisher.** Before, a covered lens left the last `safe: true` standing on the wire. A full camera stall still does; see TRK-036.
  - **Capture at about 41-45 fps blinds the detector without a flush**, because the gaps stay under the 25 ms ceiling while 15 Hz moves off the bin (reviewer's measurement). It fails safe but only the frame-rate log line shows it.
