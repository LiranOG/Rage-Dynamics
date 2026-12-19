# Roadmap

This roadmap lists research milestones and their entry conditions. It promises no dates, no fixed number of
work packages and no feature. A milestone starts only when its prerequisites are met **and** it is separately
authorized. Each milestone may be split, reordered, cancelled or renumbered as evidence changes. Version
numbers below are tentative.

## Current position

`0.5.0-alpha` connects the synthetic Tier A solver and the mock session to versioned synthetic input and telemetry
records in one offline program (INT-02). `0.4.0-alpha` was the offline FFB-03 baseline. Physical output is prohibited and game integration is blocked. See [docs/PROJECT_STATUS.json](docs/PROJECT_STATUS.json).

## Milestones

| Milestone | Content | Physical output | Prerequisites | Tentative version |
|---|---|---|---|---|
| PUB-01, PUB-01-PUBLISH | Public source preview: documentation, GPL-3.0-only license, engineering changelog, offline CI, provenance and publication gates | None | Owner approval of each publication step | `v0.4.0-alpha` |
| INT-01A, INT-02, PUB-02 | Synthetic wire records, offline integration host, public release preparation | None | Owner approval of each publication step | `v0.5.0-alpha` |
| FFB-04 | Device bench without torque: capability report, exclusive-ownership lifecycle, stop path. **Partial**: the offline contract exists and the read-only capability report passed; the supervised bench (G04-E) is blocked | None intended | New explicit owner authorization, a written hardware safety plan and proven host behaviour | Not assigned |
| FFB-05 | Low-gain bring-up, Tier A only: torque sign, honoured effect duration, update rate, fault handling, stability. Would complete G01. | Yes, low gain | FFB-04 plus separate written authorization with command, gain and session caps | Not assigned |
| FFB-06 | Device characterization: dead band, linearity, validated lookup format, calibration record with uncertainty | Yes | FFB-05 plus an approved measurement method | Not assigned |
| FFB-07 | Tier B estimator on synthetic data with uncertainty labels; physics *estimation* only, never writing vehicle physics | None | FFB-02 (FFB-06 optional for calibrated units) | Not assigned |
| FFB-08 | Game adapter, read-only shadow mode | Tier A only | **Blocked**: requires an authorized game environment and a permitted interface | Not assigned |
| FFB-09 | Live Tier B/C feedback from real telemetry | Yes | **Blocked**: FFB-08 and real-telemetry safety evidence | — |
| UI (optional) | Configuration and diagnostics interface | — | Stable contracts | Not assigned |
| QA and release | Independent QA, packaging, install and uninstall, signed binaries if a process exists | — | All prior gates | `v1.0.0-rc.1`, `v1.0.0` |

## Dependencies and blocked work

```mermaid
flowchart TD
  PUB01["PUB-01 public preview"] --> FFB04["FFB-04 no-torque bench"]
  FFB04 --> FFB05["FFB-05 low-gain bring-up"]
  FFB05 --> FFB06["FFB-06 characterization"]
  FFB02done["FFB-02 (done)"] --> FFB07["FFB-07 Tier B synthetic"]
  FFB07 --> FFB08["FFB-08 game adapter, shadow (BLOCKED)"]
  FFB06 -.optional.-> FFB07
  FFB08 --> FFB09["FFB-09 live Tier B/C (BLOCKED)"]
  FFB09 --> REL["QA, 1.0 release candidate"]
```

Reading the diagram: hardware milestones FFB-04 to FFB-06 form one chain; the synthetic Tier B work
(FFB-07) depends only on finished offline work; both game milestones are blocked until an authorized
game environment and a documented or permitted interface exist.

## Preconditions that apply everywhere

- **Hardware.** Every physical step needs current, explicit authorization, a supervised procedure and a stop
  plan. Automated tests never touch hardware.
- **Game.** Only authorized builds and documented or permitted interfaces. No leaked, repacked or modified
  game files, no reverse-engineered offsets, no circumvention tooling.
- **Physics.** Vehicle dynamics replacement is deferred. The game remains authoritative for vehicle physics.
- **Public beta and 1.0** need their own independently justified gates: safety evidence on real hardware,
  calibration, documented limitations, reproducible builds, license and notices, and release verification.
- **Changelog.** Every milestone above adds a full work package record to [CHANGELOG.md](CHANGELOG.md), and
  every version is promoted from a complete *Unreleased* section
  ([policy](docs/RELEASE_PROCESS.md#changelog-policy)).

## Open items carried forward

Stuck-actuator containment; host overrun and 1000 Hz availability; telemetry backlog (N1) and far-future sink time
(N2) in the offline host; G2-TRUST and G3-CLOCK; per-cause stop telemetry and dropped-queue
diagnostics; WP03-INPUT-01; WP03-R-CLUTCH-01; legacy findings X-05, X-07, X-10 and A01; real device
polarity and calibration. See [docs/LIMITATIONS.md](docs/LIMITATIONS.md).
