# RAGE DYNAMICS

**Independent steering-wheel input and synthetic force-feedback research engine in C++20; planned game integration.**

> **Status: `0.5.0-alpha` — Unified Offline Integration Engine, an offline research preview.**
> This is not a game mod, not a hardware force-feedback driver, not an installer and not a 1.0 release.
> No physical motor output is implemented or authorized. Game integration is blocked: there is no GTA VI
> adapter and nothing here can be used in a game. Everything that computes force here runs on synthetic data,
> in normalized units, against mock outputs.

RAGE DYNAMICS is an unofficial, independent project. It is not affiliated with, endorsed by or
sponsored by Rockstar Games, Take-Two Interactive, Thrustmaster or any other vendor. The project name does
not refer to, and implies no connection with, any game engine, publisher or product with a similar name.
Product names appear only as factual compatibility references.

License: [GPL-3.0-only](LICENSE). Source-only release; no binaries are published.

## What exists today

| Area | Status | Notes |
|---|---|---|
| Native Windows DirectInput input probe (`wheel_probe`) | Implemented, **input only** | Non-exclusive, background, read-only access. No effect creation or output calls (enforced by a source guard and binary import audits). |
| Supervised physical input test on a Thrustmaster T300 | Historical result only | Owner-supervised input-only runs passed in an earlier milestone. They are **not** physical validation of this release's FFB code. |
| Supervised read-only capability query (T0) on the same wheel | Historical result only | One session on 2026-12-17 read identity and driver-declared capabilities with a private diagnostic. No force was sent. It is **not** proof of force output. |
| Mock hardware backend and deterministic fixtures | Implemented | Default for all examples and tests. |
| Versioned contracts for input, telemetry, torque domain, configuration | Implemented, offline | JSON schemas under [`schemas/`](schemas). |
| Tier A synthetic solver (centring, damping, friction, soft lock) | Implemented, offline | Output is `NORMALIZED`, `SYNTHETIC`, confidence `NONE`. Not newtons-metres, not calibrated. |
| Oscillation detector and growth monitor | Implemented, mock only | Validated only on a narrow synthetic family. See [limitations](docs/LIMITATIONS.md). |
| Deterministic simulated steering plant | Test tooling | Virtual plant for stability sweeps. Its parameters are not hardware values. |
| Mock output pipeline: owner thread, timed transport, virtual actuator, watchdog, lease expiry | Implemented, mock only | Tested in a bounded mock envelope. No hard real-time guarantee. |
| Offline integration host (`rd_int02_host`): synthetic input and telemetry records, 250/500/1000 Hz scheduling, solver, mock session, inert sink | Implemented, offline | Single-use grants, bounded leases and queues, fail-closed recovery. The sink only records or rejects commands. See [docs/INT_02.md](docs/INT_02.md). |
| RDB1 wire records and test transport | Implemented, offline | Trusted local test processes and memory only. No authentication. See [schemas/RDB1.md](schemas/RDB1.md). |
| Device bench contract | Implemented, fake device only | Portable logic for a future non-actuating bench. No platform code is included. |
| Physical force-feedback output | **Not implemented, prohibited** | Requires separate authorization, a safety plan and new evidence. |
| Game integration | **Blocked** | No authorized game interface exists. No game files, offsets or hooks are used or accepted. |
| Vehicle physics replacement | **Deferred** | Out of scope. The game remains authoritative for vehicle dynamics. |

Key open gates: G01 and FFB-04 `PARTIAL`, G04-E (supervised device bench) `BLOCKED`, FFB-05 (first physical
output) `NO GO`, calibration `INVALID`, motor polarity `UNKNOWN`, physical output `PROHIBITED`. Stable measured
operation at 1000 Hz is not established. See [project status](docs/PROJECT_STATUS.json)
and the [evidence summary](docs/EVIDENCE_SUMMARY.md).

## Architecture at a glance

```mermaid
flowchart LR
  subgraph Offline["Offline, synthetic, mock-only (this release)"]
    IN["InputFrame<br/>(rim angle, velocity)"] --> SOL["Tier A solver<br/>NORMALIZED / SYNTHETIC"]
    TEL["Synthetic bench telemetry"] --> SOL
    SOL --> SES["Mock session<br/>validation, lease, eligibility"]
    SES --> OWN["Output owner thread"]
    OWN --> TR["Timed memory transport"]
    TR --> ACT["Virtual actuator"]
    WD["Watchdog"] -.closes admission.-> OWN
  end
  DI["wheel_probe<br/>DirectInput input only"] -.not connected to the FFB path.-> IN
  GAME["Game adapter"]:::blocked
  HW["Physical FFB device output"]:::blocked
  classDef blocked fill:#eee,stroke:#999,stroke-dasharray: 4 4,color:#666
```

The offline integration host combines RDB1 synthetic input and telemetry with the same solver and mock session.
Its commands end in an in-memory sink.

The input probe and the FFB pipeline are separate programs and libraries. The FFB pipeline links no
device adapter. Dashed boxes do not exist. Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Build environment

