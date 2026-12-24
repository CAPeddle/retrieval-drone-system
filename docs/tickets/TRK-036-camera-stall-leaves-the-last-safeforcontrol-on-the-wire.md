---
id: TRK-036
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

U1. Agree the overdue bound with the user, together with TRK-035 (same idle branch).
U2. Write the failing stall test.
U3. Evaluate and publish from the idle branch once a frame is overdue.

## Log

- 2026-12-24: created. Status: backlog.
