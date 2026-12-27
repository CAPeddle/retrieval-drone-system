# Drone System — Board

Last updated: 2026-07-26

Workflow defined in [README.md → Workflow](README.md#workflow). Risk register (R-NN / D-NN items) lives in [CLAUDE.md §13](CLAUDE.md).

## Next


## In Progress
- [ ] TRK-035 — Idle main-loop polls retire tracks before they confirm → [story](docs/tickets/TRK-035-idle-main-loop-polls-retire-tracks-before-they-confirm.md)
- [ ] TRK-036 — Camera stall leaves the last safe_for_control on the wire → [story](docs/tickets/TRK-036-camera-stall-leaves-the-last-safeforcontrol-on-the-wire.md)
- [ ] TRK-037 — Lost track hides its replacement and delays safe_for_control → [story](docs/tickets/TRK-037-lost-track-hides-its-replacement-and-delays-safeforcontrol.md)


## Blocked


## Done (recent)

- [x] VIEW-003 — safe_for_control visualisation (2026-07-18)
- [x] VIEW-002 — Python floor viewer (2026-07-18)
- [x] TRK-021 — ZMQ publisher (schema v1) (2026-07-18)
- [x] TRK-020 — safe_for_control predicate incl. TRK-020a/b/c (2026-07-18)
- [x] TRK-019 — Uncertainty propagation (2026-07-18)
- [x] TRK-018 — Z compensation CoordinateMapper (2026-07-18)
- [x] TRK-017 — Homography loader (2026-07-18)
- [x] TRK-016 — Track prediction (2026-07-18)
- [x] TRK-015 — Observation gating (2026-07-18)
- [x] TRK-014 — Track lifecycle state machine (2026-07-18)
- [x] CAM-002 — PoC: Pi3B to Pi5 camera streaming with web viewer (2026-07-15)
- [x] TRK-004 — Async logger (2026-07-16)
- [x] META-014 — Board scripts preserve optional front-matter fields (2026-07-16)
- [x] TRK-005 — Frame ring buffer (2026-07-17)
- [x] TRK-006 — Camera capture thread (2026-07-17)
- [x] TRK-007 — Frame timestamping (2026-07-17)
- [x] TRK-008 — Frame quality assessment (2026-07-17)
- [x] TRK-031 — Replay frame source and recorded scenario library (2026-07-17)
- [x] TRK-010 — Ball detector (2026-07-18)
- [x] TRK-011 — Calibration marker detector (2026-07-18)
- [x] TRK-012 — Intrinsic calibration tool (2026-07-18)
- [x] TRK-013 — Extrinsic calibration tool (2026-07-18)

## Backlog

### Cleanup

- [ ] DOCS-003 — Remove or archive `Claude Synthesised.zip` from working tree
- [ ] DOCS-004 — Write missing `docs/design/v0.3-tracking-visualisation-system-design.md` (CLAUDE.md references it but file does not exist)
- [ ] DOCS-005 — Broader Copilot instruction modernisation
- [ ] VIEW-001 — Promote `viewer/` from `tracking-core/src/viewer/` to top-level dir

### Open decisions (groom before scheduling)

- [ ] META-002 — Choose replay test framework (currently in CLAUDE.md "NOT locked" list; resolves [D-05](CLAUDE.md))
- [ ] META-003 — Choose C++ library set for ZMQ, JSON, config, logging (currently in CLAUDE.md "NOT locked" list)

### Borrowed from external workflow review (2026-05-31)

- [ ] META-004 — Adopt U-IDs in ticket story plans → [story](docs/tickets/META-004-adopt-u-ids-in-plans.md)
- [ ] META-005 — Adopt Parallel Safety Check protocol for subagent dispatch → [story](docs/tickets/META-005-adopt-parallel-safety-check.md)

### v0.3 implementation — infrastructure


### v0.3 implementation — camera hardware (ADR-011)

- [ ] TRK-034 — IMX708 camera bring-up and threshold re-derivation → [story](docs/tickets/TRK-034-imx708-camera-bring-up-and-threshold-re-derivation.md)
- [ ] TRK-032 — libcamera FrameSource for Pi 5 CSI capture → [story](docs/tickets/TRK-032-libcamera-framesource-for-pi-5-csi-capture.md)
- [ ] TRK-033 — Greyscale frame-format migration (CV_8UC3 to CV_8UC1) → [story](docs/tickets/TRK-033-greyscale-frame-format-migration-cv8uc3-to-cv8uc1.md)

### v0.3 implementation — detection

- [ ] TRK-009 — Modulation laser detector (design parent) → [story](docs/tickets/TRK-009-modulation-laser-detector.md)
- [ ] TRK-009a — PSD strategy benchmark → [story](docs/tickets/TRK-009a-psd-strategy-benchmark.md)
- [ ] TRK-009b — Rolling buffer + PSD correlation engine → [story](docs/tickets/TRK-009b-rolling-buffer-correlation.md)
- [ ] TRK-009c — Clustering + centroid extraction → [story](docs/tickets/TRK-009c-clustering-centroid.md)
- [ ] TRK-009d — Grace period + pipeline integration → [story](docs/tickets/TRK-009d-grace-period-integration.md)

### v0.3 implementation — calibration tooling


### v0.3 implementation — tracking


### v0.3 implementation — coordinate mapping


### v0.3 implementation — safety predicate


### v0.3 implementation — export + health

- [ ] TRK-022 — Heartbeat thread (≥1 Hz) → [story](docs/tickets/TRK-022-heartbeat-thread.md)
- [ ] TRK-023 — System health reporting → [story](docs/tickets/TRK-023-system-health-reporting.md)
- [ ] TRK-024 — Calibration health monitoring (ADR-004 Phase 2) → [story](docs/tickets/TRK-024-calibration-health-monitoring.md)

### v0.3 implementation — validation + viewer

- [ ] TRK-025 — Replay test harness (design parent, resolves D-05) → [story](docs/tickets/TRK-025-replay-test-harness.md)
- [ ] TRK-026 — Performance benchmark suite → [story](docs/tickets/TRK-026-performance-benchmarks.md)

### Phase 3 — multi-camera + drone observation

- [ ] CAM-001 — Pi 3B camera streaming node → [story](docs/tickets/CAM-001-pi3b-camera-streaming.md)
- [ ] TRK-027 — Multi-camera observation fusion → [story](docs/tickets/TRK-027-multi-camera-fusion.md)
- [ ] TRK-028 — Drone detector module → [story](docs/tickets/TRK-028-drone-detector.md)
- [ ] MAV-001 — MAVLink adapter (ZMQ → VISION_POSITION_ESTIMATE) → [story](docs/tickets/MAV-001-mavlink-adapter.md)

### Phase 4 — laser control

- [ ] LASER-001 — LaserController adapter (Python + serial) → [story](docs/tickets/LASER-001-laser-controller-adapter.md)
- [ ] LASER-002 — MCU firmware (modulation driver) → [story](docs/tickets/LASER-002-mcu-firmware.md)
- [ ] LASER-003 — Closed-loop laser aiming → [story](docs/tickets/LASER-003-closed-loop-aiming.md)
- [ ] LASER-004 — Servo/galvo accuracy characterisation → [story](docs/tickets/LASER-004-servo-characterisation.md)

### Phase 5 — active calibration

- [ ] TRK-029 — ADR-009 observability validation → [story](docs/tickets/TRK-029-observability-validation.md)
- [ ] TRK-030 — Active calibration refinement → [story](docs/tickets/TRK-030-active-calibration-refinement.md)

### Operational

- [ ] META-008 — Install procedure documentation → [story](docs/tickets/META-008-install-procedure.md)
- [ ] META-009 — Operator startup script → [story](docs/tickets/META-009-operator-startup-script.md)
