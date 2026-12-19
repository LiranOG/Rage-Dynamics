# INT-02 standalone offline integration host

Part of `0.5.0-alpha`, GPL-3.0-only. Synthetic normalized input (`RDB1` kind 1), synthetic telemetry (`RDB1` kind 2), deterministic multi-rate scheduling, `TierASolver` + `MockSession` composition, and an inert record-only command sink. Uncalibrated. No physical device access, motor output, process discovery, or target game integration.

## Build and pre-execution audit order

From the repository root in an x64 Visual Studio 2022 developer environment with CMake, Ninja, and Python 3.11:

    python -I -B scripts/public/source_guard.py
    cmake --preset release -B out/int02-release
    cmake --build out/int02-release -j 8
    python scripts/ffb03_images.py out/int02-release
    python -I -B tests/int01/isolation.py out/int02-release
    ctest --test-dir out/int02-release -j 1 --no-tests=error --output-on-failure

In the public projection use the source guard with --projection public and configure
with -DRD_PRIVATE_BENCH_JOURNAL=OFF. Create the out directory before the image audit
when the build directory is external to the source tree.

All static source, graph, symbol, and DLL import audits run before any executable target or test is invoked.

## Reproducible offline demo and diagnostics

Run all five contract-derived deterministic scenarios with machine-readable JSON trace output:

    out\int02-release\rd_int02_host.exe --json out\int02-release\int02_trace.json

Select an individual scenario or qualified `ModelV1` compute rate (`250`, `500`, or `1000` Hz against `500` Hz synthetic input and `120` Hz synthetic telemetry):

    out\int02-release\rd_int02_host.exe --scenario nominal --compute-hz 500 --steps 100
    out\int02-release\rd_int02_host.exe --dry-run --compute-hz 250

Run host-only measured scheduling diagnostics (stochastic desktop host availability only; no hard-real-time or physical force claim):

    out\int02-release\rd_int02_host.exe --measured --compute-hz 500 --duration-ms 200

A complete result requires a full requested window and one successfully applied
inert command for each nominal slot. The baseline is outside the tick count.
Attempted ticks, successful ticks, skipped slots, unobserved slots and deadline
misses are counted separately. A deadline miss by itself is an availability
metric when every tick completed. An aborted run returns exit 6 and preserves
the first failure and the shutdown result.

    out\int02-release\rd_int02_host.exe --diagnostics-replay jitter --compute-hz 1000 --duration-ms 120

The uniform and jitter replays use the smooth synthetic trajectory. The legacy-jitter
replay retains the old discontinuous velocity stimulus and rejects at tick 3.
The overrun replay exceeds the host lease. Replays drive the same offline loop with
a virtual clock. Measured desktop timings describe host availability.

## Host contracts

One owner thread performs all Host operations from construction through destruction,
including enqueues and reads. Debug builds assert this precondition. IPC workers
interact with the transport. The parent thread owns the Host.

Host clock domain is 1. Offline ModelV1 has identifier 33. Successive step times
strictly increase. Sink service and a step may share a timestamp if it advances
the step clock. Timed mutations share a monotonic floor. Mock observation is zero
before the floor, after invalidation or shutdown, and at either lease expiry.
Observation does not advance the clock.

Input, telemetry and sink capacities are 32, 16 and 8. The step decodes at most 8
input and 4 telemetry records. If input remains after the bounded input drain, it
withholds output and rejects previously queued output. Valid actions are processed
in sequence on subsequent steps subject to the existing watchdog and lease. The
sink processes at most 8 records per call and logs each queued overflow rejection,
even if drained after shutdown. The overflow refusal is counted separately. A fresh
grant may be accepted after the queue is drained. Shutdown is terminal.

## Additive CTest groups (83–89)

| Group | Target | Scope |
|---|---|---|
| 83 `int02_lifecycle` | `rd_int02_tests` | Explicit single-use `SessionGrant`, wire/NaN/schema denials, lifecycle denials (`focus`, `pause`, `ownership`, `layout`), no implicit re-arm, fresh-epoch recovery |
| 84 `int02_leases` | `rd_int02_tests` | Queued-command rejection on exact lease expiry and mid-flight invalidation, cross-call clock ordering, observation expiry, near-`UINT64_MAX` overflow, post-stop rejection |
| 85 `int02_multirate` | `rd_int02_tests` | `500/120/{250,500,1000}` Hz deterministic virtual-clock scheduling, `Actions` edge preservation across downsampling and backlog deferral, two distinct `TierASolver` trajectories |
| 86 `int02_storage` | `rd_int02_tests` | Off-stack single preallocation, `Admit` failure injection, zero steady-state heap allocations, default thread stack safety, full queue boundaries, first fault and recovery |
| 87 `int02_ipc` | `rd_int02_ipc` | Out-of-process `RDB1` child producer via `adapters/transport/section.hpp`: 12+12 nominal frames through Host, 13 transport fault cases, transport cancellation, ordered Host shutdown and JobObject cleanup |
| 88 `int02_cli` | Python, `rd_int02_host` | CLI negative flag rejection, dry-run eligibility, and JSON trace verification for all five minimum acceptance scenarios |
| 89 `int02_diagnostics` | `rd_int02_host` | JSON, exit, timing and tick/window assertions for virtual controls and a finite measured run |

Physical gates remain unchanged (`G04-D` read-only PASS, `G04-E` BLOCKED, `FFB-04` and `G01` PARTIAL, `FFB-05` NO GO, calibration INVALID, polarity UNKNOWN, physical torque/expiry/zero UNVERIFIED).
