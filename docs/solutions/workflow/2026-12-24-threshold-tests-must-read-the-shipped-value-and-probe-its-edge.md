---
title: "Threshold Tests Must Read the Shipped Value and Probe Its Edge"
captured: 2026-12-24
applies_to: [tracking-core]
tags: [threshold-provenance, safety-gate, test-premise, noise-margin, testing]
problem_type: pattern
source: internal
applies_when: "Writing or trusting a test that says a configured threshold rejects something, especially when the margin behind the threshold comes from noise-free arithmetic."
---

# Threshold tests must read the shipped value and probe its edge

## Summary

A test that a threshold rejects a bad input proves little in two common cases: when it
carries its own copy of the threshold, and when its one input sits far from the edge.
The laser detector's rejection tests did both. Loading the shipped value and moving the
input towards the edge exposed two wrong safety claims in a suite that had been green
throughout.

## Context

`ModulationDetector` rejects brightness steps with a purity floor. An ideal step scores
at most 1/3, so the plan set a structural minimum of 0.4 and shipped 0.5, and the config
comment said the margin kept step rejection intact under any later re-derivation.

The tests had their own `psd_power_min` and `psd_purity_min`, equal to the shipped ones
by coincidence, and tried one step height: 78 grey levels.

## What we observed (PR #22)

- **Coupling the tests to `tracking_core.yaml` and then varying the file** showed the
  78-level step getting through at a floor of 0.41, a value the loader accepts.
- **Varying the step height at the shipped 0.5** showed that a 30-level step produced a
  false laser observation in 73 of 150 runs with noise of sigma 3, the fixture's own
  level. At 45 levels and above there were none.
- **Asking what stops the leak** gave a second wrong answer. "Too short to confirm a
  track" is true for a step and false for a two-frame flash, which stays whole inside
  seven consecutive windows. A reviewer found that, not the author.

The 1/3 is noise-free arithmetic. The weakest inputs that still clear the power floor
have the worst signal-to-noise ratio, so the noise moves scattered pixels furthest
exactly there. A strong test signal hides this.

## Guidance

1. **Load the shipped config in any test that backs a safety claim.** Copy it and change
   one field when the test is about that field. Derive input amplitudes from the
   threshold, so they follow it.
2. **Prove the coupling once.** Change the config file, rerun the same binary, and see
   results move. Then restore it.
3. **Sweep the input towards the threshold, with noise on.** The input just above the
   weakest accepted signal is the interesting one, not the strongest.
4. **Treat the loader's permitted range as a claim.** If the loader accepts a value,
   the safety property should hold there; try the edge of the range.
5. **When a leak is real, test the layer that contains it, and require the leak to
   occur.** `LaserDetectorChain.DimLuminanceStepNeverConfirmsALaserTrack` and
   `RepeatingDimFlashNeverBecomesSafe` fail if no false observation happens, so they
   cannot go quiet.
6. **Count fail-closed outcomes as admissions.** Zero detections also describes a
   detector that sees several candidates everywhere. Assert zero ambiguity as well.

Do not move the threshold to make the new test pass. The right value depends on the real
sensor's noise, which is unmeasured (TRK-034).

## Trade-offs

Tests that follow the config can fail when someone changes a threshold on purpose. That
is the point: the change has to be re-justified against the rejection cases.

## Source links

- `tracking-core/tests/cpp_unit/test_modulation_detector.cpp`: `Shipped()`,
  `ExpectNothingAdmitted`
- `tracking-core/tests/cpp_unit/test_safety_replay.cpp`: `LaserDetectorChain`
- Measurements: `docs/tickets/TRK-009d-grace-period-integration.md`, Log
- Related: [a gate's name is not its coverage](2026-12-24-a-gates-name-is-not-its-coverage.md),
  [replay-gate premises](2026-07-19-replay-gate-premises-are-scene-assertions.md),
  [production-binary oracle](../cpp/2026-07-19-production-binary-oracle-for-threshold-provenance.md)
