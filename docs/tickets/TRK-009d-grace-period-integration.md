---
id: TRK-009d
status: backlog
subsystem: tracking-core
tier: small
created: 2026-05-31
updated: 2027-01-02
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
- Performance test: full detect cycle (push + correlate + cluster + centroid), median per frame on Pi 5 in Release: ≤ 4 ms for normal scenes, ≤ 6 ms pinned to one core for whole-frame flicker.
- All parent TRK-009 acceptance criteria validated.
- Config field: `laser.grace_period_cycles` (default 2).

## Plan

U1. Add frame counter to `ModulationDetector`; suppress `detect()` output until counter exceeds `grace_period_cycles × frames_per_cycle`.
U2. Surface grace period state via a `is_initialising() -> bool` method for system health to read.
U3. Integrate detector into the pipeline's frame-processing loop (after frame quality assessment, before tracking).
U4. End-to-end unit test: full synthetic sequence through quality → detect → output.
U5. Performance benchmark: time the full `detect()` path on Pi 5 representative frames, assert the limits in Acceptance (≤ 4 ms for normal scenes, ≤ 6 ms pinned for whole-frame flicker).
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
- 2026-12-25: status unchanged. **Detector sped up; the 4 ms budget (U8) is still unproven, because the Pi 5 was not available.** Measured on the development host (x86, Release, one thread, `powersave` governor, load average about 1.2) with `modulation_detector_bench`: push + detect in ms per frame, median of 10 repeats of 60 frames [lowest and highest repeat], p99 over all frames.

  | Scene | before | p99 | after | p99 |
  |---|---|---|---|---|
  | laser on a grey scene | 4.47 [4.44, 4.50] | 4.90 | 1.16 [1.16, 1.18] | 1.24 |
  | no laser | 4.46 [4.44, 4.75] | 5.91 | 1.15 [1.15, 1.17] | 1.22 |
  | light switch | 4.48 [4.47, 4.59] | 5.56 | 1.15 [1.15, 1.18] | 1.37 |
  | whole frame flickering at 15 Hz (worst found) | 5.58 [5.56, 5.65] | 6.33 | 3.44 [3.44, 3.47] | 3.72 |
  | quality gate + ball + laser detector (without laser detector: 1.07 [1.05, 1.10]) | 5.72 [5.71, 5.83] | 6.99 | 2.25 [2.24, 2.33] | 2.80 |

  - With six OpenCV threads (unpinned) the laser scene goes from 3.62 to 1.25 and the flicker scene from 4.75 to 2.36.
  - **Where the time went** (4.5 ms, laser scene): connected components over the full frame 26 %, re/im accumulation 24 %, sum of squares 16 %, plain sum 9 %, everything else 25 %.
  - **The `coef != 0.0` suspicion was right.** 15 of 16 `scaleAdd` calls ran where 8 are needed, because `cos(pi/2)` evaluates to about 6e-17. In proportion to the calls saved, that alone was worth about 0.5 ms.
  - **What changed.** 8-bit window, one row-wise pass, clustering inside the bounding box of the admitted pixels. No threshold, window length, default or predicate changed. Outputs are identical at the shipped window of 8; at other window lengths, which nothing ships, both versions round, and a pixel sitting on a gate can fall the other way (`ModulationEquivalence`).
  - **Worst case.** With admitted pixels across the whole frame (light flickering at 15 Hz) the bounding box saves nothing, and clustering takes about two thirds of the time.
  - **What the Pi may do (estimate, not evidence).** The scalar `psd_strategy_bench` takes 2.89 ms here and 5.11 ms on the Pi, a factor of about 1.8. That would put the ordinary scenes near 2 ms and the worst case near 6 ms, which is over budget.
  - **Unused option.** An integer kernel for the 8-frame window alone took 0.49 ms against 0.86 ms for the general pass. It would be a second code path, so it was left out until a Pi measurement asks for it.
  - **`cv::boundingRect` is not used on purpose.** In OpenCV 4.6 it loses edge pixels of masks whose width is not a multiple of 4. At 640 it was right, but at other widths it could turn an ambiguous window into a detection (found in review, fixed and tested).
  - **Still to run on the Pi 5:** `modulation_detector_bench`, and `ModulationEquivalence.RecordedClips` over the clip library (it skips where the clips are absent).
- 2026-12-25: status unchanged. **A wrong-shaped frame no longer throws out of `push_frame`.** A frame of another size or type, or an empty one, is dropped without an exception, as the "no exceptions on the hot path" rule in `.claude/rules/cpp.md` asks. It does not enter the window or count towards the grace period; it discards the window it interrupts, and the next good frame starts a new one. The owner chose this over stopping with an error.
  - **Logging.** `dropped_frames()` counts them, and the main loop adds the count to its existing once-a-second laser detector warning, so a steady stream gives one line a second. A run of dropped frames counts as one window flush.
  - **Second line of defence.** In the live loop `FrameRingBuffer::try_push` already refuses such a frame, so the detector should never see one. The buffer's own `rejected()` count is not logged anywhere; that was so before and is unchanged.
  - No threshold, default, window length or `safe_for_control` rule changed.
- 2027-01-02: status unchanged. **Whole-frame flicker gets its own limit: 6 ms, pinned to one core (owner's decision). Normal scenes stay at 4 ms.** Both limits apply to the median detector time per frame (push + detect) on the Pi 5 in Release; the p99 is reported beside it. R10 in the plan and the TRK-009 acceptance say the same.

  Measured on the Pi 5 on 2027-01-01 at 21ae5e6 with `modulation_detector_bench`, in ms per frame: five runs pinned (`taskset -c 3`) and five unpinned (four OpenCV threads), each of 10 repeats of 60 frames. Median of the run medians [lowest and highest repeat], worst p99 of the five runs.

  | Scene | pinned | p99 | unpinned | p99 | limit |
  |---|---|---|---|---|---|
  | laser on a grey scene | 2.40 [2.39, 2.40] | 2.44 | 2.28 [2.27, 2.28] | 2.32 | 4 |
  | no laser | 2.37 [2.37, 2.38] | 2.41 | 2.24 [2.23, 2.24] | 2.28 | 4 |
  | light switch | 2.37 [2.37, 2.38] | 2.41 | 2.24 [2.23, 2.24] | 2.27 | 4 |
  | whole frame flickering at 15 Hz | 5.47 [5.47, 5.49] | 5.57 | 3.99 [3.98, 4.02] | 4.18 | 6, pinned |

  - **Reason.** Flicker over the whole frame is an exceptional scene, and it still fits the 16.7 ms frame. The quality gate and ball detector took 3.19 ms pinned on the laser scene; added to 5.47 ms that is about 8.7 ms. This is a sum, not a measurement: the full loop was not timed on the flicker scene.
  - **Conditions.** `ondemand` governor, 2.4 GHz under load, at most 61.5 °C, no throttling. At a lower clock the times grow. The live loop sleeps between frames and its clock was not measured.
  - **The live loop is not pinned.** Only the capture thread is, so neither column is the live loop's own figure.
  - **Recorded clips.** `tools/pi5-remote-test.sh` passed in both builds: 287 tests, 283 passed, 0 failed, 4 skipped. `ModulationEquivalence.RecordedClips` ran. The skips are `LaserDetectorReplayGate` on the four badly exposed clips, where the quality gate rejects every frame.
  - **Still open.** The timing assertion (U8) is not written. No clip contains a laser, so detection of a real laser, and `safe_for_control` with one, still need a session with the real camera.
