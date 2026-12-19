# Known limitations and open findings

This list is part of the release. It is copied from the project's private development reports in summary
form. Numbers refer to the synthetic test sets and host runs named here; they do not generalize.

## Scope limitations

- **No physical FFB output.** Not implemented and prohibited. FFB-04 is `PARTIAL`: its offline contract exists and
  one read-only capability query passed (G04-D). The supervised device bench (G04-E) is `BLOCKED` and the first
  physical output (FFB-05) is `NO GO`. No permission for physical access exists, not even read-only.
- **The read-only query is not force evidence.** It showed identity and driver-declared capabilities of one wheel.
  Physical effect expiry, mechanical zero and actuator containment are `UNVERIFIED`.
- **Synthetic integration only.** The offline host uses synthetic input and telemetry and an in-memory sink. The
  decisions on participation (DR-02) and cleanup state words (DR-T1-04) are accepted for offline work only.
- **G01 is `PARTIAL`.** Historical supervised **input-only** results on a Thrustmaster T300 passed. They are
  not physical validation of the FFB code in this release, which never ran against hardware.
- **Calibration `INVALID`, motor polarity `UNKNOWN`.** No steering-rack or rim torque calibration in
  newton-metres exists. No native game torque is used.
- **Game integration `BLOCKED`.** No working integration with any game exists. No authorized interface is
  available.
- **Vehicle dynamics `DEFERRED`.** No physics replacement.
- **Platforms.** Only Windows x64 with MSVC is supported for the full project. GCC/Linux runs are offline
  subsets. Neither is evidence of real-time performance.

## Open findings

