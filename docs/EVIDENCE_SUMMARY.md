# Evidence summary

Curated statistics from the project's development records. The underlying reports, raw logs, captures and
patches are private and are **not** published in this repository. This summary is not a substitute for
them, and it does not represent the complete development history. Every figure is offline, synthetic or
mock unless it says "physical input" or "physical read-only query".

## Evidence behind 0.5.0-alpha

Results recorded before this tree was frozen. The qualification of the exact release tree, and any hosted CI
result, are in the release notes, because a file cannot contain the results of testing itself.

| Package | Result | Limits |
|---|---|---|
| FFB-04 Stage A | 62/62 groups in Debug, Release and ASan, repeated by an independent review | Fake device only |
| FFB-04-T0, physical read-only query | Sessions 1 and 2 ended with exit status 3. After a rule correction, session 3 passed: 30 recorded calls, none failed | Identity and driver declarations only. No acquisition, force, calibration or polarity. Permission for physical access was then withdrawn |
| INT-01A and INT-01A-R1 | 73/73, then 79/79 groups in all three configurations; 23/23 compiled mutants detected | Trusted local test processes |
| UQ-01 | Private and public trees 82/82 in all three configurations; GCC 21/21 and 33/33 runs | The first two public runs passed 81/82 because of a test copy defect, fixed before the final run |
| INT-02 | 89/89 groups in all three configurations | The suite did not reveal two blocking defects, found by the independent review |
| INT-02-R1 | Eight affected groups in all three configurations; GCC 15.2 O2, ASan+UBSan and TSan 18/18 runs; 73 added edge checks | Other groups inherited from unchanged sources. The portable tests are almost entirely single-threaded |

Host measurements of INT-02-R1 (Release, two 2,000 ms runs per rate): 250 Hz completed 500/500 twice and 500 Hz
completed 1000/1000 twice. 1000 Hz completed 1998/2000 and 1999/2000 and returned exit status 6 both times, so
stable measured operation at 1000 Hz is not established.

**Corrected evidence.** Before PUB-02, the selftest of a private isolation guard reported detections that were
caused by an incomplete test copy. Those selftest results are not evidence. The guard itself was checked
separately on complete copies (11/11). The public groups do not depend on that selftest.

Recorded after publication: run 50428203520 on the tagged commit `8287c2c` succeeded on its first attempt.

- Windows Debug, Release and ASan: 89/89 each; image audit: PASS.
- Run: https://github.com/LiranOG/Rage-Dynamics/actions/runs/50428203520
- Local qualification of the same tree: 89/89 groups in each MSVC configuration, and 152 of 152 runs of the published
  GCC 15.2 scripts.
- The GitHub source archives held exactly the 157 files of the tagged commit.

## Release verification for 0.4.0-alpha (PUB-01, 2026-12-14)

| Check | Result |
|---|---|
| Baseline integrity | FFB-03 source archive digest, CRC, 308 of 308 recorded member hashes and 114 of 114 source-manifest entries verified before the public tree was derived from it. |
| Clean builds of the public tree (staging) | `debug`, `release`, `asan`: **57/57** CTest groups each, test names and order identical to the FFB-03 verification run, no compiler or linker warnings under `/W4 /WX`. |
| Fresh extraction of the first candidate package, run 1 | `debug` 57/57, `release` 57/57. `asan`: 56 groups passed; the `adapter` group stalled at process start (one thread, no user-mode CPU) and was terminated after about five minutes, so this run is recorded as a **failure** (PUB-F02 in [LIMITATIONS.md](LIMITATIONS.md)). |
| Same extraction, run 2 | `debug`, `release`, `asan` 57/57 each; binary import and symbol audit PASS. |
| Historical check counts | All 43 per-group check counts recorded in FFB-03 matched exactly in every completed run. |
| PUB-F02 follow-up | 95 stress repeats of `adapter` under ASan: 40 sequential, 40 four-way parallel and 15 CTest repeats, the CTest repeats running all 16 input and safety groups. No stall and no failure. Together with the four full-suite ASan runs, `adapter` ran 99 times under MSVC ASan during PUB-01, with 1 stall. Cause unknown. |
| Toolchain | MSVC 14.44.35207, Windows SDK 10.0.26100.0, CMake 3.31.6 (Visual Studio bundled), Ninja 1.12.1, Python 3.11, Windows PowerShell 5.1. |
| Source guard | `scripts/public/source_guard.py` PASS; read-only DirectInput call set unchanged. |
| Hardware and game access during verification | None. |

Remote CI results do not exist until the repository is published and a workflow has actually run.

## First hosted CI run and PUB-01-FIX1

Run 49268019342, on the first public commit `4482fb8`:

- **Repository checks.** PASS.
- **Windows MSVC.** Debug, Release and ASan each passed 55 of 57 groups. `ffb03_pipeline` and
  `ffb03_schema` failed because the runner's ordinary sleeps last about 15.6 ms (PUB-F04).
- **Reproduction.** On the maintainer host, rounding sleeps up to 15.625 ms reproduced the failure (3/3).
  A 1 µs tick passed (3/3).
