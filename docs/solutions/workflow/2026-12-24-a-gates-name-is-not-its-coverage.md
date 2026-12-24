---
title: "A Gate's Name Is Not Its Coverage"
captured: 2026-12-24
applies_to: [tracking-core]
tags: [replay-gate, safety-gate, gate-coverage, verification-provenance, testing]
problem_type: pattern
source: internal
applies_when: "Reporting on, or relying on, a named ship gate as evidence that a particular component works — especially when the gate is blocked on hardware and someone is deciding whether to unblock it."
module: tracking-core/tests/cpp_unit
component: detection
---

# A gate's name is not its coverage

## Summary

> **Update, PR #22:** `test_safety_replay.cpp` now also contains suites that run the
> real detector (`LaserDetectorChain`, `LaserDetectorReplayGate`), so the grep below
> finds hits. The lesson stands: `SafetyReplayGate`, the ADR-007 gate itself, still does
> not exercise the detector. Check the suite, not only the file.

The ADR-007 replay gate does not exercise `ModulationDetector`. It never
instantiates it. Laser observations reach the predicate through an **injected**
test helper, `laser_at_floor()`, and the string `modulation_detector` appears
nowhere in `test_safety_replay.cpp` or `test_replay_integration.cpp`.

Before relying on a named gate as evidence for a component, confirm the gate
**constructs that component**. A gate named after the predicate it protects
tells you nothing about which of the predicate's *inputs* are real and which are
injected.

## Context

PR #20 landed `ModulationDetector` — the detector that identifies the laser by
correlating a rolling two-period window against the modulation bin (ADR-005).
Reviewing it on a development machine, the 13 replay tests skipped, because
`TRACKING_REPLAY_DIR` was unset and the Pi 5 holding the recordings was
unreachable.

The reasoning that followed looked sound and was wrong. CLAUDE.md §5 names the
ADR-007 replay gate the non-negotiable v0.3 ship gate. The gate's tests were
skipping. Therefore — so the inference went — the merge caveat is "the replay
gate did not run and needs the Pi 5", implying that powering up the Pi would
produce laser-detection evidence.

It would not. The gate's own source says so, and has said so all along, at
`test_safety_replay.cpp` (the file's header comment):

> The gate over the recorded Pi clips is vacuous for the laser clauses by design
> (no laser detector in v0.3): it proves the pipeline never fabricates
> `safe_for_control=true` from real footage. The injected suites provide the
> counterweight — "always false" cannot pass.

So the correct caveat is not "the gate did not run". It is **"the gate does not
cover this"** — and running it on the Pi would not change that.

## Guidance

1. **Before citing a gate as evidence for component X, grep the gate for X.**
   One search settles it:
   `grep -rn 'modulation_detector' tracking-core/tests/cpp_unit/test_safety_replay.cpp`
   Zero hits means the gate is silent about that component, whatever its name
   says and whatever ship-gate status it carries.

2. **State verification provenance in the words that survive being quoted.**
   "Detector unit-verified, not gate-verified" travels correctly. "221/221
   passed" and "the replay gate needs the Pi 5" both invite the reader to
   conclude more than the evidence supports.

3. **Distinguish three failure shapes, because they need different answers.**
   - *The gate did not run* — an environment gap. Fix the environment.
   - *The gate ran and was green for the wrong reason* — a premise or capability
     problem. See [the scene-assertion
     learning](2026-07-19-replay-gate-premises-are-scene-assertions.md), whose
     rule 3 pairs every zero-false-positive gate with a capability check.
   - *The gate never covered the component* — a **scope** problem. No amount of
     running it helps; the coverage has to be built. This learning is about the
     third, which the other two can disguise.

4. **A by-design limitation recorded only in a source comment will be missed.**
   The disclaimer above is accurate, deliberate and well written, and it was
   still missed — because nobody reading a *result* ("13 skipped") reads the
   file's header comment. If a gate's scope is narrower than its name, that
   belongs where its result is read: the test name, the skip message, the PR
   caveat, or the ticket.

## Why this matters

The cost here was not a bug. Nothing shipped wrong. The cost was a **decision
made on a false premise**: the user was told that powering up the Pi 5 would
discharge the doubt about laser detection, and it would not have. They might
reasonably have gone and done it.

On a system that aims a laser in a home where children are present, the gap
between "the safety gate is green" and "the safety gate examined this component"
is exactly the gap that matters. CLAUDE.md calls a false positive on
`safe_for_control` the cardinal sin; a gate that cannot see the laser channel
cannot report a false positive in it.

## When to apply

- Reporting a merge verdict, a ship-gate status, or a test summary to the user.
- Deciding whether to unblock a hardware-blocked verification step — ask what
  evidence it actually yields before spending the effort. (This is the mirror of
  [decomposing physical blockers](2026-07-19-decompose-physical-blockers-via-remote-probing.md):
  there, a blocked item was more tractable than it looked; here, a blocked item
  yields less than assumed.)
- Writing or amending a gate whose scope is narrower than its name.

## Examples

**Weak (what was said):**

> PR #20 is merge-ready, with one caveat: the §5 on-target gate was not re-run
> and the replay gate tests skip locally, so the Pi 5 needs powering up.

**Strong (what the evidence supports):**

> PR #20 is detector **unit**-verified, not gate-verified. The ADR-007 replay
> gate does not instantiate `ModulationDetector` — it injects laser observations
> via `laser_at_floor()` — so running it on the Pi 5 would add nothing about
> laser detection. What backs this change is 19 detector unit tests over
> synthetic fixtures with provisional thresholds, and mutation testing showing
> those tests have teeth. Real-footage evidence requires the Phase C R11/R12
> gates and a modulated-laser recording, which does not exist yet (plan R14).

## Source links

- `tracking-core/tests/cpp_unit/test_safety_replay.cpp` — header comment stating
  the by-design vacuity for the laser clauses; `laser_at_floor()` is the
  injection helper.
- `docs/adr/ADR-007-geometric-safe-for-control-predicate.md` — the predicate the gate
  protects.
- `docs/plans/2026-07-21-001-feat-modulation-laser-detector-plan.md` — R11 and
  R12 are the gates that will actually cover the detector; R14 records that no
  modulated-laser footage exists.
- Related: [replay-gate premises are scene
  assertions](2026-07-19-replay-gate-premises-are-scene-assertions.md) — the
  adjacent failure, where a green gate means less than its name because the
  detector was blind rather than absent.