The full CMake project supports exactly one platform: **Windows x64 with MSVC**.

| Requirement | Minimum |
|---|---|
| Visual Studio 2022 or Build Tools 2022 | MSVC x64 tools, Windows SDK, AddressSanitizer component for the `asan` preset |
| CMake | 3.25 (presets version 6) |
| Ninja | Any current release (bundled with the Visual Studio CMake component) |
| Python | 3.9 (used by integration tests) |
| PowerShell | Windows PowerShell 5.1 or PowerShell 7 for the wrapper script |

A GCC/Linux supplement compiles and runs only the offline FFB groups. It is not a supported runtime
platform. See [docs/BUILD.md](docs/BUILD.md).

## Quick start (offline)

```powershell
git clone https://github.com/LiranOG/Rage-Dynamics.git
cd Rage-Dynamics
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/public/build.ps1 -Label first -PrivateBenchJournal Off
```

The wrapper finds Visual Studio with `vswhere`, imports the x64 developer environment for that process
only, builds the `debug`, `release` and `asan` presets into fresh `out/first-*` directories and runs the
offline test suite. Expect **89 of 89** CTest groups to pass in each preset. Use a new `-Label` for every
run. Already in an x64 Developer PowerShell? Plain presets work too:

```powershell
cmake --preset release -DRD_PRIVATE_BENCH_JOURNAL=OFF
cmake --build out/release
ctest --preset release
```

## Minimal mock example

The probe has a deterministic mock mode. It touches no device.

```powershell
.\out\first-release\wheel_probe.exe --mock            # 128 synthetic frames as JSON Lines
.\out\first-release\wheel_probe.exe --mock --disconnect   # simulated read failure, exit code 3
```

Run the synthetic scenarios of the offline integration host:

```powershell
.\out\first-release\rd_int02_host.exe --scenario nominal --compute-hz 500 --steps 100
.\out\first-release\rd_int02_host.exe --json out\first-release\int02_trace.json   # all five scenarios
```

> **Warning.** This warning applies to `wheel_probe`. Modes without `--mock` touch a real controller and demand an explicit `--supervised`
> assertion. `--list` enumerates attached controllers and `--capabilities` reports one device's advertised
> layout. `--record`, `--calibrate` and `--migrate-to` acquire the device and sample it (non-exclusive,
> background, input only). These modes exist for supervised development measurements. They are not a
> supported public driving or actuation utility, and the project's automated tests never use them.

## Tests

`ctest` runs 89 registered groups per preset: contract, telemetry, timing and safety tests; mock CLI
tests; the FFB-02 solver, sweep and held-out detector sets; the FFB-03 numeric, ownership, watchdog,
pipeline and replay groups; a wait-precision check; the FFB-04 bench contract with a fake device; the INT-01A
synthetic bridge; and the INT-02 offline integration host. They are offline and hardware-free. Test results are
host measurements of mock software only. See [docs/TESTING.md](docs/TESTING.md).

## Safety and limitations

Read [docs/SAFETY.md](docs/SAFETY.md) and [docs/LIMITATIONS.md](docs/LIMITATIONS.md) before relying on any
result. Short version: fixture gains, damping, caps and timings are simulation settings, not safety
values. A stuck actuator is not contained. Host timing is not hard real time.

## Roadmap

The open part of FFB-04, milestones FFB-05 to FFB-09 and later integration are gated by evidence and separate
authorization. No dates are promised. See [ROADMAP.md](ROADMAP.md).

## Changelog

[CHANGELOG.md](CHANGELOG.md) is the project's engineering record. It has a detailed entry for every
milestone from the first discovery work (P00) to this release. Every future work package and release adds
an entry. Milestone IDs such as FFB-03 are not versions. `0.4.0-alpha` is the first public release and `0.5.0-alpha` is the second.

## Contributing, security and conduct

- [CONTRIBUTING.md](CONTRIBUTING.md): build, tests, provenance rules (no game files, no hardware access
  in automated tests, no unlicensed code).
- [SECURITY.md](SECURITY.md): private reporting of vulnerabilities and actuator or safety hazards.
- [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## License

SPDX-License-Identifier: `GPL-3.0-only`

Copyright (C) 2026 LiranOG

RAGE DYNAMICS is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, version 3 of the License.

RAGE DYNAMICS is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
for more details.

You should have received a copy of the GNU General Public License along with RAGE DYNAMICS. If not, see
<https://www.gnu.org/licenses/>.

The license is version 3 only. It does not include the "or any later version" option. The full text is in
[LICENSE](LICENSE). Provenance, third-party components and authorship notes are in
[docs/PROVENANCE.md](docs/PROVENANCE.md). The safety pages are engineering guidance. They do not add terms
to the license.

## Trademarks

All product names, trademarks and registered trademarks are property of their respective owners. Their use
here identifies compatibility targets only and does not imply endorsement. No vendor logo or branding is
used.