- **Fix.** PUB-01-FIX1 moved the runtime's waits to a high-resolution timer and added `ffb03_waits`.
- **Fix under the same emulation.** The pipeline passed 3/3. With the precise path disabled, both the
  pipeline and `ffb03_waits` failed, so the check works.

Run 49274512868, on `d7a2114` (PUB-01-FIX1):

- **Repository checks.** PASS.
- **Debug and Release.** 58/58.
- **`ffb03_waits`.** Passed in all presets on the runner, with a median lateness of about 0.32 ms.
- **ASan.** 57/58. `ffb03_pipeline` failed once because of CPU starvation under parallel tests (PUB-F05).
  In the same run, `ffb03_schema` executes the same scenario, and it passed.
- **Local reproduction on 2 cores.** 4 concurrent instances failed 7 of 24 times. Single instances passed
  16 of 16.
- **PUB-01-FIX2.** It runs the four live-thread timing groups serially. In a 2-core emulation of the full
  ASan suite, the timing groups failed in 2 of 3 runs before the change and in 0 of 3 after it.
- **PUB-F06.** `guided` failed in 3 of 9 runs of the 2-core emulation. Its 250 Hz calibration capture
  missed 21–22 of 25 slots, and the quality gate rejected the pose (fail-closed). It has never failed on
  the runner.

The hosted result of the commit that contains PUB-01-FIX2 is published in the release notes, not in this
file.

Recorded after publication: run 49281812352 on the tagged commit `39d6018` succeeded.

- Windows Debug, Release and ASan: 58/58 each; image audit: PASS.
- The 43 historical check counts are unchanged.
- Run: https://github.com/LiranOG/Rage-Dynamics/actions/runs/49281812352

## Final candidate (PUB-01-PUBLISH)

The final candidate adds the GPL-3.0-only license, the engineering changelog, the changelog check and
documentation corrections. Code, tests, fixtures and test registration are byte-identical to the candidate
above. It was rebuilt and retested from a fresh extraction before publication. A file cannot contain the
results of testing itself, so those results, and any hosted CI results, are published in the release
notes and recorded in later changelog entries.

## FFB-03 (offline mock output pipeline)

| Gate | Verdict (restricted) | Evidence and limits |
|---|---|---|
| Baseline | PASS | 49/49 historical groups in Debug, Release and ASan before changes; probe violations 0. |
| E-1 low-frequency growth | PASS, restricted | Held-out 36/36 growing cases detected, 0/252 benign false alarms; detection 0.738–2.324 s after analytic onset (median 1.382 s). Six K-1 cases inhibited by the speed guard, not causally detected. |
| E-2 damping and eligibility | PASS, restricted | 3 of 72 simulated configurations eligible, 69 excluded including three unstable. |
| E-3 effective lease | PASS, mock | Exact upstream expiry carried end to end on the new path; two 10,000-case oracles. |
| E-4 dead sink | PASS under enforceable expiry | Stale acknowledgements rejected. Stuck actuator explicitly outside the guarantee. |
| E-5 ownership and watchdog | PASS against registered criteria after a correction | The first 1 kHz design failed (zero applications) and was replaced. A later 1 kHz Release stress trial closed early after 38 applications. |
| Integrated mock pipeline | PASS, mock | Final verification: accepted 600 per variant; applied 594 (Debug), 593 (Release), 594 (ASan); late wake-ups 68, 69, 64. Pending commands at shutdown were discarded, never applied later. |
| Regression | PASS | 57/57 groups in Debug, Release and ASan; 43 historical check counts matched; GCC 15.2 O2 and ASan+UBSan supplements; GCC TSan on concurrent paths with no report. |

## FFB-02 (Tier A synthetic solver)

Tier A solver with centring, damping, friction and soft lock under per-component budgets; mock oscillation
detector; deterministic virtual plant on a virtual clock; pre-registered verification. 49 CTest groups.
192-case stability sweep; 144 stable, 5 unstable, 43 inconclusive. Found **K-1**: at zero damping the
virtual plant can grow at about 1–1.5 Hz without tripping the original detector. FFB-03 added a separate
growth monitor and excludes zero damping from output eligibility.

## FFB-01 and FFB-01-AUDIT (contracts)

Offline contracts for coordinates, torque domains, telemetry validation, configuration and a serviced
mock session (28 groups). An independent audit closed contract findings with a single rim-angle authority,
per-lane chronology, explicit held-source semantics and an exact effective lease (36 groups).

## P01 (input)

- **Physical input, historical.** Owner-supervised, input-only runs on a Thrustmaster T300 passed in
  P01-WP02 and were re-verified in P01-WP03-R. No output was ever sent. These results predate the FFB code
  and do not validate it.
- **DEF-01.** After each acquire, the device briefly reported a synthetic centred state; handled as pending
  with a bounded warm-up.
- **Open.** WP03-INPUT-01 (recovered, cause unknown) and WP03-R-CLUTCH-01 (unexplained clutch
  discontinuities).

## What no evidence here shows

Physical safety, actuator containment, real-time behaviour, device latency, torque calibration, polarity,
or game compatibility. See [LIMITATIONS.md](LIMITATIONS.md).