| ID | Area | Status | Summary |
|---|---|---|---|
| WP03-INPUT-01 | Physical input | Recovered, cause unknown | A physical initialization failure recovered after reconnect. The trigger is unknown and may recur. |
| WP03-R-CLUTCH-01 | Physical input | Open | Unexplained large raw clutch transitions to zero were recorded. |
| X-04 | Lease propagation | Isolated on the new path only | The legacy v1 bridge carries only the nominal command lifetime, not the shorter effective upstream expiry. The new offline pipeline carries the exact effective lease. The legacy path is not fixed. |
| X-05 | Reload diagnostics | Open (legacy) | A session reload clears composition but can mix diagnostic generations. |
| X-07 | Acknowledgement semantics | Open (legacy) | Legacy acknowledgement semantics are weaker than the new observed-zero rule. |
| X-10 | Time-step plausibility | Open (legacy) | General plausibility checks for time steps are incomplete. |
| A01 | Older unmatched echoes | Open (legacy) | Older echoes that do not match the current input remain a legacy limitation. |
| E-4 stuck actuator | Containment | **Uncovered** | With a stuck virtual actuator, demand stays nonzero, no zero is confirmed and re-arm is denied. Containment holds only where actuator expiry is enforceable. |
| E-5 availability | Concurrency | Open | A later 1 kHz Release stress trial closed early after 38 applications. No hard deadline or race-freedom guarantee. |
| PUB-F01 | Tooling | Open (historical tool), mitigated | The historical guard `scripts/audit.py` exits non-zero on this tree. It flags 17 lines with the identifier `start` that FFB-03's memory-only runtime introduced. The script and the core code are unchanged. `scripts/public/source_guard.py` applies the same rules with a narrow, documented exception and is the guard used by CI. |
| PUB-F04 | Host timing | Fixed (PUB-01-FIX1); confirmed on the hosted runner in run 49274512868 | On GitHub's `windows-2022` runner, ordinary sleeps last about 15.6 ms (the default OS timer tick). The mock runtime's 250 µs polling and 20–50 ms budgets then fail closed, and `ffb03_pipeline` and `ffb03_schema` failed. PUB-01-FIX1 routes the runtime's waits through a high-resolution waitable timer and adds `ffb03_waits` (#58). If that timer is unavailable, the runtime fails closed on coarse-timer hosts and `ffb03_waits` reports it. Not a real-time guarantee. |
| PUB-F05 | Host availability | Open; mitigated in CI only | Under ASan, running several live-thread tests in parallel on a small machine starves the runtime's threads, and the pipeline fails closed. On the hosted runner, one 250 Hz benchmark trial applied nothing. Locally, 4 concurrent instances on 2 cores failed 7 of 24 times; single instances passed 16 of 16. PUB-01-FIX2 runs `ffb03_threads`, `ffb03_pipeline`, `ffb03_schema` and `ffb03_waits` serially in CTest. This improves CI reliability only. It does not resolve the limitation: there is no hard deadline guarantee, and other load can still cause fail-closed refusals. A manual contention procedure is in [TESTING.md](TESTING.md). |
| PUB-F06 | Test observation | Open; mechanism identified | In a deliberately harsh emulation (the full ASan suite, `-j 4`, pinned to 2 cores), the historical input-hardening group `guided` (#20) failed in 3 of 9 runs. Its scripted calibration capture samples at 250 Hz over a 100 ms window. Under CPU starvation, 21–22 of its 25 slots were missed, and the "insufficient samples" quality gate rejected the pose (fail-closed). It has never failed on the hosted runner or in normal local runs. No change was made. |
| PUB-F02 | Test infrastructure | Open, cause unknown | During PUB-01 release verification, one MSVC ASan run of the `adapter` group stalled at process start. The group is `rd_hardening` with an injected device double, so there is no device access. At the stall there was one thread and no user-mode CPU. The run was terminated and is recorded as a failure. Over PUB-01 there was **1 stall in 99 MSVC ASan executions of `adapter`**: four full-suite ASan runs (one of them the stalled run) and 95 stress repeats (40 sequential, 40 four-way parallel, 15 CTest repeats). The other 98 passed. Debug and Release executions are not counted. A later passing run does not show that the cause is fixed. `scripts/public/build.ps1` applies a 600 s default test timeout, so a stall fails instead of waiting. See [EVIDENCE_SUMMARY.md](EVIDENCE_SUMMARY.md). |

## Open findings of the offline integration host

| ID | Area | Status | Summary |
|---|---|---|---|
| 1 kHz availability | Host timing | Open | Two measured 2,000 ms runs at 1000 Hz completed 1998 and 1999 of 2000 ticks and returned exit status 6. Runs at 250 and 500 Hz completed. These are single-host measurements. Virtual-clock runs at 1000 Hz say nothing about availability. |
| Group 89 | Test sensitivity | Open | `int02_diagnostics` includes a measured 500 Hz run of 120 ms that must complete. A heavily loaded machine can fail it. Report such a failure; do not repeat the run until it passes. |
| N1 | Telemetry backlog | Open | With more than four queued telemetry records, one step computes from an older record. The command lease stays bounded by that record's own expiry. |
| N2 | Far-future sink time | Open, fails closed | A sink service time far in the future raises the shared time floor. Every later step and grant is refused, and a new host object is required. |
| Owner thread | Concurrency | Documented contract | One thread must perform every host call. Debug builds assert this. Release builds do not enforce it. |
| G2-TRUST | Transport | Open | The test transport accepts trusted local processes. Checksums do not authenticate a peer. |
| G3-CLOCK | Time | Open | Only one prescribed logical clock is supported. No conversion from another clock exists. |
| DEF-01 | Physical input | Handled, not retested | The tested wheel reports a synthetic centred state after acquisition. The bounded warm-up was not exercised again in this release. |

The GCC ThreadSanitizer runs cover the portable tests, which are almost entirely single-threaded. The Windows test
channel and its child processes are not covered by ThreadSanitizer.

## Evidence limits by gate (FFB-03, offline)

- **E-1 low-frequency growth.** 36 of 36 held-out growing cases detected, 0 of 252 benign controls
  tripped, detection 0.738 to 2.324 s after analytic onset (median 1.382 s), all in the tested synthetic
  family. The six known K-1 low-frequency cases were inhibited by a speed guard, which is a conservative
  exclusion and not proof of causal detection. The output policy also rejects those configurations.
- **E-2 damping and eligibility.** Only 3 of 72 simulated configurations were eligible; 69 were excluded,
  including three unstable ones. Do not use fixture gains, damping, caps or timings as physical values.
- **E-3 lease.** Exact upstream expiry end to end on the new path, checked by oracles. Mock only.
- **E-4 dead sink.** Conditional on enforceable actuator expiry (see stuck actuator above). Requested zero,
  observed mock zero and physical motion are different things.
- **E-5 ownership and watchdog.** In the final FFB-03 verification run (Release), 593 of 600 accepted
  commands were applied before closure; the 7 pending ones were discarded at shutdown and not applied
  afterwards. 69 producer wake-ups were at least one period late. Debug and ASan runs showed 594/600 with
  68 and 64 late wake-ups. These are host timings only.
- **Regression.** 57 of 57 CTest groups passed in MSVC Debug, Release and ASan in FFB-03 and again in PUB-01.
  PUB-01-FIX1 appended an eighth FFB-03 group, `ffb03_waits`, so a full run registered 58 in 0.4.0-alpha. This release registers 89.
  GCC portable and TSan runs are supplements, not full platform support.

## Things that were never tested

Real device effect duration and stop/release behaviour, hang, crash and power-loss containment, stuck
output observability on hardware, independently validated zero, watchdog scheduling under real load,
human perception, arbitrary motion outside the registered synthetic family, and any game.
