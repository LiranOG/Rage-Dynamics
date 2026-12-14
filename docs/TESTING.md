# Testing

All registered tests are **offline**. They use the mock backend, injected device doubles, synthetic
fixtures, a deterministic virtual plant and memory-only transports. No test enumerates or opens a
controller, writes device output, changes drivers or settings, or accesses a game.

## Running

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/public/build.ps1 -Label t1
```

or, in an x64 developer shell, `ctest --preset debug` (and `release`, `asan`) after building. A complete run
registers **58** CTest groups per preset: the 57 historical groups and `ffb03_waits`. Registration order is historical and must be preserved: new groups
go at the end.

## Groups

| # | Groups | Executable | What they cover |
|---|---|---|---|
| 1–10 | `ffb_contracts`, `ffb_telemetry`, `ffb_dependencies`, `ffb_composition`, `ffb_config`, `ffb_timing`, `ffb_safety`, `ffb_mutations`, `ffb_property`, `ffb_replay` | `rd_ffb_tests` | FFB-01 contracts, telemetry registry, tier dependencies, composition, configuration, timing, mock safety, mutation and property tests, golden replay |
| 11–17 | `calibration`, `contracts`, `mock`, `lifecycle`, `timing`, `persistence`, `directinput` | `rd_tests` | Input core, profiles, mock lifecycle, DirectInput *decoding* (no device) |
| 18–22 | `adapter`, `poses`, `guided`, `events`, `scheduler` | `rd_hardening` | Input hardening with an injected device double |
| 23–26 | `safety_limits`, `safety_faults`, `safety_lifetime`, `safety_stress` | `rd_mock_safety` | v1 mock supervisor |
| 27–28 | `cli`, `wp03_cli` | `wheel_probe` via Python | Black-box CLI tests. Every successful run uses `--mock`. Non-mock invocations are rejected during option validation, before a backend exists. |
| 29–34 | `ffb_authority`, `ffb_chronology`, `ffb_multirate`, `ffb_portability`, `ffb_closure`, `ffb_records` | `rd_ffb_tests` | FFB-01-AUDIT closures |
| 35–36 | `ffb_schema`, `ffb_probes` | Python, `rd_ffb_probes` | Frame schema validation, audit probes (exit code counts violations) |
| 37–49 | `ffb02_config` … `ffb02_faults`, `ffb02_schema`, `ffb02_performance` | `rd_ffb_solver_tests`, `rd_ffb_bench` | Tier A solver terms and budgets, session integration, multirate replay, convergence, 192-case sweep, registered definition and held-out detector sets, fault injection, solver schema, allocation-free benchmark |
| 50–52 | `ffb03_development`, `ffb03_held`, `ffb03_matrix` | `rd_numeric` | Growth monitor development and held-out sets, damping eligibility matrix |
| 53–54 | `ffb03_oracle`, `ffb03_threads` | `rd_owner` | Lease and owner oracle, thread ownership and watchdog |
| 55–57 | `ffb03_replay03`, `ffb03_pipeline`, `ffb03_schema` | `rd_pipeline`, Python | Integrated mock pipeline, replay rejections, output record schema |
| 58 | `ffb03_waits` | `rd_pipeline` | PUB-01-FIX1 regression check: the median lateness of 250 µs and 1 ms waits must stay below 2 ms, far below a 15.625 ms OS timer tick |

### Scheduling and stress coverage

`ffb03_threads`, `ffb03_pipeline`, `ffb03_schema` and `ffb03_waits` are registered with `RUN_SERIAL`. CTest runs
each of them while no other test runs (PUB-01-FIX2, PUB-F05). This isolates CI from self-inflicted CPU
contention. It does not change any assertion or threshold, and it does not resolve the availability
limitation.

The in-test stress is unchanged: `safety_stress`, the 1,000 Hz trials of `ffb03_threads`, and the multi-rate
and held-out sets.

Cross-test contention is covered by a separate manual procedure. From an x64 developer shell, start four
concurrent `out/<label>-asan/rd_pipeline.exe pipeline` processes, optionally pinned to two cores. The
expected outcome is that some runs fail closed (`line 122` or `line 191`). A failure there is the documented
limitation, not a regression. A run that ever reports an applied command outside its lease would be a
defect.

## Additional offline checks

| Command | Purpose |
|---|---|
| `python scripts/public/source_guard.py` | Source guard: fails if device output, effect, escape, HID output, priority or timer-resolution calls appear in the sources, if DirectInput is referenced outside its adapter, or if the read-only DirectInput call set or cooperative level changes. |
| `scripts/public/build.ps1 ... -ImageAudit` or `python scripts/ffb03_images.py out/<label>-debug out/<label>-release out/<label>-asan` | Import and symbol audit of seven FFB executables and the FFB library (needs `dumpbin` from an x64 developer environment and an ASan-capable toolset). |
| `python scripts/audit.py` | Historical input-era guard, kept unchanged. It reports 17 lines with the identifier `start` that FFB-03's memory-only runtime introduced (`Runtime::start` and local timestamps), so it exits non-zero on this tree. `source_guard.py` applies the same rules with a narrow, documented exception for that identifier. |
| `python scripts/public/check_version.py` | Version consistency across `VERSION`, CMake, README, changelog and status file. License consistency: `LICENSE` must be the exact GPL version 3 text, and the status file and README must state `GPL-3.0-only`. |
| `python scripts/public/check_changelog.py` | Changelog structure: one Unreleased section, an entry for `VERSION`, mandatory engineering sections, every pre-public milestone with its nine record sections, and no fabricated pre-public release. Structure only, not factual accuracy. |
| `python scripts/public/test_check_changelog.py` | 33 positive and negative tests of the changelog check. The mutation tests run on a pre-publication baseline derived from the current file. |
| `python scripts/public/check_public_tree.py` | Public-tree hygiene: forbidden file types, private paths, unexpected GUIDs, sizes, case collisions, links and unresolved placeholders. |
| `bash scripts/ffb02_portable.sh LABEL .`, `bash tests/ffb03/portable.sh LABEL full` | Supplementary GCC builds of offline groups (see [BUILD.md](BUILD.md)). |

## Interpreting results

- Timing figures in test output are host measurements of mock software on a general-purpose OS. They are
  not hard real-time evidence and say nothing about device latency.
- The `ffb03_threads` and pipeline groups exercise concurrency under bounded schedules. Passing runs show
  that the tested interleavings behaved, not that races are impossible.
- A test that passes on mocks does not validate behaviour on hardware.

## Rules for test changes

- Do not weaken assertions, add retries or skip flaky tests to get green. Investigate and report.
- Do not edit historical fixtures or golden files to fit new behaviour without a separate, reviewed reason.
- Tests must never require hardware, private captures, local state files or network access.
