# Architecture

This page separates what **exists** in `0.4.0-alpha` from what is **planned**. Planned parts are design
intent only. They have no code in this repository.

## Repository layout

| Path | Contents | Status |
|---|---|---|
| `core/hardware` | `IHardwareBackend`, `Session` lifecycle, device identity, capability and sample records | Exists |
| `core/input` | Normalization of raw samples to `InputState`, edge events and debounce | Exists |
| `core/calibration` | Versioned calibration profiles (v1, v2), multi-pose reduction, migration | Exists (format only; no valid physical calibration) |
| `core/timing` | Monotonic timing helpers and a paced slot scheduler with miss accounting | Exists |
| `core/safety` | v1 in-memory supervisor with mock sink (legacy, Nm-tagged mock values) | Exists, mock only |
| `core/ffb` | Contracts, configuration, telemetry registry, mock session, serialization, Tier A solver, detector, eligibility, output runtime, pipeline | Exists, offline and mock only |
| `adapters/hardware/directinput` | DirectInput 8 **input** backend and decoder | Exists, input only |
| `adapters/hardware/mock` | Scripted mock backend | Exists |
| `apps/wheel_probe` | Command-line probe: inventory, capabilities, recording, calibration, mock mode | Exists |
| `schemas` | JSON schemas, CSV registry and format documentation | Exists |
| `tests` | Unit, integration, audit, simulation and FFB-03 groups, synthetic fixtures | Exists |
| Game adapter | Read-only telemetry from an authorized game interface | **Planned, blocked** |
| Physical FFB output backend | Device effect lifecycle with finite duration and stop path | **Planned, not authorized** |
| Configuration or diagnostics UI | Optional | **Planned** |

## Input path (exists, input only)

```mermaid
flowchart LR
  DEV["Controller"] -->|"DirectInput 8, non-exclusive, background, read-only"| DI["DirectInput backend"]
  MOCK["Mock backend"] --> SES["Session (lifecycle, status)"]
  DI --> SES
  SES --> RAW["RawDeviceSample"]
  RAW --> NORM["Normalize with profile"] --> STATE["InputState"]
  STATE --> OUT["wheel_probe JSON Lines"]
```

The DirectInput backend opens a device only in the probe's non-mock modes, which require an explicit
`--supervised` flag. It sets the cooperative level to non-exclusive background access and uses only
enumeration, capability, property-read, format, acquire, poll and state calls.
`scripts/public/source_guard.py` fails if effect, escape, HID output or similar calls appear in the sources
or if that call set changes. The probe is a development measurement
tool, not an end-user utility.

Known device behaviour handled here: after each `Acquire`, the tested device briefly reported a synthetic
centred state. The backend treats such samples as pending during a bounded warm-up (historical fix DEF-01).

## FFB path (exists, offline and mock only)

```mermaid
flowchart LR
  IN["InputFrame: rim angle and velocity (sole rim authority)"] --> CAND["TierASolver::candidate"]
  TEL["TelemetryFrame: synthetic bench, TEL-03 half travel"] --> CAND
  CAND --> SESS["MockSession: header and chronology checks, Hold semantics, lease"]
  SESS --> MON["Monitor: growth, speed and fast-oscillation trips"]
  MON --> ELIG["Eligibility: allowlisted solver, session and model revisions"]
  ELIG --> PUB["Runtime::publish (single call site)"]
  PUB --> Q1["SPSC ring, capacity 8"] --> OWNER["Output owner thread"]
  OWNER --> Q2["SPSC ring"] --> ACT["Actuator thread: timed transport, finite effect store"]
  WD["Watchdog thread: heartbeat deadline"] -.irreversibly closes admission.-> PUB
  ACT --> REP["Report: applications, expiry, observed zero"]
```

- **Units and labels.** Tier A output is `NORMALIZED` in `[-1, 1]`, provenance `SYNTHETIC`, confidence `NONE`.
  The solver never produces newton-metres. Physical unit domains exist in the contracts only to be rejected
  on this path.
- **Composition.** Centring, damping, friction and soft lock are each clamped to their own signed budget and
  summed in a fixed order. The aggregate is never clipped to hide an inconsistent budget.
- **Lease.** Every packet carries an absolute expiry derived from the shortest upstream age. The transport and
  actuator honour it independently of the producer.
- **Threads.** One producer owns pipeline, session, solver and monitor. One owner thread dispatches. A
  separate actuator thread owns the transport delay state and effect store. The watchdog reads one atomic
  deadline and can only close admission. An atomic word with a reserved stop bit arbitrates commits.
- **Stop confirmation.** A stop is confirmed only by an observed zero at or after the request, for the same
  epoch and the last applied command. Intent flags or an earlier zero do not count.
- **Isolation.** The FFB libraries and FFB-03 executables link no device adapter.
  `scripts/ffb03_images.py` audits their imports and object symbols.

## Legacy components kept for compatibility

`core/safety/supervisor.*` (v1) and the v1 bridge in the mock session remain because historical tests
exercise them. They use mock values tagged as newton-metres. These tags are not calibrated physical values.
Several legacy findings remain open (see [LIMITATIONS.md](LIMITATIONS.md)). New work uses the offline
pipeline.

## Planned components (not in this repository)

- A physical output backend that owns the device on one thread, uses finite-duration effects and has a
  verified stop path. Not authorized.
- A read-only game adapter that maps an authorized game interface to `TelemetryFrame`, first in shadow mode.
  Blocked.
- Tier B and C estimators that estimate steering torque from vehicle state without writing vehicle physics.
  Planned for synthetic data first.

## Platform support

| Platform | Status |
|---|---|
| Windows x64, MSVC (VS 2022 toolset 14.4x), Ninja | Full CMake project, all 57 groups |
| Linux, GCC (C++20) | Supplementary offline subsets only, via `scripts/ffb02_portable.sh` and `tests/ffb03/portable.sh`. Not a supported runtime. |
| Other | Not supported |
