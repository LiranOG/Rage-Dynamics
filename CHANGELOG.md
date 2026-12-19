# Changelog

All notable changes to RAGE DYNAMICS are recorded in this file. It is also the project's engineering record:
every work package and every release adds a detailed entry, and earlier entries are never removed.

The format follows [Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/), extended with mandatory
engineering sections. Versions follow [Semantic Versioning 2.0.0](https://semver.org/spec/v2.0.0.html). While
the major version is 0, any release may change interfaces, formats and behaviour.

## How to read this file

- **Releases.** A `## [x.y.z]` heading is a public release. `0.4.0-alpha` is the first one. No public
  release, tag or commit existed before it.
- **Pre-public history.** Work done before the first release is recorded under
  *Pre-public development history* by internal milestone ID, for example `P01-WP02` or `FFB-03`. Milestone
  IDs are not version numbers. They were never tagged or released, and no Git history was reconstructed for
  them.
- **Evidence references.** A reference such as `FFB-02/16` names report 16 of the private development
  record of that milestone. These references give traceability. The private record is not published. Paths
  such as `core/ffb/solver.cpp` refer to files in this repository.
- **Evidence classes.** Each result says what it ran against:
  - *software*: unit or integration tests on synthetic data;
  - *mock*: the deterministic mock backend, mock session or virtual actuator;
  - *simulation*: the virtual steering plant;
  - *physical input*: historical, owner-supervised, input-only sessions on one Thrustmaster T300 RS GT;
  - *research or design*: documents, not code.

  No entry describes physical force-feedback output, because none has ever been sent.
- **Unknown values.** Where the record does not support a value, the entry says *Not recorded* or
  *Unknown* instead of estimating one.
- **Dates.** Milestone dates are local completion dates (UTC+02:00) taken from the development record.

The rules for keeping this file are in [docs/RELEASE_PROCESS.md](docs/RELEASE_PROCESS.md#changelog-policy).
The reusable entry template is [docs/CHANGELOG_ENTRY_TEMPLATE.md](docs/CHANGELOG_ENTRY_TEMPLATE.md).
`scripts/public/check_changelog.py` checks the structure of this file. A structural check cannot show that
an entry is true. Every entry needs evidence-backed review.

## Index

Releases, newest first:

| Entry | Kind | Date | Registered CTest groups | Gate |
|---|---|---|---:|---|
| Unreleased | Changes after the 0.5.0-alpha release | — | — | — |
| 0.5.0-alpha | Unified Offline Integration Engine (source only) | 2026-12-19 | 89 | Hosted CI PASS; tag and pre-release published |
| 0.4.0-alpha | First public release (source only) | 2026-12-14 | 58 | Hosted CI PASS; tag and pre-release published |

Pre-public milestones, in the order the work was done:

| Milestone | Kind | Date | Registered CTest groups at close | Gate at close |
|---|---|---|---:|---|
| P00 | Technical discovery and feasibility | 2026-12-12 | — | G00 PARTIAL |
| P01-WP01 | C++20 foundation and read-only input probe | 2026-12-12 | 8 | G01-A, G01-B PASS; G01 PARTIAL |
| P01-WP02 | Supervised physical input verification | 2026-12-12 | 8 | G01-C PASS (input only); G01 PARTIAL |
| P01-WP03 | Input hardening and mock torque supervisor | 2026-12-12 | 18 | PARTIAL |
| REF-01 | Reference research and FFB solver design | 2026-12-12 | 18 | Research complete; no gate change |
| P01-WP03-R | Input recovery and physical revalidation | 2026-12-13 | 18 | PARTIAL |
| FFB-01 | Versioned offline FFB contracts | 2026-12-13 | 28 | PASS, offline contracts |
| FFB-01-AUDIT | Independent contract audit and remediation | 2026-12-13 | 36 | PASS, offline contracts |
| FFB-02 | Tier A synthetic solver, virtual plant, detector | 2026-12-13 | 49 | PASS, registered criteria; detector coverage PARTIAL |
| FFB-03 | Mock output pipeline, lease, eligibility, watchdog | 2026-12-14 | 57 | PASS, restricted offline mock scope |
| PUB-01 | Release engineering: local preparation | 2026-12-14 | 57 | Ready for owner review; not published |
| PUB-01-PUBLISH | Release engineering: license, changelog, publication | Started 2026-12-14 | 57 | In progress when this file was written |

## [Unreleased]

Changes made after the 0.5.0-alpha release are listed here until the next release.

- **Documentation only.** This forward change records the actual publication of `0.5.0-alpha`:
  - the release date;
  - the tag, pre-release and compare links;
  - the hosted CI result of the tagged commit.

  The project status file and the evidence summary are updated to match. No tag is moved. No product code, test, CI
  or license change.

## [0.5.0-alpha] - 2026-12-19

**Unified Offline Integration Engine.** Published on 2026-12-19 as a source-only GitHub pre-release. In the tagged
tree, the heading of this entry reads `Pending`. The date and the publication receipts below were added afterwards in a
normal forward change, as the changelog policy requires. Statements in this entry that no tag, release or hosted CI
result exists describe the state before publication. The tag was not moved.

### Release identity

| Field | Value |
|---|---|
| Version | `0.5.0-alpha`. The CMake numeric project version is `0.5.0`. |
| Date | 2026-12-19 (tag `v0.5.0-alpha`, pre-release published 02:16 UTC) |
| Previous version | `0.4.0-alpha` |
| Compare link | https://github.com/LiranOG/Rage-Dynamics/compare/v0.4.0-alpha...v0.5.0-alpha |
| Status | Alpha. Source-only offline research preview. |
| Work packages | FFB-04 Stage A, INT-00, INT-01A, INT-01A-R1, FFB-04-T0, FFB-04-T0-R1, INT-01A-R2, FFB-04-T1-OFFLINE, UQ-01, ADOPT-01, INT-02, INT-02-R1, ADOPT-02, PUB-02. Independent reviews are recorded inside the package they reviewed. |
| License | `GPL-3.0-only` ([LICENSE](LICENSE), [docs/PROVENANCE.md](docs/PROVENANCE.md)) |

### Executive summary and scope

This release connects the existing offline parts into one standalone program. Synthetic wheel input and
synthetic telemetry pass through versioned wire records, a bounded scheduler, the Tier A solver and the mock
safety session. The result is a normalized command in an in-memory sink that only records or rejects it.

The release adds to `0.4.0-alpha`:

- the RDB1 wire format for synthetic input and telemetry, with a memory-only transport used by the tests;
- the INT-02 offline integration host and its command-line demo, `rd_int02_host`;
- a portable contract for a future non-actuating device bench, tested with a fake device;
- 31 offline CTest groups. The total is 89: the 58 of `0.4.0-alpha`, 7 for FFB-04, 17 for INT-01A and 7 for
  INT-02.

The release does not contain:

- physical force-feedback output, or any code that could command a motor;
- torque calibration or a known motor polarity;
- a game adapter, game telemetry or a usable GTA VI modification;
- a hard real-time guarantee;
- binaries, installers or drivers.

One supervised, read-only capability query of a real wheel passed on 2026-12-17 with a private diagnostic that
is not published here. It read identity and driver-declared capabilities. It sent no force and proves nothing
about force. See FFB-04-T0.

Earlier documents reserved `0.5.0-alpha` for a physical milestone. The project owner assigned it to this
offline release instead. Any physical milestone needs a later version and its own authorization.

### Added

- **RDB1 wire records.** `core/bridge/wire.*`, `deadline.hpp` and `replay.hpp`, with the specification in
  [schemas/RDB1.md](schemas/RDB1.md) and two golden vectors.
- **Test transport.** `adapters/transport/section.hpp`, a memory-only Windows channel between trusted local
  test processes.
- **Offline integration host.** `core/bridge/host.*` and the `rd_int02_host` program
  (`apps/offline/int02_host.cpp`), described in [docs/INT_02.md](docs/INT_02.md).
- **Synthetic bridge host.** `rd_bridge_host` (`apps/offline/main.cpp`, `synthetic.hpp`), inert by default.
- **Device bench contract.** `core/hardware/bench.*` and the pure routing predicate `apps/ffb_bench/route.hpp`.
  No platform implementation is included.
- **Tests.** `tests/ffb04`, `tests/int01` and `tests/int02`: CTest groups 59–89 and three GCC scripts.
- **Checks.** A public projection mode in `scripts/public/source_guard.py`, with a pinned list of every public
  file (`scripts/public/projection_public.txt`).
- **Build options.** `RD_PRIVATE_BENCH_JOURNAL` in CMake and `-PrivateBenchJournal` in the wrapper. This tree
  needs `OFF`, because the private journal header is not published. `ON` stops at configure.

### Changed

- `core/ffb/telemetry.*` separates wire validity (`structure()`) from eligibility (`inspect()`). The result of
  `inspect()` is unchanged.
- The wrapper and the CI workflow expect 89 groups. The order of groups 1–58 is unchanged.
- `scripts/ffb03_images.py` also audits the FFB-04 targets.
- Changes made on `main` after the `0.4.0-alpha` tag are part of this release: the recorded release date and
  links of `0.4.0-alpha`, and the state-independent changelog self-test.
- The changelog self-test now also covers a pending release that follows a published one. Its 33 existing
  tests keep their mutations and expected failures. Two tests were added.
- The README and the documentation describe the current state, limitations and gates.

### Fixed

- **INT-01A audit findings AUD-01 to AUD-06**, before the first adoption. See INT-01A-R1.
- **AUD-INH-01.** The FFB-04 test no longer links file and device I/O entry points through `std::filesystem`.
  See INT-01A-R2.
- **Q-F01.** A full sink queue latched the host, and its queued commands were never recorded as rejected. See
  INT-02-R1.
- **Q-F02.** A failed measured diagnostics run returned exit status 0. It now returns 6 with the first failure.
- **Q-F03 to Q-F10.** Input backlog, observation at lease end, clock ordering, first-fault retention, a GCC
  ThreadSanitizer build failure, coverage wording and the thread contract.
- **PUB02-F1.** `tests/ffb04/portable.sh` could not run from a public tree. It had Windows line endings, and it
  always selected the private journal header. It now has LF line endings and selects the public variant when that
  header is absent.
- **PUB02-F2.** `scripts/ffb02_portable.sh` skipped the last group of each group list (`ffb_replay`, `ffb_records` and
  `ffb02_faults`) and failed, because `CMakeLists.txt` now has Windows line endings. The script ignores them.

### Removed

Not applicable. No test, assertion, threshold or public file was removed.

### Deprecated

- None.

### Security

- The source guard rejects device, HID and COM-creation references in the bridge, transport, offline host and
  their tests. It also rejects any file that is missing from, or not listed in, the pinned public file list.
- Test child processes run inside a private kill-on-close job. Teardown can stop only that child.
- RDB1 checksums detect damage. They do not authenticate a peer. The test transport accepts trusted local
  peers only (G2-TRUST is open).
- No new dependency, privilege or CI permission.

### Architecture, mathematics and algorithms

- **Data path.** Synthetic input at 500 Hz and synthetic telemetry at 120 Hz enter bounded queues as RDB1
  records. The host decodes them, drains ordered actions and monitor history, runs `TierASolver` and
  `MockSession` at 250, 500 or 1000 Hz, and queues one normalized command for the inert sink.
- **Authority.** A single-use grant opens one epoch. An expired lease, a lost source, an overflow or a shutdown
  ends it. Nothing re-arms implicitly, and a fresh grant is required.
- **Application-time check.** The sink checks epoch, lease and time again when it applies a command. Expiry at
  exact equality is a rejection. A rejected command is recorded with its reason and never applied later.
- **Bounds.** Queues hold 32 input, 16 telemetry and 8 sink records. One step decodes at most 8 input and 4
  telemetry records. Storage is allocated once at construction.
- **Clocks.** The host uses logical clock domain 1. The offline model has identifier 33. Timed operations share
  one monotonic floor.
- **No change** to solver equations, damping, budgets, the oscillation detector or the FFB-03 runtime.

### Interfaces and compatibility

- Additive C++ interfaces: `rd::bridge`, `rd::bridge::int02`, the bench contract and `ffb::structure()`.
- New programs: `rd_bridge_host` and `rd_int02_host`. Both use synthetic data only.
- `rd_int02_host` exit status 6 means that a diagnostics run did not complete.
- **Build change.** A direct CMake configure of this tree needs `-DRD_PRIVATE_BENCH_JOURNAL=OFF`.
- Schemas and golden files of `0.4.0-alpha` are unchanged. The only supported full platform is still Windows
  x64 with MSVC.
- In `0.x`, any of these interfaces may change.

### Verification and evidence

All results here are software, mock or simulation results, except the read-only query in FFB-04-T0.

- **Development history, private tree.** The full suite passed in MSVC Debug, Release and ASan at 62, 65, 73,
  79, 82 and 89 registered groups as the work packages were added.
- **INT-02-R1, private tree.** After the remediation, the eight affected groups passed in Release, Debug and
  ASan. The other groups were inherited from unchanged sources and were not repeated.
- **GCC 15.2.** The unmodified INT-02 script passed 18 of 18 runs across O2, ASan+UBSan and TSan. These tests
  are almost entirely single-threaded, so the TSan result is not a proof of thread safety.
- **Failures kept on record.** Two supervised capability sessions ended with exit status 3. The first public
  projection passed 81 of 82 groups. The first INT-02 host had two blocking defects. Both 1000 Hz measured runs
  of INT-02-R1 were incomplete.
- **Corrected claim.** Selftest results of a private isolation guard recorded before PUB-02 were not valid
  mutation evidence. See PUB-02. No result of the 89 public groups depends on that selftest.
- **This release.** A file cannot contain the results of testing itself. The qualification of this exact tree,
  and any hosted CI result, are published in the release notes.
- **Hosted CI on the tagged commit** (recorded after publication). Run 50428203520 on commit `8287c2c` succeeded on
  its first attempt: https://github.com/LiranOG/Rage-Dynamics/actions/runs/50428203520
  - repository checks: PASS;
  - Windows Debug, Release and ASan: 89/89 each;
  - image audit: PASS.

### Performance and resource use

Host measurements of mock software on one desktop computer (INT-02-R1, Release, two 2,000 ms runs per rate):

| Compute rate | Completed ticks | Skipped slots | Exit status |
|---:|---|---|---|
| 250 Hz | 500 of 500, twice | 0, 0 | 0, 0 |
| 500 Hz | 1000 of 1000, twice | 0, 0 | 0, 0 |
| 1000 Hz | 1998 and 1999 of 2000 | 2, 1 | 6, 6 |

Stable measured operation at 1000 Hz is **not** established. Complete virtual-clock runs at 1000 Hz show
logical behaviour only. No device latency, torque or hard real-time bound was measured. The steady state of the
host makes no heap allocation in the tested configurations.

### Safety, security and limitations

The full list is in [docs/LIMITATIONS.md](docs/LIMITATIONS.md). Gate states:

| Item | State |
|---|---|
| G04-D, read-only capability query | PASS, read only |
| G04-E, supervised device bench | BLOCKED |
| FFB-04 and G01 | PARTIAL |
| FFB-05, first physical output | NO GO |
| Calibration | INVALID |
| Motor polarity | UNKNOWN |
| Physical expiry, mechanical zero, actuator containment | UNVERIFIED |
| Game integration | BLOCKED |

Open: PUB-F02, PUB-F05, PUB-F06, DEF-01 on hardware, WP03-R-CLUTCH-01, G2-TRUST, G3-CLOCK, N1 (telemetry
backlog), N2 (far-future sink time) and 1000 Hz availability. The owner-thread rule is asserted in Debug builds
only. The owner decisions DR-02 and DR-T1-04 apply to offline work only.

### Release and distribution

Source only. No binaries, installers or drivers. GitHub's automatic source archives are the only downloads. No
tag, release page or hosted CI result exists at the time of writing. The license is GPL-3.0-only, with the
unmodified license text.

- **Publication record** (added after publication):
  - tag `v0.5.0-alpha`: annotated, object `5cd9c91c`, pointing at commit
    `8287c2ce235dee9c0a5950ff23d8c60933f8dea2`;
  - GitHub pre-release, published 2026-12-19 02:16 UTC: https://github.com/LiranOG/Rage-Dynamics/releases/tag/v0.5.0-alpha,
    not marked latest, no uploaded assets;
  - source archives: GitHub's automatic zip and tar.gz. Each held the 157 files of the tagged commit, byte for byte,
    when checked after publication.

### Work package records

Reviews that changed no source are recorded inside the package they reviewed. Private reports are cited by ID.

#### FFB-04 — Non-actuating device boundary, offline Stage A (started 2026-12-14)

##### Objective and scope

Separate declared capability, access authority, resource ownership and observed state before any supervised
device work. Offline only.

##### Delivered work

A platform-neutral capability snapshot, a single-use lifecycle cycle, a bounded call journal, a pure routing
predicate and a fake device with failure injection. A private Windows reader and a separate ownership library
were compiled and are not published.

##### Interfaces, data and files

`core/hardware/bench.*`, `apps/ffb_bench/route.hpp` and `tests/ffb04`. Existing input interfaces are unchanged.

##### Defects, findings and corrections

An ambiguous type name in the new tests failed on both compilers and was qualified. An independent review
(FFB-04-BC) found no product defect that needed a change.

##### Verification

Software and mock: 62 of 62 groups in MSVC Debug, Release and ASan, reproduced by the independent review. The
four new groups passed with GCC O2, ASan+UBSan and TSan.

##### Measurements

Under deliberate CPU contention on two logical processors, four concurrent pipelines failed closed. This is an
availability observation.

##### Safety and authorization

No device session. Software cleanup and simulated expiry do not establish that a motor has stopped.

##### Limitations and carried items

Driver calls cannot be cancelled, and no physical containment exists.

##### Gate result

G04-A PASS, G04-B PASS offline, G04-C PASS restricted to mocks. FFB-04 and G01 PARTIAL.

#### INT-00 — Isolated bridge research (2026-12-14)

##### Objective and scope

Evaluate a possible input and telemetry boundary on synthetic data. Research only.

##### Delivered work

Seven experiments on contracts, short transitions, torque ambiguity, the Tier A mock, faults and local cost.

##### Interfaces, data and files

None published. The experimental records depended on the compiler and were replaced by RDB1 in INT-01A.

##### Defects, findings and corrections

Early runs passed 2, 5 and 6 of 7 groups before test assumptions were corrected. An ordinary payload copy
cannot establish safe concurrent access.

##### Verification

Software and simulation: 7 of 7 groups in Debug and Release.

##### Measurements

Local process costs only. Not comparable with game, device or motor latency.

##### Safety and authorization

No controller, game or driver access.

##### Limitations and carried items

A safe interface to a game was not shown to exist.

##### Gate result

Research complete. No gate changed.

#### INT-01A — Offline wire contracts and restricted replay (2026-12-15)

##### Objective and scope

Define versioned input and telemetry records and a restricted mock replay for trusted synthetic peers.

##### Delivered work

Little-endian RDB1 encoders and decoders, golden vectors, loss-latching ordered actions, a bounded queue, a
Windows test channel and an inert host that uses the existing solver and mock session.

##### Interfaces, data and files

`core/bridge`, `adapters/transport`, `apps/offline`, `schemas/RDB1.md`, `docs/INT_01A.md` and `tests/int01`.

##### Defects, findings and corrections

An independent audit (INT-01A-AUDIT) raised six findings, AUD-01 to AUD-06. The main ones: a receive call could
block longer than its budget, valid denial states could not be encoded, and large queues could overflow a
default thread stack. None broke offline fail-closed behaviour.

##### Verification

73 of 73 groups in MSVC Debug, Release and ASan, repeated by the audit. GCC O2, ASan+UBSan and TSan passed for
the portable groups.

##### Measurements

A 1 ms sleep woke up to about 16 ms late. It is a diagnostic and not a scheduler.

##### Safety and authorization

Offline only. The host does nothing unless a replay is requested.

##### Limitations and carried items

Checksums provide no authentication. Only one prescribed logical clock was tested.

##### Gate result

G1 (input contract) PASS, G2 (telemetry and local transport) PASS offline, G3 (eligibility) PASS restricted.
Adoption conditional on the audit findings.

#### INT-01A-R1 — Audit remediation (2026-12-15)

##### Objective and scope

Fix AUD-01 to AUD-06 without changing any RDB1 byte.

##### Delivered work

One absolute deadline for each receive call, a private job for each test child, separate validity and
eligibility checks, stronger test oracles and queue storage outside the thread stack.

##### Interfaces, data and files

`core/ffb/telemetry.*`, `core/bridge`, `adapters/transport/section.hpp`, `tests/int01`, the build files and the
source guard. The decoder now returns valid denial records, and callers decide participation.

##### Defects, findings and corrections

All six findings were reproduced first and then fixed. A later independent review (INT-01A-R1-DELTA) found no
defect in the fixes. It asked for a rebase, a deterministic late-lock test and wider source checks.

##### Verification

79 of 79 groups in MSVC Debug, Release and ASan. 23 of 23 compiled mutants detected. GCC suites passed.

##### Measurements

With a 5 ms budget, all 400 test receives timed out logically. Observed wall time had a median of 10.5 ms and a
maximum of 17.8 ms, so this is not a hard bound.

##### Safety and authorization

Offline only. Denial records fail closed and renew nothing.

##### Limitations and carried items

G2-TRUST and G3-CLOCK remain open.

##### Gate result

AUD-01 to AUD-06 fixed offline. Superseded by INT-01A-R2 for adoption.

#### FFB-04-T0 — Supervised read-only capability query (2026-12-17)

##### Objective and scope

Read the identity and the driver-declared capabilities of one real wheel, a Thrustmaster T300 RS GT. The owner
was present and gave one separate authorization for each session. No acquisition, effect, property write or
motor command.

##### Delivered work

Three sessions with a private diagnostic that is not part of this repository.

##### Interfaces, data and files

None published. Device identifiers and raw records stay private.

##### Defects, findings and corrections

Sessions 1 and 2 ended with exit status 3. The record of session 1 was lost when its console closed. In
session 2 every device call succeeded, and the program rejected a documented driver flag that describes a
user-mode data path. FFB-04-T0-R1 corrected that rule.

##### Verification

Session 3 passed: 30 recorded calls, none failed, and the same identity as in session 2. Evidence class:
physical read-only query.

##### Measurements

Driver declarations only. They are not a measured update rate, torque or latency.

##### Safety and authorization

Every authorization was used once and is spent. The owner then withdrew all permission for physical access,
including read-only access.

##### Limitations and carried items

A declared force-feedback capability is not applied torque. Acquisition was not exercised, so DEF-01 was not
covered.

##### Gate result

G04-D PASS, read only. G04-E BLOCKED. FFB-04 and G01 PARTIAL. FFB-05 NO GO.

#### FFB-04-T0-R1 — Capability policy correction (2026-12-17)

##### Objective and scope

Explain the exit status of the first two sessions and correct the capability rule offline.

##### Delivered work

Named rejection and gap predicates, a separate time window for operator entry and a durable private session
journal.

##### Interfaces, data and files

`core/hardware/bench.*` and `tests/ffb04`, with the new groups `ffb04_policy`, `ffb04_gate` and
`ffb04_journal`. The file journal itself is private and is compiled out of this tree.

##### Defects, findings and corrections

The rule treated the emulated-data-path flag as a fault. It is now reported as information. All identity,
count, descriptor and actuator checks remain.

##### Verification

65 of 65 groups in MSVC Debug, Release and ASan. The seven FFB-04 groups passed 21 of 21 GCC runs. Four negative
controls failed as intended.

##### Measurements

Not applicable. Offline replay of a recorded capability set.

##### Safety and authorization

No device access in this package.

##### Limitations and carried items

The message pump, release behaviour and driver cancellation of a future bench are unproven.

##### Gate result

Offline correction complete. It was confirmed by session 3 of FFB-04-T0.

#### INT-01A-R2 — Rebase and image-audit correction (2026-12-18)

##### Objective and scope

Bring INT-01A onto the tree that contains FFB-04-T0-R1 and restore the complete binary audit.

##### Delivered work

A merge of both lines, deterministic late-lock tests, wider isolation checks and, in INT-01A-R2-FIX, a source
fix for the audit finding.

##### Interfaces, data and files

`CMakeLists.txt`, `tests/ffb04/bench.cpp`, `tests/int01`, the source guard and `docs/INT_01A.md`. New option
`RD_PRIVATE_BENCH_JOURNAL`. RDB1 bytes are unchanged.

##### Defects, findings and corrections

The FFB-04 test used `std::filesystem`, which linked a device I/O entry point into Debug and ASan images. The
independent review (INT-01A-R2-DELTA) required the original audit to pass without an exception. The test now
uses plain C runtime calls, and the unmodified audit passes.

##### Verification

82 of 82 groups in MSVC Debug, Release and ASan before the fix. After the fix, the image audit and ten targeted
groups passed in each configuration. GCC passed 21 of 21 FFB-04 runs.

##### Measurements

No timing claim.

##### Safety and authorization

Offline only.

##### Limitations and carried items

The full suite after the fix was deferred to UQ-01.

##### Gate result

Qualified by UQ-01.

#### FFB-04-T1-OFFLINE — Private offline supervisor prototype (2026-12-18)

##### Objective and scope

Model the process design of a future supervised bench with mocks only, after physical access was withdrawn.

##### Delivered work

A separate private project: a supervisor state machine, a grant ledger with crash recovery, a mock owner process
and fault injection. It is not published and no target of this repository uses it.

##### Interfaces, data and files

Public effect: `ffs::cleanIdle` in `core/hardware/bench.hpp` decides whether a device state word may count as
idle after cleanup, with tests in `tests/ffb04/bench.cpp`.

##### Defects, findings and corrections

Audit findings were closed in three revisions (R1 to R3). R3 fixed a GCC compile error and added a warm-up for
the first launch of a newly built test process. No deadline was changed.

##### Verification

Private harness 17 of 17 groups in MSVC Debug, Release and ASan. Its five portable groups passed under GCC O2,
ASan+UBSan and TSan. The guard selftest claims of that time are corrected in PUB-02.

##### Measurements

The first launch of a fresh test process took 0.5 s to 8.6 s, against about 20 to 40 ms when warm.

##### Safety and authorization

Mock only. Ending a process is not driver cancellation, motor expiry or mechanical zero.

##### Limitations and carried items

No physical backend exists. The owner accepted the state-word rule (DR-T1-04) for offline work only.

##### Gate result

Offline prototype qualified. G04-E BLOCKED.

#### UQ-01 — Unified offline candidate and public projection (2026-12-18)

##### Objective and scope

Qualify the INT-01A and FFB-04 changes together and build a separate public projection.

##### Delivered work

One unified private tree, a public projection from an explicit file list, and a public mode in the source guard.

##### Interfaces, data and files

`scripts/public/source_guard.py`, `build.ps1`, `projection_public.txt` and `tests/int01/registration.py`.

##### Defects, findings and corrections

The first two public runs passed 81 of 82 groups. The registration test copied an incomplete tree, and its
repair first excluded files whose names start with `build`. It now excludes directories only.

##### Verification

Final archives: 82 of 82 groups, private and public, in MSVC Debug, Release and ASan. GCC passed 21 of 21 FFB-04
runs and 33 of 33 INT-01A runs. 27 of 27 negative controls behaved as expected.

##### Measurements

No new timing claim.

##### Safety and authorization

Offline only. Nothing was published.

##### Limitations and carried items

Two findings in the private prototype were closed by its revision R3.

##### Gate result

Qualified for an owner decision.

#### ADOPT-01 — Offline adoption of the unified tree (2026-12-18)

##### Objective and scope

Adopt UQ-01 and the private prototype into the private development tree.

##### Delivered work

172 source files, verified by digest, with a rollback copy.

##### Interfaces, data and files

No interface change.

##### Defects, findings and corrections

None.

##### Verification

Integrity verification only. Test results were inherited from UQ-01.

##### Measurements

Not applicable.

##### Safety and authorization

Owner approval for offline adoption. DR-02, the participation rule in the bench context, was confirmed for
offline work only.

##### Limitations and carried items

All physical gates unchanged.

##### Gate result

ADOPTED OFFLINE in the private tree. Not a publication.

#### INT-02 — Standalone offline integration host (2026-12-18)

##### Objective and scope

Connect the wire records, scheduling, solver, mock session and an inert sink in one local program.

##### Delivered work

The host core, five demo scenarios with a JSON trace, the `rd_int02_host` program and seven test groups.

##### Interfaces, data and files

`core/bridge/host.*`, `apps/offline/int02_host.cpp`, `docs/INT_02.md` and `tests/int02`.

##### Defects, findings and corrections

Five local defects were fixed before the first freeze. The independent review INT-02-Q (2026-12-19) then found
two blocking defects. A full sink queue latched the host (Q-F01). A failed measured run returned success (Q-F02):
one 1000 Hz run had stopped after 3 ticks. The review also corrected statements about capacities, clocks and test
coverage.

##### Verification

89 of 89 groups in MSVC Debug, Release and ASan. These results did not reveal Q-F01 and Q-F02. GCC O2 and
ASan+UBSan passed in the review, and the TSan variant did not compile.

##### Measurements

200 ms host windows, superseded by the longer INT-02-R1 runs.

##### Safety and authorization

Synthetic data and an in-memory sink only.

##### Limitations and carried items

Findings Q-F01 to Q-F10 were carried to INT-02-R1.

##### Gate result

CONDITIONAL after review. Not adopted in this form.

#### INT-02-R1 — Host remediation and independent review (2026-12-19)

##### Objective and scope

Close the INT-02-Q findings and have the result reviewed independently (INT-02-R1Q).

##### Delivered work

- Overflow ends the grant, and every queued command is recorded as rejected, also after shutdown.
- Input backlog delays output instead of using an old sample, within the existing lease.
- Diagnostics report attempted, completed and skipped ticks and the first failure.
- Time never moves backwards across host calls, and the first fault is kept.

##### Interfaces, data and files

`core/bridge/host.*`, `apps/offline/int02_host.cpp`, `docs/INT_02.md` and `tests/int02`. Group 89 now checks the
diagnostics report and not only the exit status.

##### Defects, findings and corrections

INT-02-R1Q verified Q-F01 to Q-F10 closed within scope. Q-F11 was informational. Q-F12 was a misplaced owner
backup archive, which was moved with its digest unchanged. Two observations remain open. N1: with more than four
queued telemetry records, one step uses an older record, bounded by that record's lease. N2: a sink time far in
the future makes the host refuse all later work, and a new host is required.

##### Verification

The eight target groups passed in MSVC Release, Debug and ASan, and again in the review's fresh Release build.
Checks per INT-02 group: 109, 73, 87, 494, 316, 44 and 211. GCC 15.2 passed 18 of 18 runs, and 73 added edge
checks passed. The full public suite was not run in that package.

##### Measurements

See *Performance and resource use*. Both 1000 Hz runs were incomplete and returned exit status 6.

##### Safety and authorization

Offline only.

##### Limitations and carried items

One owner thread performs every host call. Release builds do not enforce this.

##### Gate result

GO for offline adoption.

#### ADOPT-02 — Offline adoption of INT-02-R1 (2026-12-19)

##### Objective and scope

Adopt the reviewed INT-02-R1 change into the private development tree.

##### Delivered work

9 files added, 7 modified and none deleted. The private tree has 181 source files.

##### Interfaces, data and files

As INT-02-R1.

##### Defects, findings and corrections

Confirmed that the selftest of the private isolation guard gave false detections. Left open for PUB-02.

##### Verification

Static and binary audits, then 8 of 8 target groups in one Release run.

##### Measurements

None.

##### Safety and authorization

Owner approval for offline adoption only.

##### Limitations and carried items

The private status documents still described the previous state. PUB-02 prepares their correction.

##### Gate result

ADOPTED OFFLINE in the private tree. Not a publication.

#### PUB-02 — Release preparation for 0.5.0-alpha (2026-12-19)

##### Objective and scope

Prepare and qualify this source tree, and repair the private guard selftest. No publication step.

##### Delivered work

The public projection from the adopted tree, this entry, current documentation and the version change. In the
private tree, the selftest now requires a clean complete copy first and accepts a detection only when it names
the injected change.

##### Interfaces, data and files

`VERSION`, documentation, `tests/ffb04/portable.sh`, `scripts/ffb02_portable.sh`,
`scripts/public/test_check_changelog.py` and the line endings of `scripts/public/source_guard.py`. The C++ sources, the CMake files, the fixtures and the public file list are
byte-identical to the INT-02-R1 public preview.

##### Defects, findings and corrections

- **T1-SELFTEST-FP (private).** The selftest copied the tree with a name filter that dropped the source file
  `scripts/public/build.ps1`. Every copy failed for that reason, so its 11 detections proved nothing. The guard
  itself was sound: an independent check on complete copies detected 11 of 11 changes.
- **PUB02-F1 and PUB02-F2.** Two public GCC scripts could not complete. The GCC run of the first frozen archive of
  this package found PUB02-F2, and the archive was rebuilt. See *Fixed*.
- `scripts/public/source_guard.py` had changed from LF to CRLF in the private tree. This tree keeps the published LF
  form. Its content is unchanged.

##### Verification

Repaired selftest: 13 of 13 controls detected for the right reason, and 11 of 11 deliberate failure cases
handled as stated. The results for this tree are in the release notes.

##### Measurements

None added to this file.

##### Safety and authorization

Offline only. No device or game access.

##### Limitations and carried items

Hosted CI has not run on this tree.

##### Gate result

Prepared for owner review. Publication needs separate approvals.

## [0.4.0-alpha] - 2026-12-14

Published on 2026-12-14 as a source-only GitHub pre-release. In the tagged tree, the heading of this entry
reads `Pending`. The date and the publication receipt below were added afterwards in a normal forward
change, as the changelog policy requires. The tag was not moved.

### Release identity

| Field | Value |
|---|---|
| Version | `0.4.0-alpha`. The CMake numeric project version is `0.4.0`. |
| Date | 2026-12-14 (tag `v0.4.0-alpha`, pre-release published 12:22 UTC) |
| Previous version | None. This is the first public release. |
| Compare link | None. There is no earlier version. |
| Status | Alpha. Source-only offline research preview. |
| Work packages | Engineering: P00 to FFB-03. Release engineering: PUB-01 and PUB-01-PUBLISH. |
| License | `GPL-3.0-only` ([LICENSE](LICENSE), [docs/PROVENANCE.md](docs/PROVENANCE.md)) |
| Engineering baseline | FFB-03 offline source archive. Its digest is in [docs/PROVENANCE.md](docs/PROVENANCE.md). |

### Executive summary and scope

This is the first public source preview of an independent steering-wheel input and synthetic
force-feedback research engine in C++20. It publishes the offline FFB-03 baseline as a curated tree. It adds
release documentation, an offline CI definition, structural checks and the GPL-3.0-only license.

The release contains:

- an input-only DirectInput probe with a deterministic mock mode;
- versioned contracts and schemas;
- a Tier A synthetic solver (output `NORMALIZED`, `SYNTHETIC`, confidence `NONE`);
- an oscillation detector and a growth monitor (mock only);
- a simulated steering plant used as test tooling;
- a mock output pipeline with an owner thread, timed transport, a virtual actuator, a watchdog and
  lease expiry;
- 58 offline CTest groups for Windows x64 MSVC (Debug, Release and ASan): the 57 historical groups and one
  wait-precision check added by PUB-01-FIX1.

The release does not contain:

- physical force-feedback output;
- torque calibration;
- game integration;
- vehicle physics;
- binaries, installers or drivers.

There is no previous public version. Compared with the private FFB-03 baseline, the following changed:
publication metadata, documentation, offline checks, the license and the source of the CMake version.
PUB-01-FIX1 also changed how the mock runtime waits, and appended one test group. No control algorithm,
historical test registration, fixture or golden file changed.

### Added

- **License.** [LICENSE](LICENSE) contains the unmodified GNU General Public License version 3 text from
  the GNU project (SHA-256 `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986`). The README
  and [docs/PROVENANCE.md](docs/PROVENANCE.md) state the license as `GPL-3.0-only`, version 3 only.
- **Release identity.** `VERSION` is the single canonical version string. CMake derives its numeric project
  version from it.
- **Public documentation:**
  - README, ROADMAP, CONTRIBUTING, SECURITY and CODE_OF_CONDUCT;
  - architecture, build, testing, safety and limitations;
  - development workflow and release process;
  - provenance, historical references and an evidence summary;
  - a machine-readable project status ([docs/PROJECT_STATUS.json](docs/PROJECT_STATUS.json)).
- **Engineering changelog.** This file, with a detailed entry for every milestone from P00 onward. The
  reusable entry template is [docs/CHANGELOG_ENTRY_TEMPLATE.md](docs/CHANGELOG_ENTRY_TEMPLATE.md).
- **Offline checks in `scripts/public/`:**
  - `build.ps1` builds and tests every preset, with a default test timeout and an optional image audit;
  - `check_version.py` checks version and license consistency;
  - `check_public_tree.py` checks repository hygiene;
  - `source_guard.py` checks the input-only device boundary;
  - `check_changelog.py` checks the structure of this file, with positive and negative tests in
    `test_check_changelog.py`.
- **Continuous integration.** Offline GitHub Actions workflows with read-only permissions and a
  commit-pinned checkout action. A manual workflow runs the GCC supplement.
- **High-resolution waits.** The mock runtime and its pipeline test use a high-resolution wait on Windows
  (`core/ffb/output.hpp`), plus the regression group `ffb03_waits` (#58). See PUB-01-FIX1.
- **Contribution templates.** Issue templates and a pull request template.
- **Line endings.** `.gitattributes` disables line-ending conversion, so historical CRLF fixtures stay
  byte-identical.

### Changed

- The CMake project version moved from the development placeholder `0.1` to `0.4.0`, now read from
  `VERSION`. The placeholder was never released.
- In `schemas/FFB_V2.md` and `schemas/FORMATS.md`, links to private development reports were replaced with
  a note that the record is private.
- The development README and `.gitignore` were replaced with versions written for the public repository.

### Fixed

- **PUB-F04, fixed in code.** On the first hosted CI run, `ffb03_pipeline` and `ffb03_schema` failed on
  the Windows runner. The cause was a 15.625 ms OS timer tick against the runtime's sub-millisecond
  polling. Fixed by PUB-01-FIX1, and confirmed on the runner by the next hosted run. See its record under
  *Work package records*.
- **PUB-F05, mitigated in CI.** Under ASan, parallel tests could starve the live-thread timing groups.
  PUB-01-FIX2 runs those four groups serially. The underlying availability limitation is not resolved. No other product defect was
  fixed. Apart from this fix, code and tests are identical to the FFB-03 baseline.
- Documentation corrections made during release preparation, before the first publication:
  - the PUB-F02 stall count now states 1 stall in 99 ASan executions;
  - the P01-WP01 test count is now recorded as 8 groups;
  - the P01-WP03-R completion date is now recorded as 2026-12-13;
  - the repository URL is now spelled `LiranOG/Rage-Dynamics`, matching the actual repository.

### Removed

- Not applicable to a first release.
- The following development material is intentionally excluded from the public tree. It was not deleted
  from the project:
  - private reports, raw and sanitized logs, device captures and calibration profiles;
  - local project state and internal scope documents;
  - packaging and verification scripts that depend on private data;
  - one tooling test.

### Deprecated

- None.

### Security

- CI uses `permissions: contents: read`, `persist-credentials: false` and a checkout action pinned to a full
  commit SHA. It uses no secrets, no `pull_request_target` and no self-hosted runner.
- [SECURITY.md](SECURITY.md) defines private reporting, including reports about hazards that could make a
  device move.
- `check_public_tree.py` rejects common secret formats, local user paths, device instance paths, email
  addresses, unexpected GUIDs, forbidden file types and unresolved placeholders. It is a guard against
  mistakes, not proof that no sensitive data exists.
- No binaries are published.

### Architecture, mathematics and algorithms

No algorithm changed compared with the FFB-03 baseline. The implemented design is summarised here. The
history below gives each part in detail.

- **Input path (implemented; historical physical input only):**
  - read-only DirectInput backend: non-exclusive, background;
  - placeholder handling after acquire (DEF-01);
  - calibration v2 with outlier rejection;
  - asymmetric steering normalization and an event stream;
  - an absolute QPC scheduler.
- **Contracts (implemented; software):**
  - canonical left-positive frame;
  - separate `NM` and `NORMALIZED` torque domains;
  - a 49-field telemetry registry with per-lane chronology;
  - a single rim-angle authority;
  - an explicit Hold path;
  - an exact effective lease.
- **Tier A solver (implemented; software and simulation).** Centring `−k·θ`, viscous damping `−c·ω`,
  Coulomb friction `−f·sat(ω/ε)` and a soft-lock wall. Each term is clamped to its own budget. The budget
  sum is at most 1, so the composed demand stays in `[−1, 1]`.
- **Monitoring (implemented; mock):**
  - a half-cycle oscillation detector with frozen thresholds;
  - a three-lobe growth monitor with a speed guard;
  - an output-eligibility allowlist.
- **Output pipeline (implemented; mock):**
  - the lease `L` is the minimum of all source and service expiries;
  - the sink duration `d = q·floor((L − t − g)/q)` uses `g = 1 ms` and `q = 100 µs`;
  - SPSC rings between producer, owner and actuator threads, plus an independent watchdog;
  - on Windows, every runtime wait uses a per-thread high-resolution waitable timer, so 250 µs polling does
    not round up to the OS timer tick (PUB-01-FIX1).

  See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

### Interfaces and compatibility

- **Supported platform.** Windows x64 with MSVC (Visual Studio 2022 toolset). CMake presets: `debug`,
  `release`, `asan`.
- **GCC supplement.** Builds and runs selected offline FFB test subsets. It is not a supported platform.
- **CLI `wheel_probe`:**
  - `--mock` modes are deterministic and touch no device;
  - `--list` enumerates attached controllers;
  - `--capabilities` reports one device's advertised layout;
  - `--record`, `--calibrate` and `--migrate-to` acquire and sample a controller, non-exclusive and input
    only.

  Every mode without `--mock` requires an explicit `--supervised` assertion.
- **Formats and schemas:**
  - profile formats `.rdp1` and `.rdp2` (migration from v1 to v2);
  - JSON Lines records;
  - `schemas/ffb-frame-v2.schema.json`, `ffb-solver-v1.schema.json`, `ffb-event-v1.schema.json` and
    `ffb-output-v1.schema.json`;
  - the telemetry registry `schemas/telemetry-v2.csv`.
- **Offline FFB API.** `core/ffb/output.hpp` adds `waitUntil`, `waitFor` and `preciseWaitAvailable`.
  CTest group #58 `ffb03_waits` is appended. Groups #1–#57 keep their names and order.
- **Test scheduling.** `ffb03_threads`, `ffb03_pipeline`, `ffb03_schema` and `ffb03_waits` carry the CTest
  property `RUN_SERIAL` (PUB-01-FIX2).
- **Hardware.** No force-feedback device is supported. Physical input was verified historically on one
  Thrustmaster T300 RS GT. That verification does not cover any other device.
- **Breaking changes.** None for users, because there is no earlier release. Contributors who hold private
  snapshots should note the new version source and the private scripts that are not in this tree.

### Verification and evidence

- **Local, candidate r2 (PUB-01, before the license was added):**
  - environment: fresh extraction on the maintainer's Windows host;
  - Debug, Release and ASan: 57/57 CTest groups each;
  - test names and order are identical to the FFB-03 verification run;
  - all 43 historical per-group check counts matched;
  - binary import and symbol audit: PASS;
  - no compiler or linker warnings under `/W4 /WX`;
  - GCC 15.2 supplement: FFB-01/FFB-02 subsets 35/35 in O2 and in ASan+UBSan. FFB-03 groups passed in
    O2, ASan+UBSan and TSan without sanitizer reports.
- **Earlier failure.** Before r2, one ASan run of candidate r1 failed: the `adapter` group stalled (see
  PUB-F02). A later passing run does not erase that failure.
- **Final candidate.** It was rebuilt and retested from a fresh extraction with the same commands before
  publication. A file cannot contain the results of testing itself, so those results are in the release
  notes and the private publication record.
- **Hosted CI, run 49268019342 on commit `4482fb8`:**
  - repository checks job: PASS;
  - Windows job: FAIL. Debug, Release and ASan each passed 55 of 57 groups; `ffb03_pipeline` and
    `ffb03_schema` failed (PUB-F04), so the image audit did not run.

  The fix is PUB-01-FIX1.
- **Hosted CI, run 49274512868 on commit `d7a2114` (PUB-01-FIX1):**
  - repository checks job: PASS;
  - Windows Debug and Release: 58/58;
  - Windows ASan: 57/58; `ffb03_pipeline` failed once at line 191 (PUB-F05);
  - `ffb03_waits` passed in all presets.

  PUB-01-FIX2 followed. The hosted result for the commit that contains PUB-01-FIX2 is not part of this
  file.
- **Hosted CI on the tagged commit** (recorded after publication). Run 49281812352 on commit `39d6018`
  succeeded: https://github.com/LiranOG/Rage-Dynamics/actions/runs/49281812352
  - repository checks: PASS;
  - Windows Debug, Release and ASan: 58/58 each;
  - image audit: PASS;
  - the 43 historical check counts and the historical order are unchanged.
- **Physical verification.** None in this release. The historical input-only results are listed under
  P01-WP02 and P01-WP03-R.

### Performance and resource use

- Release engineering makes no new performance claim. PUB-01-FIX1 changed only how the mock runtime
  waits; its wait-precision measurements are in its record.
- Candidate r2 CTest wall times on the maintainer host (4 parallel jobs):
  - Debug 59.02 s;
  - Release 17.81 s;
  - ASan 34.33 s.
- The host processing measurements from FFB-02 and FFB-03 are listed in those milestones. They are host
  timings of mock software, not end-to-end or physical latency.

### Safety, security and limitations

- **Gate states:**
  - G01: `PARTIAL`;
  - calibration: `INVALID`;
  - motor polarity: `UNKNOWN`;
  - physical output: `PROHIBITED`;
  - FFB-04: `NOT AUTHORIZED`;
  - game integration: `BLOCKED`;
  - vehicle dynamics: `DEFERRED`.
- **Open findings carried into this release:**
  - WP03-INPUT-01: recovered, cause unknown;
  - WP03-R-CLUTCH-01;
  - X-04: isolated on the new path only;
  - X-05, X-07, X-10 and A01;
  - the uncovered stuck-actuator failure;
  - the 1 kHz availability limitation;
  - PUB-F01: the historical source audit fails on the FFB-03 sources;
  - PUB-F02: one stall in 99 MSVC ASan executions of the `adapter` group, cause unknown;
  - PUB-F04: fixed by PUB-01-FIX1 and confirmed on the hosted runner;
  - PUB-F05: availability under parallel load; mitigated in CI by PUB-01-FIX2; the limitation remains;
  - PUB-F06: an intermittent `guided` failure, seen only in a harsh 2-core emulation; CPU starvation of
    its 250 Hz calibration capture makes the quality gate reject the pose (fail-closed).
- **Canonical register.** [docs/LIMITATIONS.md](docs/LIMITATIONS.md) is the maintained register of open
  findings. This entry does not replace it.
- **Safety guidance.** The safety pages give engineering guidance. They are not additional license terms
  and do not restrict any right granted by GPL-3.0-only.

### Release and distribution

- **Source only.** The release is a tag plus release notes. GitHub's automatically generated source
  archives are the only downloads. No executables, debug symbols, installers, drivers or packages are
  published.
- **License obligations.** If anyone later conveys binaries built from this source, GPL-3.0-only requires
  them to provide the Corresponding Source and the license text. See
  [docs/RELEASE_PROCESS.md](docs/RELEASE_PROCESS.md).
- **Reproducibility.**
  - Build commands and toolchain versions are in [docs/BUILD.md](docs/BUILD.md).
  - MSVC images are not bit-reproducible across build directories (X-11).
- **Checksums and links.** Digests of the GitHub-generated archives, and the release link, can be recorded
  only after the release exists. They are not part of the tagged tree.
- **Publication record** (added after publication):
  - tag `v0.4.0-alpha`: annotated, object `f0effe19`, pointing at commit
    `39d6018526050ba5f488df75936aa59897bc9c2f`;
  - GitHub pre-release: https://github.com/LiranOG/Rage-Dynamics/releases/tag/v0.4.0-alpha, not marked latest, no uploaded assets;
  - source archives: GitHub's automatic zip and tar.gz; their digests were not recorded.

### Work package records

The engineering work packages P00 to PUB-01-PUBLISH were completed before the first public commit. Their
detailed records are under *Pre-public development history*, below.

PUB-01-FIX1 was made after the first public commit and before this release was tagged, so its record is
here. From the next release on, each accepted work package adds its record to *Unreleased*, using the record
template in [docs/CHANGELOG_ENTRY_TEMPLATE.md](docs/CHANGELOG_ENTRY_TEMPLATE.md).

#### PUB-01-FIX1 — Hosted CI timer-granularity fix (2026-12-14)

##### Objective and scope

Fix the failure of the first hosted CI run, without changing any control algorithm, fixture or golden
file:

- run 49268019342, on commit `4482fb8d21614749e66f0a0d82e3d0dc3f13315f`, the first public commit;
- then add a check that would catch the same failure again.

The owner authorized this code change separately (option A). The commit and push each needed their own
approval. No hardware, game or FFB-04 work.

##### Delivered work

- **`waitUntil` and `waitFor`** in `core/ffb/output.hpp` and `output.cpp`.
  - On Windows, each thread uses its own high-resolution waitable timer (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`,
    the same mechanism as `core/timing/scheduler.cpp`), and the wait returns no earlier than its target.
  - On other platforms, and if the timer cannot be created, it falls back to the standard sleep.
  - `preciseWaitAvailable()` reports which of the two is in use.
- **The mock runtime uses it.** Its 250 µs polling (`pause`) and its start-up readiness wait now call it.
- **The integrated pipeline test uses it** for its lifecycle waits and its 250/500/1,000 Hz pacing.
- **Not changed:**
  - the lease, eligibility, solver, detector, session and actuator logic;
  - `tests/ffb03/owner.cpp`, which passed on the hosted runner.
- **New regression group `ffb03_waits`**, appended as #58. It runs 200 waits of 250 µs and 200 waits of 1 ms,
  and requires the median lateness to stay below 2 ms. A 15.625 ms timer tick gives about 16 ms.

##### Interfaces, data and files

- **Changed:**
  - `core/ffb/output.hpp`, `core/ffb/output.cpp`: new functions `waitUntil`, `waitFor`, `preciseWaitAvailable`;
  - `tests/ffb03/integration.cpp`: new mode `waits`;
  - `CMakeLists.txt`: one `add_test`, appended after the 57 historical groups.
- **Registered groups.** 58 per preset. Groups #1–#57 keep their names and order. `build.ps1` and CI now
  expect 58.
- **Documentation updated:** README, TESTING, BUILD, ARCHITECTURE, LIMITATIONS, EVIDENCE_SUMMARY,
  PROJECT_STATUS, CONTRIBUTING and the PR template.
- **Compatibility.** No schema, configuration, CLI or output-record change. The new Windows imports are
  `CreateWaitableTimerExW`, `SetWaitableTimer`, `WaitForSingleObject` and `CloseHandle`. None of them is a
  device or output API, and the image audit's banned list is unchanged.

##### Defects, findings and corrections

**PUB-F04.** On GitHub's `windows-2022` runner, `ffb03_pipeline` (#56) and `ffb03_schema` (#57) failed in
Debug, Release and ASan with `pipe.step(healthy,{},f.in,f.telFrame) line 122`. The other 55 groups passed
in each preset. `ffb03_schema` failed only because it runs the same executable.

| Step | Finding |
|---|---|
| Observation | On the runner, the stop-to-expiry interval was about 15.6 ms. This shows a default OS timer tick of 15.625 ms, so 250 µs and 1 ms sleeps lasted about 15.6 ms each. The maintainer host sleeps about 1.6 ms for a 1 ms request. |
| Mechanism | The runtime's start-up and polling then exceed its 20–50 ms lease and service budgets, and the first command is refused. The pipeline fails closed; the test assertion then fails. |
| Reproduction | Rounding every sleep up to 15.625 ms ticks in a scratch copy of the unfixed code: 3/3 failures at line 122. With a 1 µs tick: 3/3 passes. Limiting the process to 1 or 2 cores alone: 8/8 passes. |
| Not isolated | Which check refused the command: acceptance or publication. |

##### Verification

Software and mock only, on the maintainer host. Debug builds of a scratch copy of the fixed code:

| Condition | Result |
|---|---|
| Fixed code, every remaining ordinary sleep rounded to 15.625 ms | `pipeline` 3/3 pass (8 lifecycle rows, 6 benchmark rows); `waits` 3/3 pass; `ffb03_oracle` and `ffb03_threads` pass |
| Negative control: precise path disabled, same emulation | `waits` fails (median lateness 16.1 ms); `pipeline` fails at line 122, as on the runner |
| Precise path enabled (control for the line above) | Both pass |

The full local regression of the final candidate, and the hosted CI run of the commit that contains this
fix, happened after this file was written. Their results are in the release notes and the private
publication record.

##### Measurements

Wait lateness on the maintainer host, from `ffb03_waits` and medians over 200 waits:

| Request | Median | p90 | Maximum |
|---|---:|---:|---:|
| 250 µs | about 0.25 ms | about 0.27–0.28 ms | below 0.9 ms |
| 1 ms | about 0.50–0.51 ms | about 0.57–0.66 ms | about 0.9–1.1 ms |

With the precise path disabled under a 15.625 ms tick, the median for a 250 µs request was 16.1 ms. These
are host timings. They are not latency or real-time claims.

##### Safety and authorization

- Owner authorization: option A, given in chat.
- Offline and mock only. No device, effect or output code.
- No timer-resolution or priority call. `source_guard` still forbids `timeBeginPeriod`,
  `NtSetTimerResolution` and `SetPriorityClass`.
- Fail-closed behaviour is unchanged. If the precise timer cannot be created, the runtime still refuses
  commands it cannot serve in time, and `ffb03_waits` fails visibly.

##### Limitations and carried items

- When this entry was written, it was not yet known whether the hosted runner passes with the fix. The CI
  run of the commit that contains this entry decides that.
- High-resolution timers improve granularity. They give no real-time guarantee.
- Still open: the 1 kHz availability limitation, PUB-F02 and every other item in
  [docs/LIMITATIONS.md](docs/LIMITATIONS.md).

##### Gate result

| Gate | Result |
|---|---|
| Local verification | PASS for the scoped checks above |
| Hosted verification | Pending when written |
| Tag and release | Not created while hosted CI is not green |

#### PUB-01-FIX2 — CI test isolation for live-thread timing groups (2026-12-14)

##### Objective and scope

Make the second hosted CI run reliable without weakening any test. Run 49274512868, on commit `d7a2114`,
failed once under ASan with `r.count && accepted line 191` in `ffb03_pipeline`. The owner authorized local
preparation of this change and of candidate r5 only. The commit and push need a separate approval.

This is a **CI reliability improvement, not a fix of the runtime availability limitation**. That
limitation stays open.

##### Delivered work

- **`RUN_SERIAL TRUE`.** One `set_tests_properties` line in `CMakeLists.txt` sets this property for the
  four live-thread timing groups: `ffb03_threads`, `ffb03_pipeline`, `ffb03_schema` and `ffb03_waits`.
  CTest then runs each of them while no other test runs.
- **Unchanged:**
  - every assertion, threshold, lease, budget, timeout and fixture;
  - test order and names;
  - the runtime code;
  - the CI requirement of 58 groups in Debug, Release and ASan, plus the image audit.
- **Stress coverage kept:**
  - the in-test stress (`safety_stress`, the 1,000 Hz trials of `ffb03_threads`, the multi-rate and
    held-out sets) runs as before;
  - cross-test contention is no longer produced by the CI schedule itself, so it is documented as a
    separate manual contention procedure in `docs/TESTING.md`;
  - the contention evidence is preserved in the private record.

##### Interfaces, data and files

- **Changed:** `CMakeLists.txt` (one test-property line, with comments).
- **Documentation:** CHANGELOG, LIMITATIONS, TESTING, EVIDENCE_SUMMARY, HISTORICAL_REFERENCES and
  PROJECT_STATUS.
- **Compatibility.** No API, schema, configuration, CLI or output change. Still 58 groups. A full run now
  takes a little longer, because four groups no longer overlap with others.

##### Defects, findings and corrections

- **PUB-F04, confirmed fixed on the hosted runner** (run 49274512868, `d7a2114`):
  - Debug and Release: 58/58;
  - `ffb03_waits` passed in all three presets on `windows-2022`, with a median lateness of 0.32 ms for a
    250 µs request;
  - the line-122 failure did not recur.
- **PUB-F05, new: availability under parallel load.** In the same run's ASan preset, `ffb03_pipeline`
  failed once: the first 250 Hz benchmark trial accepted or applied nothing, and the pipeline failed
  closed. `ffb03_schema` runs the same scenario and passed in that run.

  Local reproduction with r4 ASan, pinned to 2 cores:

  | Condition | Result |
  |---|---|
  | Four concurrent `rd_pipeline pipeline` instances | 7 of 24 failed closed |
  | One instance at a time | 16 of 16 passed |

  Cause: CPU starvation of the runtime's threads by concurrently running tests. This is an instance of
  the documented host-availability limitation.
- **PUB-F06, observation.** In a deliberately harsh emulation (the full ASan suite, `ctest -j 4`, pinned
  to 2 cores), the historical input-hardening group `guided` (#20) failed in 2 of 6 runs, both with and
  without `RUN_SERIAL`.
  - It never failed on the hosted runner (2 runs) or in normal local runs.
  - A later run of candidate r5 captured the detail. The scripted capture samples at 250 Hz over a 100 ms
    window. Under CPU starvation, 21–22 of its 25 scheduled slots were missed. The "insufficient samples"
    quality gate then rejected every pose, and the test failed.
  - This is the same starvation mechanism as PUB-F05. The calibration failed closed, and nothing was
    accepted from too few samples.
  - No change was made to the test.

##### Verification

Local emulation, in scratch copies: the full ASan suite, `ctest -j 4`, pinned to 2 cores, three runs of
each variant.

| Variant | Runs where the four timing groups failed |
|---|---|
| As published | 2 of 3 |
| With `RUN_SERIAL` | 0 of 3 |

`guided` failed once in each variant.

Candidate r5 has the same code and test files as this tree. Two runs on it:

- **Pinned full ASan suite, 3 runs.** 0 failures of the four timing groups. `guided` failed 1 of 3, with
  the detail described above.
- **Separate contention procedure** (four concurrent `rd_pipeline pipeline` instances on 2 cores, 3
  rounds). 0 of 12 runs failed closed in that session, against 7 of 24 in an earlier session with the
  same code. The effect is intermittent.

These are emulation results, not hosted results. The full local regression of the final candidate, and its
hosted CI run, are recorded outside this file.

##### Measurements

- Hosted run 49274512868, CTest wall times: Debug 95.87 s, Release 9.46 s, ASan 89.83 s.
- `ffb03_waits` on the runner, median lateness:

  | Preset | 250 µs request | 1 ms request |
  |---|---:|---:|
  | Debug | 0.321 ms | 0.071 ms |
  | Release | 0.329 ms | 0.170 ms |
  | ASan | 0.318 ms | 0.068 ms |

These are host timings, not performance claims.

##### Safety and authorization

- Owner authorization: local preparation of PUB-01-FIX2 and r5 only.
- Offline and mock only.
- No assertion, threshold or safety constraint was weakened, and no CI requirement was reduced.
- Fail-closed behaviour is unchanged.

##### Limitations and carried items

- **PUB-F05 stays open as a runtime limitation.** With `RUN_SERIAL`, the CI no longer starves the timing
  groups through its own parallelism. Other load on a shared runner can still cause failures, and a
  failure there would be a real availability signal.
- **PUB-F06 is open.** Its mechanism is CPU starvation of the 250 Hz capture schedule, seen only in a
  2-core emulation. No change was made.
- **Hosted result of the r5 change:** unknown when written.

##### Gate result

| Gate | Result |
|---|---|
| Local preparation | Complete; the r5 verification is recorded separately |
| Hosted verification | Pending |
| Tag and release | Not created |


## Pre-public development history (internal milestones, not releases)

These milestones were completed before any public release, in a private development tree. They have no
tags and no commits, and none were reconstructed or backdated. They are listed in the order the work was
done, oldest first, so the history can be read from inception to the first release. REF-01 ran alongside
the end of P01-WP03.

Retrospective grouping, for orientation only. The stages are not versions, and no `0.1`, `0.2` or `0.3`
release was ever made:

| Stage | Milestones | Theme |
|---|---|---|
| 1 | P00, P01-WP01, P01-WP02, P01-WP03, P01-WP03-R | Discovery and input foundation |
| 2 | REF-01, FFB-01, FFB-01-AUDIT | Force-feedback research and contracts |
| 3 | FFB-02 | Synthetic solver and stability tooling |
| 4 | FFB-03, PUB-01, PUB-01-PUBLISH | Mock output pipeline and first publication |

The `4` in `0.4.0-alpha` reflects these four stages.

### P00 — Technical discovery and feasibility (2026-12-12)

#### Objective and scope

Before writing any code, establish what could be built lawfully and safely:

- inventory the development environment and the wheel hardware;
- check candidate game interfaces and telemetry;
- assess force-feedback feasibility, safety requirements and licensing constraints;
- choose the first authorized work package.

Research only. No source code was written.

#### Delivered work

Research and design, not implementation:

- **Discovery questions.** The 50 mandatory discovery questions of the project brief were answered or
  marked unknown.
- **Toolchain inventory:**
  - Visual Studio Build Tools 2022 with MSVC x64 and Windows SDK 10.0.26100.0;
  - CMake 3.31 and Ninja 1.12, bundled with Visual Studio and not on `PATH`;
  - Python 3.11;
  - not installed: clang-cl and the Windows debugging tools.
- **Hardware discovery.** Read-only Plug and Play and registry metadata showed the Thrustmaster T300
  family driver installed and the wheel disconnected. No device was opened. The driver declares a
  1,000 µs minimum force-feedback sample period.
- **Feasibility matrices:**
  - telemetry capability;
  - force-feedback effect feasibility: device-local effects (damping, friction, soft lock) are feasible
    in principle, not run; physics-derived effects are unknown without authorized telemetry;
  - native input capability.
- **Integration strategy.** Five options were compared. The decision:
  - target architecture: a standalone core plus a thin, future, per-build game adapter;
  - immediate work: an independent hardware prototype.

  The core process owns the device for input, FFB, safety and watchdog, in isolation from the game
  process, so that a game crash cannot take the FFB owner with it.
- **Latency framework.** Pipeline stages are classified as known or unknown. Targets, for example an FFB
  calculation p99 below 0.5 ms, are stated as targets, not measurements.

#### Interfaces, data and files

None. Planning documents only. Compatibility: not applicable.

#### Defects, findings and corrections

Blockers:

- There was no authorized game environment.
- There was no official PC release of the target game, and no documented integration or telemetry
  interface.
- Unofficial compatibility layers and community script-hook frameworks were rejected as integration paths.
  They depend on reverse-engineered interfaces or unverifiable provenance, and the layers examined expose
  only gamepad semantics.

Corrections to P00 were recorded later, in P01-WP01 and REF-01.

#### Verification

All 24 acceptance criteria were assessed as PASS within the authorized boundaries, with coverage
limitations stated. Evidence class: research.

#### Measurements

None. No code existed.

#### Safety and authorization

No device was opened or acquired and no force-feedback command was sent. Nothing was installed, modified or
injected in any game or third-party layer.

#### Limitations and carried items

- Native steering: blocked in the environment then available; feasibility unknown for a future authorized
  build.
- Physics-derived force feedback: unknown.
- The wheel was not connected, and its firmware version was unknown.
- License and first commit were left to the owner and resolved later in PUB-01-PUBLISH.
- Vehicle-physics replacement was deferred.

#### Gate result

G00 PARTIAL:

- PASS for the game-independent hardware and force-feedback track;
- BLOCKED for game integration, so the game phases could not start.

### P01-WP01 — C++20 foundation, mock backend and read-only input probe (2026-12-12)

#### Objective and scope

Write the first code: a Windows x64 C++20 CMake project with:

- a hardware abstraction;
- a deterministic mock backend;
- a read-only DirectInput backend;
- calibration and normalization;
- timing statistics;
- the `wheel_probe` CLI.

Verify everything offline. No output path, game code, virtual controller or background service.

#### Delivered work

- **Hardware abstraction** (`core/hardware/backend.*`):
  - typed status codes with an optional HRESULT;
  - device identity, layout and slots, and a read contract;
  - a noncopyable single-owner backend;
  - discovery returns a capability record for each device.
- **Lifecycle:**
  - states: device available, opening, active, disconnected, fault and closed;
  - one reacquire per uninterrupted loss;
  - a pending read never publishes old values;
  - reconnecting needs an explicit close, re-enumeration and selection;
  - there is no hot-plug watcher.
- **Mock backend** (`adapters/hardware/mock/`). A compiled 128-frame trace with injectable frames,
  scripted time, error codes, presence and acquisition outcomes.
- **DirectInput 8 backend** (`adapters/hardware/directinput/`):
  - a metadata-only inventory and non-exclusive acquisition;
  - bounded `DIJOYSTATE2` decoding that publishes only resolved axes, buttons and POV slots;
  - HRESULT classification.
- **Calibration v1 and normalization** (`core/calibration/profile.*`, `core/input/normalize.*`):
  - steering is clamped to the measured endpoints and divided by the left or right span relative to
    centre, so the scaling is asymmetric;
  - an optional deadzone `d` maps `|x|` to `max(0, |x| − d)/(1 − d)`;
  - radians use half the supplied lock-to-lock angle;
  - pedals use `(clamped − min)/(max − min)`, optionally complemented;
  - saturation is flagged;
  - missing required samples invalidate the result.
- **Timing** (`core/timing/timing.*`). A QPC clock in nanoseconds, nearest-rank quantiles (the
  `ceil(p·n/100)`-th value) and the population standard deviation as jitter.
- **CLI `wheel_probe`** (`apps/wheel_probe/`):
  - options are validated before any device access;
  - modes: inventory, deterministic mock recording, supervised recording and interactive calibration;
  - bounded recording: a provisional 4 ms period, at most 7,500 attempts and 1–30,000 ms;
  - output as JSON inventory and JSON Lines records.

#### Interfaces, data and files

- **Formats.** Five versioned formats are documented in `schemas/FORMATS.md`, including the ordered
  `.rdp1` profile grammar and the JSON Lines records.
- **CMake.** Presets `debug`, `release` and `asan`.
- **Tests.** `tests/unit/tests.cpp` and `tests/integration/probe.py`.
- **Compatibility.** This was the first code.

#### Defects, findings and corrections

- **Build and output.** Initial build failures and an intermittent empty redirected output under ASan
  were corrected before acceptance. The teardown behaviour behind the empty output was not isolated. A
  regression check of 60 redirected calibration responses was added.
- **P00 audit.** An addendum recorded corrections to P00 without rewriting the P00 reports.

#### Verification

- **CTest.** Eight groups, in both preset and clean builds of Debug, Release and ASan: six runs, all exit 0:

  | Group | Checks |
  |---|---:|
  | `calibration` | 28 |
  | `contracts` | 35 |
  | `mock` | 719 |
  | `lifecycle` | 324 |
  | `timing` | 12 |
  | `persistence` | 11 |
  | `directinput` | 13 |
  | `cli` | Black box |

- **Inventory.** The real inventory ran DirectInput creation and enumeration with no device attached.
- **Not tested.** No physical layout, acquisition or state stream.

#### Measurements

One Release mock run: 128 attempts, all valid. Functional host timing only, in nanoseconds:

| Stage | p50 | p99 | Maximum |
|---|---:|---:|---:|
| Backend read | 100 | 200 | — |
| Normalization | 100 | 300 | — |
| Processing including read and normalization | 200 | 500 | 4,200 |

Serializing one batch after close took 1,127,900 ns. No physical rate or latency was measured.

#### Safety and authorization

- Input only. There is no output interface, effect code or motor path.
- All output commands, including zero-force effects, are prohibited.
- The source and dependency audit passed.

#### Limitations and carried items

- G01-C (physical input) was not run, because no controller was attached.
- One controller, 8 axis slots, 128 buttons and 4 POVs.
- No separate USB pedals.
- Calibration takes a single sample per pose.
- No button edge events or debounce.
- No real-time guarantee.

#### Gate result

G01-A (build foundation) PASS. G01-B (mock and read-only backend) PASS. G01-C NOT_RUN. G01 PARTIAL.

### P01-WP02 — Supervised physical input verification and DEF-01 (2026-12-12)

#### Objective and scope

Verify the read-only input path on the real wheel with the owner present: identity, axis mapping, buttons,
calibration, normalized accuracy, timing and lifecycle. Input only; no output.

#### Delivered work

- **Identification and mapping.** On a Thrustmaster T300 RS GT with pedals connected through the base:
  - steering is slot 0, accelerator slot 5, brake slot 1 and clutch slot 6;
  - each axis was confirmed by isolated movement, with 0 counts of cross-axis deviation;
  - both paddles, nine rim buttons and eight POV directions were verified;
  - two advertised button slots have no physical control on this rim.
- **DEF-01 fix.** After every Acquire, the device reports a synthetic all-midpoint state for about
  90–250 ms. This state is now detected and treated as pending, with a bounded warm-up, instead of being
  published as input.
- **Calibration.** Profiles were captured, saved, reloaded and validated against live capabilities: two
  complete runs and one partial run.

#### Interfaces, data and files

- Additive recording summary fields: warm-up pending reads and warm-up duration.
- After warm-up, the first logged sequence may start at 2 (DEF-05, documented in `schemas/FORMATS.md`).
- The `directinput` group grew from 13 to 22 checks.
- Compatibility: additive fields only.

#### Defects, findings and corrections

| ID | Severity | Summary | Status at close |
|---|---|---|---|
| DEF-01 | Critical | The placeholder state was published as valid input after Acquire | Fixed, unit-tested and physically verified |
| DEF-02 | Medium | Calibration lacks plausibility checks | Open (closed in P01-WP03) |
| DEF-03 | Low | The primary read-loss result was overwritten by the reacquire result | Open (closed in P01-WP03) |
| DEF-04 | Low | `missed_deadlines` mixed two quantities | Open (closed in P01-WP03) |
| DEF-05 | Info | The first sequence after warm-up is 2 | Documented |
| DEF-06 | Low | The tooling assumed PowerShell 7 | Open (closed in P01-WP03) |
| DEF-07 | Info | The historical verifier is pinned to WP01 hashes | Open (closed in P01-WP03) |
| DEF-08 | Info | Debug and ASan images keep unreferenced data | Accepted; Release is clean |
| DEF-09 | Low | No automated test of the DirectInput backend | Open (closed in P01-WP03) |
| DEF-10 | Info | A genuine all-midpoint state would be held as pending | Accepted, bounded |
| DEF-11 | Info | The removal window is unobservable | Limitation |

One unexplained clutch step from 34,888 to 0 occurred in a single poll, in 1 of about 11 presses.

#### Verification

- **CTest.** 8/8 in Debug, Release and ASan, before and after the fix, in fresh and clean directories, with
  no warnings.
- **Lifecycle.** 44 of 44 physical recordings closed normally. 20 rapid open and close cycles.
- **Accuracy.** Steering −1 to +1 and pedals 0 to 1. Saturation occurred only beyond the calibrated bounds.
  0 invalid inputs.

#### Measurements

Physical input, nominal 4 ms period, one host:

- 58,000 attempts in 10 sessions;
- poll interval p50 4.076 ms, p99 5.065 ms;
- read p99 9 µs;
- 0 missed slots and 0 failed reads.

Calibration repeatability:

- centre spread 123 counts;
- left endpoint spread 170 counts, right 48;
- pedals exact;
- pose noise at most 2 counts.

#### Safety and authorization

- The owner was present.
- Access was non-exclusive only, and an input-only source and binary audit was run.
- The only wheel motion was the vendor's own startup calibration on a supervised USB replug, with no
  project process running.

#### Limitations and carried items

- The 1080° rotation is owner-stated, not measured.
- The firmware version is unknown.
- Buttons and diagonals were verified with one press each.
- Access-loss and hour-scale tests were not run.
- There is no reference instrument for angular accuracy.
- The USB report rate and end-to-end latency are unknown.
- Force-feedback output is not implemented and is prohibited.

#### Gate result

G01-C PASS (input only). G01-A and G01-B re-established PASS. G01 PARTIAL, because physical
force-feedback output is unimplemented and needs separate authorization.

### P01-WP03 — Input hardening, calibration v2, events, scheduler and mock torque supervisor (2026-12-12)

#### Objective and scope

Harden the input probe by closing the WP02 defects. Add:

- multi-sample calibration with validation and migration;
- button and POV edge events;
- a paced scheduler with benchmarks;
- a memory-only torque safety supervisor.

Then attempt the physical benchmark. Input only; no output.

#### Delivered work

- **Defect closure:**
  - DEF-02, plausibility checks: distinct slots, advertised bounds, a span of at least 50 % on each axis,
    and a steering centre at 40–60 % of the span;
  - DEF-03: primary and recovery diagnostics are kept;
  - DEF-04: wake lateness, skipped slots, completion misses and the unpolled tail are counted separately,
    and attempts + skips + tail = scheduled capacity;
  - DEF-06: Windows PowerShell 5.1 support and UTF-8 logs;
  - DEF-07: historical checks are selected by revision;
  - DEF-09: a scripted InputDevice drives the real `DirectInputBackend` in tests;
  - DEF-10, bounded: legitimate repeated midpoint states after initialization are accepted (tested with
    600), while 501 consecutive ambiguous pending returns, or 1.5 s after acquire, are rejected.
- **Calibration v2 (`.rdp2`, `core/calibration/pose.cpp`).** For each pose the probe:
  - opens the device fresh;
  - samples at 250 Hz over a 100 ms window (configurable 40–2,000 ms);
  - needs at least 20 samples (configurable 5 to the slot count), with an 80 % retention floor;
  - rejects outliers beyond `max(2 counts, 0.1 % of span, 4.5 × MAD)`;
  - requires peak-to-peak stability of at most 0.2 % of span;
  - takes the median of the retained values.

  A quality record is stored. Profiles migrate from v1 with explicit confirmation and no-replace writes.
- **Input events** (`core/input/events.*`):
  - button and POV edges are emitted in slot order;
  - paddles are relabelled;
  - a baseline is taken without edges whenever input becomes available;
  - ordinary buttons have an optional 0–100 ms debounce; paddles and POV are immediate.
- **Scheduler** (`core/timing/scheduler.*`):
  - an absolute QPC grid with 4, 2 and 1 ms periods;
  - the latest due slot is claimed, with no catch-up burst;
  - two waiting methods: `sleep_for` and a high-resolution waitable timer;
  - per-process CPU and cycle counters;
  - no global timer, priority or affinity change.
- **Torque supervisor v1** (`core/safety/supervisor.*`, memory only, not linked into `wheel_probe`):
  - TorqueCommand v1: a validity flag, a strictly increasing sequence, a nondecreasing issue time, a
    lifetime and a signed finite N·m value, where positive means simulated rightward torque;
  - states: idle, armed, active, a latched zero fault, explicit re-arm and terminal shutdown;
  - simulation policy: ±1 N·m, 100 N·m/s slew, 20 ms heartbeat, telemetry age below 30 ms and lifetime in
    `(0, 25 ms]`.

#### Interfaces, data and files

- **Profiles.** Profile format v2 (`.rdp2`) with migration from v1 (`--migrate-to`).
- **New CLI options:**
  - paced recording and simulation: `--hz`, `--timer`, `--still`;
  - debounce: `--debounce-ms`;
  - calibration windows: `--window-ms`, `--min-samples`;
  - scheduler counters in the recording summaries.
- **CTest.** Ten groups added, for 18 in total:
  - `adapter`, `poses`, `guided`, `events`, `scheduler`;
  - `safety_limits`, `safety_faults`, `safety_lifetime`, `safety_stress`;
  - `wp03_cli`.
- **Compatibility.** Version 1 profiles stay readable and can be migrated.

#### Defects, findings and corrections

- **WP03-INPUT-01** (opened).
  - The device identity matched, but four initialization attempts timed out without valid input.
  - A WP02 control binary and one delayed read also produced no valid input.
  - All 18 planned physical benchmark cells were not run.
  - There was no fallback to midpoint samples.
- **Tooling.**
  - The verifier lost inherited Git settings after the Visual Studio environment import, and it unpacked
    a subcommand as letters. Both were fixed.
  - A wrapper quoting error was found and superseded.
  - A test was split to check refusal to overwrite separately from cancellation.

#### Verification

- **CTest.** 18/18 in fresh Debug, Release and ASan builds. All 17 compile commands were checked for C++20,
  `/W4 /WX /EHsc /permissive-`.
- **Redirected responses.** 60/60.
- **Events.** 54 assertions.
- **Event replay.** Replaying 61,250 samples from twelve WP02 captures matched independent differences:
  - 39 presses and 39 releases;
  - 20 left and 10 right paddle presses;
  - 26 POV transitions.
- **Safety groups:**

  | Group | Checks |
  |---|---:|
  | `safety_limits` | 12 |
  | `safety_faults` | 98 |
  | `safety_lifetime` | 89 |
  | `safety_stress` | 201,002 (100,000 signed changes, 1,000 emergency stops) |

- **Limits trace.** +9 N·m requested at 105 ms and 115 ms produced +0.5 and then +1 N·m. Reversing to
  −9 N·m at 116 ms produced +0.9 and then −1 N·m at 135 ms.

#### Measurements

Release mock scheduler comparison. Software, one host, three 4 s trials per condition, medians.

| Rate | Waiting method | Achieved | Interval p99 | Wake p99 | Skips | Completion misses |
|---|---|---:|---:|---:|---:|---:|
| 250 Hz | High-resolution timer | 249.990 Hz | 4.493 ms | 0.698 ms | 0 | 0 |
| 500 Hz | High-resolution timer | 499.970 Hz | 2.369 ms | 0.613 ms | 0 | 0 |
| 1,000 Hz | High-resolution timer | 999.445 Hz | 1.426 ms | 0.730 ms | 14 | 1 |
| 1,000 Hz | `sleep_for` | 660.956 Hz | 2.151 ms | 1.954 ms | 8,153 | 45 |

CPU use was 0.26–0.91 % of one core. The 250 Hz high-resolution timer was kept as the provisional default.

#### Safety and authorization

- The supervisor is mock only. It earns no hardware safety credit.
- It runs only when serviced through its API. There is no autonomous watchdog thread.
- The emergency signal is simulated.
- Physical output remains prohibited.

#### Limitations and carried items

- WP03-INPUT-01 blocked live use at the end of this milestone.
- There is no hard deadline guarantee, and skips appear at 1,000 Hz.
- The supervisor has no physical stop path.

#### Gate result

| Gate | Result |
|---|---|
| Input defect closure | PARTIAL |
| Calibration robustness | PASS, software |
| Events | PASS, software |
| Scheduler | PASS with observed limits |
| Physical benchmarking | FAIL at initialization |
| Mock FFB safety | PASS, mock only |
| Build and regression | PASS |

P01-WP03 PARTIAL. G01 PARTIAL.

### REF-01 — Reference research and independent force-feedback solver design (2026-12-12)

#### Objective and scope

Research only. Study a publicly visible third-party force-feedback implementation and the primary
literature, then derive an independent force-feedback design for this project. The reference was
GTAVManualTransmission by ikt32, pinned at commit `74019c83`. It has no identified license, so it was
treated as all rights reserved and read only. Implementation authorization: none.

#### Delivered work

Research and design, not implementation:

- **Reference analysis.** Architecture and data flow, hardware interface (DirectInput effects), and safety
  and failure analysis. The reference has no physical torque unit and works in effect units. Its "damper"
  is a friction effect. It has no dedicated safety layer.
- **Mathematical analysis:**
  - slip angle, longitudinal slip and lateral tyre force;
  - self-aligning torque, including pneumatic-trail collapse: in the brush-model shape
    `|F_y| = μF_z[1 − (1 − x)³]`, the aligning moment peaks at `x = 1/4`;
  - load transfer, steering geometry and trail;
  - low-speed behaviour and contact loss;
  - damping, friction, soft lock, clipping, lookup tables and gain scaling.
- **Independent solver specification:**
  - sign and frame conventions;
  - Tier A: synthetic centring, viscous damping, Coulomb friction and a soft lock, all `NORMALIZED`,
    `SYNTHETIC`, confidence `NONE`;
  - Tier B: a single-track estimate `F_yf = (m·b·a_y + I_z·ṙ)/L` with a relaxation-length slip filter,
    normalized unless every parameter is profile-backed;
  - Tier C: native torque (C1) or a per-wheel estimate (C2);
  - a component catalogue, a parameter provenance policy and the rule "never substitute zero for an
    unknown".
- **Telemetry and planning documents:**
  - a telemetry requirement registry of 49 fields, TEL-01 to TEL-49;
  - an effect feasibility matrix and a real-time architecture;
  - a validation and benchmark plan.
- **Proposed roadmap FFB-01 to FFB-09.** Contracts, Tier A with replay and simulation, output backend
  (mock), no-torque bench, low-gain bring-up, characterization, synthetic Tier B, game adapter (blocked)
  and live Tier B/C (blocked). Later milestones refined this plan. For example, FFB-03 implemented a
  mock-only output pipeline and no DirectInput output backend.

#### Interfaces, data and files

None. Design only. The design later shaped `core/ffb/` and `schemas/telemetry-v2.csv`.

#### Defects, findings and corrections

A P00 statement about the reference repository's release tags was corrected. The P00 reports were not
rewritten.

#### Verification

Research. Every statement is classified as source-verified, documented, inferred, proposed or unknown, with
an evidence register. No code tests.

#### Measurements

None.

#### Safety and authorization

- No implementation and no physical output.
- The reference was read only. According to the development record, no code, text or assets were copied.
- PUB-01 later scanned the public tree for identifiers specific to the reference and found none.
- A full textual similarity comparison has not been run.

#### Limitations and carried items

- The design values are proposals and have not been validated.
- Physics tiers need authorized telemetry.
- Game-dependent steps are blocked.

#### Gate result

Research complete. No gate changed. G01 PARTIAL.

### P01-WP03-R — Input recovery, physical revalidation and FFB-01 specification (2026-12-13)

#### Objective and scope

Diagnose WP03-INPUT-01 and recover physical input. Revalidate calibration v2 and the scheduler matrix on
the wheel. Reconcile the REF-01 research with the input work and specify FFB-01. Input only.

#### Delivered work

- **Diagnostic tools.** Independent DirectInput and Raw Input observers, a scripted trial runner and a
  supervised lab procedure. These tools are private and not published.
- **Root-cause investigation, before reconnect:**
  - every call succeeded, from device creation through Acquire;
  - all 1,127 Poll calls returned `DI_NOEFFECT`;
  - every state read was the all-midpoint placeholder;
  - an independent Raw Input observer received zero target messages over 6.000 s.
- **Root-cause investigation, after one owner-authorized USB reconnect:**
  - the placeholder cleared after three ambiguous reads, 14.136 ms after acquisition;
  - the time from identification to capabilities fell from 2,627.432 ms to 305.664 ms, a single
    comparison.

  Input was recovered operationally. The initiating cause was not isolated.
- **No production code correction was justified.** The post-Acquire guard was kept: 501 pending returns or
  1.5 s. No synthetic fallback, added delay or pedal filter.
- **REF-01 reconciliation.** Eight design decisions. Traceability for 12 hardware and 16 safety
  requirements. The FFB-01 implementation specification.

#### Interfaces, data and files

No interface changed. Compatibility: unchanged.

#### Defects, findings and corrections

- **WP03-INPUT-01.** Recovered; cause unknown.
- **WP03-R-CLUTCH-01** (opened).
  - The 25 lab recordings contain 126,652 consecutive pairs and 73 clutch transitions from nonzero to zero.
  - Two transitions exceeded the 16,384-count analysis flag: 37,008 to 0 and 35,402 to 0, each within one
    3.6–4.2 ms interval.
  - Both were the first zero transition of their recording.
  - There was no concurrent skip, miss or error.
  - This is similar to the P01-WP02 observation of 34,888 to 0. No smoothing was applied.
- **Lab tooling defect.** The validator compared a combined key with a bare name and wrongly expected
  inverted steering. It was fixed and tested, and all evidence was preserved.

#### Verification

- **CTest.** 18/18 in all three presets. The `adapter` group covers 1,633 checks.
- **Replay.** Two native captures were replayed through an injected device without opening hardware.
- **Supervised physical input tests:**

  | Test | Samples | Result |
  |---|---:|---|
  | Steering | 1,750 | Slot 0 span 39,741 counts |
  | Accelerator | 1,500 | Full range on slot 5 |
  | Clutch | 3,000 | — |
  | Pedal overlap | 2,000 | — |
  | Edge events | 3,000 rows | All 12 edges matched the raw transitions |
  | Normalization | 3,000 | — |

- **Totals.** 25 lab recordings with 126,677 valid samples and no failed reads.
- **Recomputation.** An independent recomputation over 120,427 normalized samples agreed within 1e−12.

#### Measurements

Physical input, one host, high-resolution waitable timer, absolute QPC grid.

- **Scheduler matrix.** 18 sessions of 10 s (three repeats per rate, still and active), 104,927 valid
  samples out of 105,000 slots:

  | Rate | Skips | Completion misses | Interval p99 | Notes |
  |---|---:|---:|---|---|
  | 250 Hz | 0 | 0 | about 4.499 ms | Read p99 11.5 µs |
  | 500 Hz | 4 | 0 | 2.425–2.443 ms | — |
  | 1,000 Hz | 69 | 4 | 1.447–1.456 ms | — |

  Process cycles were 20.51, 29.21 and 42.14 million per second at 250, 500 and 1,000 Hz.
- **Calibration v2.** Two nine-pose captures. Every one of the 18 poses retained 60/60 observations with
  zero outliers. Steering centre 32,734 versus 33,047 counts, a difference of 313 counts or 0.478 % of span.
- **Stationary.** A 30 s run at 250 Hz gave 7,500 samples with unchanged axes and no errors.

#### Safety and authorization

- Owner confirmation was recorded for each launch, pose and save.
- Access was non-exclusive and input only.
- There was exactly one owner-authorized reconnect.
- No motor output, exclusive mode, game work or physics work.

#### Limitations and carried items

- The initiating cause of WP03-INPUT-01 is unknown and may recur.
- The clutch discontinuities are unexplained.
- Rotation and absolute angle accuracy are unverified.
- Longer soak tests were not run.
- No claim is made about USB report rate or end-to-end latency.
- 250 Hz with the high-resolution timer stays the default.

#### Gate result

| Gate | Result |
|---|---|
| Root cause | PARTIAL |
| Physical input recovery | PASS for the observed sessions |
| Calibration v2 | PASS for two captures |
| Physical scheduler | PASS with measured skips |
| Input stability | PARTIAL |
| Automated regression | PASS |
| REF-01 reconciliation | PASS (design) |
| FFB-01 specification | Ready for review |

P01-WP03 and P01-WP03-R remain PARTIAL. G01 PARTIAL.

### FFB-01 — Versioned offline force-feedback contracts (2026-12-13)

#### Objective and scope

Implement the offline contracts specified in REF-01 and P01-WP03-R: coordinates, torque domains, the
telemetry registry and validation, configuration, component composition and a serviced mock session.
Contracts only: no solver, no device output.

#### Delivered work

- **`rd_ffb` library.** An isolated C++20 static library in `core/ffb/`: `contracts`, `telemetry`,
  `configuration`, `mock` and `serialization`.
- **Coordinate contract.**
  - internal frame: X forward, Y left, Z up;
  - steering, rim angle and velocity, yaw and rim torque are left positive;
  - the input calibration output is right positive and is negated exactly once;
  - `bridgeToV1Mock` is the only boundary back to the P01-WP03 supervisor. It accepts NM only and rechecks
    the lease.
- **Torque domains.**
  - `Amount<NM>` and `Amount<NORMALIZED>` require explicit construction;
  - wire tags must match the active variant;
  - normalized values are restricted to `[−1, 1]`;
  - no operator crosses domains;
  - source labels are `SYNTHETIC`, `ESTIMATED_MODEL` and `MEASURED`.
- **Telemetry registry v2.**
  - 49 fields aligned with the REF-01 identifiers, with units, layouts and canonical signs;
  - 49 × 4 fixed sample slots with presence and validity masks;
  - per-lane times and an explicit age policy;
  - "unsupported", "unknown" and "temporarily unavailable" are distinct;
  - zeros are never inferred.
- **Configuration v2.**
  - the loader is strict, with typed `config.*` errors and no defaults;
  - a reload needs a higher revision and an explicit re-arm;
  - an invalid reload locks the session.
- **Composition.**
  - one to eight supplied components;
  - inclusion and exclusion masks, with no double counting;
  - native measured torque is accepted for the steering column only;
  - deterministic summation in ascending component ID, with overflow checks.
- **Serviced mock session.**
  - states: idle, arm, armed at zero, active;
  - the envelope multiplies demand by the mix and user gains, clamps it to the cap and limits it by
    slew × elapsed ns;
  - faults bypass gain and slew, request zero immediately and latch;
  - emergency has priority;
  - recovery is explicit and needs a higher epoch.

  `TorqueCalibration` exists only in an empty, invalid form.

#### Interfaces, data and files

- **Schemas:** `schemas/FFB_V2.md`, `schemas/telemetry-v2.csv` and `schemas/ffb-frame-v2.schema.json`.
- **Fixtures:** `tests/fixtures/mock-nm.cfg`, `mock-normalized.cfg`, `commands.txt` and `expected.golden`.
- **Tests:** `tests/unit/ffb.cpp`.
- **CTest.** Ten groups registered as #1–#10: `ffb_contracts`, `ffb_telemetry`, `ffb_dependencies`,
  `ffb_composition`, `ffb_config`, `ffb_timing`, `ffb_safety`, `ffb_mutations`, `ffb_property`,
  `ffb_replay`.
- **Compatibility.** The 18 earlier groups and their files are intact. The input application keeps its
  original link graph.

#### Defects, findings and corrections

Development runs exposed four issues, all preserved in the record:

- a compile error in an unfinished test file;
- a 27/28 run caused by a test that did not distinguish two bounds: `2^64` is out of range for
  `uint64`, but it is a legal `double` under the documented parser bound. The test now distinguishes them;
- an audit false positive on an identifier substring;
- an unexpected runtime import.

The final run superseded them. No historical test was removed.

#### Verification

- **CTest.** 28/28 in all three presets: Debug 6.62 s, Release 5.81 s, ASan 7.93 s.
- **Nonfinite mutations (U-03).** 312 per configuration: 104 floating scalar coordinates, each with NaN,
  +∞ and −∞. Every mutation ends in a fault, an invalid lease and immediate zero.
- **Property test (U-05).**
  - inputs: LCG `x ← 1664525x + 1013904223 mod 2^32`, 4,096 samples per cell at 250, 500 and 1,000 Hz in
    both domains;
  - 24,576 healthy samples per configuration, 0 bound violations;
  - `|Δ| ≤ rate × Δt + 1e−12`;
  - 98,354 assertions in total.
- **Configuration (U-08).** `ffb_config` passed 732 checks.
- **Golden replay.** Byte-identical. The `expected.golden` SHA-256 starts `94eaad32`.
- **Rebuild.** A sanitized re-extraction rebuilt 28/28.
- **Traceability.** Of the 28 reconciled records: 2 implemented offline, 3 mock-verified, 13 partial,
  7 blocked, 2 planned and 1 not run.

#### Measurements

Not applicable. Suite durations only; no latency claim.

#### Safety and authorization

- **Isolation.** The library links no device adapter. This was verified on the CMake graph, the generated
  edges, the release image and symbols.
- **Session.** Single caller, with no thread and no watchdog.
- **Hardware output.** Prohibited.

#### Limitations and carried items

No solver and no independent watchdog. NM has no device rating. Calibration exists only as an empty,
invalid record. Carried: WP03-INPUT-01 and WP03-R-CLUTCH-01.

#### Gate result

FFB01-G01 to G06 PASS for the scoped offline contracts. An independent review had not run yet;
FFB-01-AUDIT followed. G01 PARTIAL.

### FFB-01-AUDIT — Independent contract audit and remediation (2026-12-13)

#### Objective and scope

Independently reproduce FFB-01 and audit its sources, safety logic and schemas. Close the confirmed
contract defects before any solver work. Define source authority and multi-rate semantics for FFB-02.

#### Delivered work

- **Failing-first probes.** `tests/audit/ffb_probes.cpp` reproduced 8 contract violations on MSVC and GCC
  before any source edit.
- **A01, single rim authority.** InputFrame is the only source of rim angle and velocity. TEL-01 and TEL-02
  are echoes. An echo must not be newer than the input and must be bit-identical at the matching time.
  Coherence faults use `reference`.
- **A01-S.** Sign agreement between steering and rim angle is enforced.
- **A01-Y.** Yaw comes only from TEL-06. Tier A uses no yaw.
- **A02, per-lane chronology per epoch.** The session rejects older records, same-time altered records and
  same-time transitions from invalid to valid.
- **A03, explicit Hold path.** The additive `MockSession::submit(..., Hold{input, telemetry}, ...)` was
  added. A held record must equal the accepted one and keeps its original age. The strict six-argument
  `submit` is unchanged.
- **Effective lease.** `validUntil()` returns the exact effective lease.
- **A04, portability.** Fixtures are read in binary. CRLF pairs map to LF only at the comparison boundary.
  The golden bytes are unchanged.
- **X-01 to X-03.**
  - X-01: Tier A must be `SYNTHETIC` with confidence `NONE`.
  - X-02: native rack force is rejected; only column N·m binds.
  - X-03: variant access is checked.
- **Requirements for FFB-02.** The multi-rate contract and the budget design were defined (X-08, X-09).

#### Interfaces, data and files

- **Additive API only:**
  - the Hold overload of `submit`, `validUntil` and per-lane chronology;
  - an amendments section in `schemas/FFB_V2.md`.
- **CTest.** Eight entries appended as #29–#36: `ffb_authority`, `ffb_chronology`, `ffb_multirate`,
  `ffb_portability`, `ffb_closure`, `ffb_records`, `ffb_schema`, `ffb_probes`.
- **Files.** `tests/integration/ffb_schema.py` and `tests/audit/ffb_probes.cpp`.
- **Size.** The `core/ffb` library grew by 173 lines and lost 29.
- **Compatibility.** Schema 2, all enumerations and wire tags, every fixture and the golden file are
  byte-identical to FFB-01. No migration.

#### Defects, findings and corrections

Nineteen findings, from `FFB-01-AUDIT/03`:

| Status | IDs |
|---|---|
| Closed | A01, A02 and A03 (high); A01-S, X-01 and X-02 (medium); A04 and X-03 (low) |
| Gated | A01-Y (yaw rule, medium) and X-04 (v1 bridge lifetime, medium), deferred to later milestones; X-08 (medium) and X-09 (low), the FFB-02 entry requirements |
| Open and documented | All low: X-05 (reload diagnostics), X-06 (pre-epoch faults not serializable), X-07 (mock acknowledgement after reload), X-10 (subnormal time steps accepted) |
| Documented | X-11 (MSVC images not bit-reproducible across build directories) and X-12 (unbounded diagnostic counters) |
| Workaround | ENV-01: the redirected-output check fails where the environment sets `NoDefaultCurrentDirectoryInExePath`; an absolute-path variant is used |

#### Verification

- **CTest.** 36/36 in all three presets: Debug 23.87 s, Release 7.07 s, ASan 14.99 s with no ASan report.
  The 28 historical entries had identical check counts before and after.
- **Probes.** 0 violations on MSVC O2 after the changes. Before the changes, the violations had been
  reproduced on MSVC and GCC.
- **Multi-rate.** `ffb_multirate` ran 228 runs against an independent reference model.
- **Audits and replay.**
  - source and binary audit: 38 units, 0 failures;
  - the WP03-R captures were replayed through an injected device;
  - redirected CLI 60/60.
- **Supplement.** GCC 15.2 portable runs.

#### Measurements

Not applicable. No performance claim.

#### Safety and authorization

Changes only add rejections or new API. There is no device path and no physical output.

#### Limitations and carried items

- Gated: A01-Y, X-04, X-08 and X-09.
- Open: X-05, X-06, X-07 and X-10.
- There is no independent watchdog.
- Carried: WP03-INPUT-01 and WP03-R-CLUTCH-01.

#### Gate result

FFB-01-AUDIT PASS: offline contracts, independent review. FFB-02 was ready, offline only. G01 PARTIAL.

### FFB-02 — Tier A synthetic solver, virtual plant and oscillation detector (2026-12-13)

#### Objective and scope

Implement the Tier A synthetic solver and close X-08 (normalized budgets) and X-09 (normalized Tier A
output). Then:

- verify multi-rate replay;
- build a virtual plant and run a stability sweep;
- select oscillation-detector thresholds under pre-registration and validate them once on held-out cases;
- inject mock faults;
- measure host performance.

Offline only.

#### Delivered work

- **Tier A solver** (`core/ffb/solver.*`, `schemas/FFB_SOLVER_V1.md`). Inputs:
  - rim angle `θ` (rad) and velocity `ω` (rad/s), read only from the accepted InputFrame (A01);
  - half range `R = TEL-03 / 2`.

  Terms, each independently enabled:

  | Term | Formula | Units and property |
  |---|---|---|
  | Centring | `τ_c = −k·θ` | `k` in 1/rad |
  | Damping | `τ_d = −c·ω` | `c` in s/rad; dissipative: `τ_d·ω = −c·ω² ≤ 0` |
  | Friction | `τ_f = −f·sat(ω/ε)` | `sat` clamps to `[−1, 1]`; continuous through zero; `τ_f·ω ≤ 0` |
  | Soft lock | with `p = |θ| − θ_L` and `s = sign(θ)`: `τ_l = −s·(k_w·p + c_w·min(1, p/p_r)·max(0, s·ω))` for `p > 0` | Outward-only damping that ramps in over `p_r`, continuous at engagement |

  Further properties:
  - when the wall is enabled, `θ_L < R` is required;
  - every term is exactly odd under mirroring in IEEE arithmetic;
  - zeros are written as `+0`;
  - no transcendental function is used.
- **Budgets (X-08).** Each term is clamped to its own budget `b_k ∈ [0, 1]`. The configuration is
  rejected at load unless `((b3 + b4) + b5) + b6 ≤ 1` in binary64. This guarantees that every partial sum
  of the limited terms lies in `[−1, 1]`. Raw, limited, clip amount, flag and budget are recorded for each
  term.
- **Output labels (X-09).** Every Tier A output is `NORMALIZED`, `SYNTHETIC`, confidence `NONE`. `NM` is
  rejected at configuration load and at session creation.
- **Fixture coefficients** (`tests/fixtures/ffb02/solver.cfg`, test values only):
  - `k = 0.5/rad` (budget 0.4);
  - `c = 0.1 s/rad` (budget 0.3);
  - `f = 0.03` with `ε = 0.5 rad/s` (budget 0.1);
  - `θ_L = 2.5 rad`, `k_w = 2/rad`, `c_w = 0.1 s/rad`, `p_r = 0.05 rad` (budget 0.2).

  The coefficients are speed-independent.
- **Virtual plant** (`tests/sim/loop.*`, test tooling only):
  - equation: `J·θ̈ = τ_a + τ_h − b·ω − F_c·sat(ω/ε_p)` with an inelastic end stop;
  - a 1 ms first-order actuator lag toward `G·u(t − D)`;
  - semi-implicit Euler at `h = 100 µs`, checked at 25 µs.

  Producers and consumers ran on one virtual clock:
  - sink at 1 kHz with ±5 % jitter;
  - watchdog at 500 Hz;
  - input at 500 Hz;
  - telemetry at 120 Hz.
- **Oscillation detector** (`core/ffb/detector.*`):
  - half-cycles are tracked with hysteresis in a 16-entry ring;
  - it trips when the last N half-cycles fit the window, every peak reaches the amplitude floor and no peak
    falls below the ratio times its predecessor;
  - a gap of more than 50 ms clears the history;
  - a trip latches and requests zero immediately (fault 32).

  Frozen thresholds: band 0.1 rad/s, amplitude 0.5 rad/s, ratio 0.8, 4 half-cycles, window 400 ms, maximum
  gap 50 ms.
- **Pre-registration.** Test definitions were frozen first. The detector thresholds were frozen second,
  before the single held-out run.

#### Interfaces, data and files

- **Schemas and fixtures:**
  - `schemas/ffb-solver-v1.schema.json` and `schemas/ffb-event-v1.schema.json`, where SessionEvent v1
    records rejected arms;
  - fixtures in `tests/fixtures/ffb02/`.
- **Tests and benchmark:** `tests/unit/ffb_solver.cpp`, `tests/bench/ffb_bench.cpp` and
  `scripts/ffb02_portable.sh`.
- **CTest.** Thirteen groups appended as #37–#49: `ffb02_config`, `ffb02_terms`, `ffb02_budget`,
  `ffb02_session`, `ffb02_multirate`, `ffb02_replay`, `ffb02_convergence`, `ffb02_sweep`,
  `ffb02_definition`, `ffb02_heldout`, `ffb02_faults`, `ffb02_schema`, `ffb02_performance`.
- **Compatibility.** Historical NM mock fixtures and the schema-2 records are unchanged.

#### Defects, findings and corrections

- **K-1, the most important open issue.** With zero damping, the virtual plant grows at about 1–1.5 Hz up to
  the end stop, and the frozen detector does not trip. The registered rule labels these cases
  INCONCLUSIVE, so they are outside the zero-miss claim. This became an FFB-03 entry gate.
- **Deviations after the freeze.** None of them moved a criterion or relabelled a case.
  - D-1: a registered assertion expected `0.7999999999999999` for a budget sum whose correct binary64
    value is `0.7`. The test arithmetic was corrected and all registered groups were rerun.
  - D-2: a registered stall window ended exactly at the end of the scenario. It was extended, with the
    criterion unchanged.
  - D-3: an exploratory group was added after the held-out run. It is not a criterion.

  The failing logs were kept.
- **Other open items:**
  - a dead sink cannot write zero;
  - there is a single caller and no real watchdog;
  - X-04: the v1 bridge does not carry the effective lease;
  - only five divergent cases constrained the threshold choice;
  - the benign hand inputs are synthetic sinusoids.

#### Verification

- **Tier A terms.** `ffb02_terms`: 8,466 checks covering analytic values, mirror oddness, dissipation and
  continuity.
- **Budgets.**
  - A 100,000-sample property test produced 0 aggregate faults.
  - 1,236 checked plant runs produced 0 aggregate faults.
- **Multi-rate replay.**
  - 294 runs: sources at 30/60/120/240 Hz, solver at 250/500/1,000 Hz, with jitter, drops and frozen
    sources;
  - 23 expected faults, 64,813 held sources and 320,819 checks;
  - no lease extension;
  - the golden replay is byte-identical across MSVC Debug, Release and ASan and GCC.
- **Plant convergence.**
  - observed order 1.000, with errors from 3.05e−4 down to 1.91e−5 rad;
  - energy drift within the `2·h·ω_n` bound;
  - 0 numerical artifacts in 404 sweep cases.
- **Stability sweep (192 core cases).** 144 STABLE, 5 UNSTABLE and 43 INCONCLUSIVE.
- **Detector, definition set (214 cases).** The registered rule selected the thresholds with 0 misses and
  0 false trips, at a median latency of 0.80 s.
- **Detector, held-out set (212 cases, run once).**
  - 11/11 divergent cases detected, 0 missed;
  - 0 false trips on 149 STABLE cases, including benign hand input and noise;
  - latency 0.36 s minimum, 0.72 s median, 2.40 s maximum;
  - 52 INCONCLUSIVE cases, 13 of which tripped;
  - GCC 15.2 reproduced identical counts.
- **Mock faults F0–F8.**
  - The sink refuses exactly at `validUntil` while the solver is stalled.
  - Zero is immediate and latched, with no automatic re-arm.
- **Regression.** 49/49 in Debug, Release and ASan. The 36 historical entries kept their order and check
  counts. GCC 15.2: 35/35 twice, with 0 warnings.

#### Measurements

Release host, 200,000 iterations after a 20,000-iteration warm-up. Host processing only; not end-to-end
latency.

| Operation | p50 | p99 | Maximum | Mean |
|---|---:|---:|---:|---:|
| Solver term evaluation | — | — | — | 31.8 ns |
| Detector observe | — | — | — | 20.6 ns |
| Watchdog tick | 0.4 µs | — | — | — |
| Solver step with candidate and session submission | 1.4 µs | 1.5 µs | 218.9 µs | — |

There were 0 allocations after warm-up.

#### Safety and authorization

- Offline only.
- No device, DirectInput output, HID, effect, motor, process or game path exists in any new target. Link
  edges and imports were verified in three builds.
- Simulation results are not gains, caps or safe ranges.

#### Limitations and carried items

- K-1;
- the dead-sink limitation;
- the single-caller schedule;
- X-04;
- the A01 residual;
- performance figures specific to this host;
- the carried items WP03-INPUT-01 and WP03-R-CLUTCH-01.

#### Gate result

FFB-02 PASS against the pre-registered mandatory criteria. Detector coverage is PARTIAL. FFB-03 was ready
for offline mock-only work with entry gates E-1 to E-5. G01 PARTIAL.

### FFB-03 — Mock output pipeline, effective lease, eligibility and watchdog (2026-12-14)

#### Objective and scope

Close the FFB-02 entry gates and integrate a mock-only output pipeline:

- E-1: low-frequency growth;
- E-2: damping floor and output eligibility;
- E-3: end-to-end effective lease;
- E-4: dead-sink backstop;
- E-5: real owner and watchdog threads.

The scope is offline and mock only, with no device backend.

#### Delivered work

- **Growth monitor v1** (`core/ffb/eligibility.hpp`). The monitor:
  - discards the initial partial lobe;
  - needs three complete lobes inside a duration band, giving two growth comparisons;
  - trips on more than 12 % peak growth, which is more than 25.44 % growth of peak squared speed at fixed
    inertia;
  - is not triggered by a constant sine or a single amplitude jump;
  - treats invalid sequences and gaps as latching faults;
  - never receives repeated input.

  The FFB-02 detector and its thresholds are unchanged and still run.
- **Output eligibility v1.** Only the exact FFB-02 solver revision and the session, capability, policy,
  clock and bench-adapter revisions on an allowlist are admitted. Requirements:
  - damping `c = 0.1 s/rad` enabled, with budget 0.3;
  - `|θ| ≤ 0.6 rad`, which keeps the restoring term within 0.3 and the wall inactive;
  - the full signed term must survive unclipped.

  Any clipping, slew, gain change or altered demand inhibits output. Zero damping is excluded.
- **Effective lease.** `L = min(issued + lifetime, last service + timeout, input + 50 ms,
  telemetry + 70 ms, each required lane's sample + field expiry)`. At the sink:
  - reject if `L ≤ t` or `L − t ≤ g`;
  - otherwise `d = q·floor((L − t − g)/q)` with `g = 1 ms` and `q = 100 µs`, rejecting `d = 0`.

  Consumers recheck the absolute `L`. No v1 bridge call occurs on the new path.
- **Effect and actuator model:**
  - lifecycle: created inactive, active, expired or stopped, released;
  - a failure to release is terminal;
  - there is no transport retry loop;
  - stop confirmation requires an observation at or after the request, in the same epoch, with the last
    applied ID and value zero.
- **Threads.**
  - A producer owns the pipeline, session, solver and monitors.
  - An output owner is the only dispatcher.
  - An actuator thread owns the effect store.
  - A watchdog reads an atomic heartbeat deadline and can irreversibly close admission.
  - SPSC rings of capacity 8 connect the threads: no wait on full, no overwrite.
  - A compare-and-swap gate orders commit against stop.
  - A bounded 512-record history closes on overflow.
- **Integrated pipeline** (`core/ffb/pipeline.*`, `core/ffb/output.*`): accepted input and bench
  telemetry, Tier A candidate, session submission, monitors and eligibility, sealed publication, owner,
  timed transport and virtual actuator.

#### Interfaces, data and files

- New schema: `schemas/ffb-output-v1.schema.json`.
- New sources: `core/ffb/eligibility.hpp`, `output.*` and `pipeline.*`.
- New tests: `tests/ffb03/*` and `scripts/ffb03_images.py`.
- Eight CTest groups appended as #50–#57: `ffb03_development`, `ffb03_held`, `ffb03_matrix`,
  `ffb03_oracle`, `ffb03_threads`, `ffb03_replay03`, `ffb03_pipeline`, `ffb03_schema`.
- Compatibility: the 49 earlier groups keep their order and check counts. The legacy v1 bridge is
  unchanged.

#### Defects, findings and corrections

Findings register 03-01 to 03-11, from `FFB-03/02`:

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| 03-01 | High | The raw API accepted negative damping | Raw validation added |
| 03-02 | High | A precondition was not enforced before evaluation | Entry rejects |
| 03-03 | Medium | A spurious reversal trip | Invalid construction latches |
| 03-04 | High | The legacy detector was quiet on all six K-1 cases | Speed inhibit plus exclusion of `c = 0` |
| 03-05 | High | The last command was held on a dead sink | New independent expiry |
| 03-06 | Critical | A stuck actuator stays nonzero | Uncovered; re-arm is blocked |
| 03-07 | High | X-04: only the nominal lifetime reached the v1 bridge | Isolated to the legacy path |
| 03-08 | Medium | Legacy residuals X-05, X-07, X-10 and A01 | Owner review before new revisions |
| 03-09 | High | Zero applications in the first 1 kHz owner runs | Handoff redesigned and rerun |
| 03-10 | Medium | Enum and counter shift or wrap risk | Guards plus capped output IDs |
| 03-11 | Medium | The legacy line queued a value without expiry | The new transport carries the full packet |

Preserved failures:

- **C03.** The first owner design used sleep polling and one slot. It closed before any application at
  1 kHz (exit 8). It was replaced by C2, which passed with the criterion unchanged.
- **D03.** A compilation failure caused by an ambiguous lifecycle; corrected as D2.
- **Release stress.** A later 1 kHz Release stress trial closed early after 38 applications.

#### Verification

- **Pre-change baseline:** 49/49 in all three presets. Debug 69.46 s, Release 15.23 s, ASan 37.93 s.
- **Post-change:** 57/57 in all three presets. Debug 75.32 s, Release 37.18 s, ASan 56.35 s. All 43
  reported historical check counts matched.
- **E-1** (software and simulation):
  - development set 24/24 detected, 0/168 benign false alarms;
  - held-out set 36/36 detected, 0/252 benign false alarms;
  - detection after analytic onset: 0.738349440 s minimum, 1.3816049455 s median, 2.324 s maximum;
  - smallest budget slack 1.176 s;
  - the six K-1 cases were inhibited by the speed guard, a conservative exclusion rather than a causal
    detection. The minimum sampled margin was 7.140187 ms.
- **E-2:** 3 of 72 simulated configurations qualify. The other 69 are excluded, including three that were
  unstable at both step sizes.
- **E-3:** two 10,000-case oracles (lease reference and source-age replay).
- **E-4:** dead transport, failed stop and halted producer all expired independently. The stuck actuator
  is explicitly outside the guarantee.
- **E-5:** independent threads were checked for closure under contention and measured stalls.
- **GCC 15.2:** O2 and ASan+UBSan passed the oracle, threads, numeric, pipeline and replay groups. GCC TSan
  passed the concurrent groups without a report. TSan exercises interleavings; it does not prove freedom
  from races.

#### Measurements

Host timings, mock software. Producer and source clocks were scheduled on the producer thread.

- **Integrated Release runs in the development tree.** Two runs of 100 calls each at nominal 250, 500 and
  1,000 Hz:
  - 600 commands accepted, 595 applied;
  - producer wake-ups at least one period late: 0/200, 3/200 and 70/200;
  - worst wake lag 2.4064 ms;
  - issue-to-application p99 52.1–111 µs, maximum 213.1 µs;
  - largest stop-to-observation 3.2258 ms.
- **Final archive verification, Release:**
  - 593 of 600 applied, with 69 late wake-ups;
  - Debug and ASan: 594 of 600 applied, with 68 and 64 late wake-ups;
  - pending commands at shutdown were discarded and never applied later.
- **Live expiry observations relative to the virtual cutoff:**
  - dead transport: 574.7 µs late;
  - failed stop: 966.0 µs late;
  - solver and watchdog halted together: 460.9 µs late.
- No ordinary heap allocations were observed in the measured schedules. The allocator hook does not cover
  every OS mechanism.

#### Safety and authorization

Offline mock only. No device backend, effect creation or output call exists. FFB-04 is not authorized. No
fixture value is a hardware limit.

#### Limitations and carried items

- **Not covered:**
  - a stuck actuator (uncovered failure);
  - host scheduling availability at 1 kHz;
  - arbitrary motion outside the registered synthetic family;
  - telling a person from self-oscillation;
  - real finite effect duration;
  - crash and power-loss containment.
- **Carried open:** WP03-INPUT-01, WP03-R-CLUTCH-01, A01, X-05, X-07 and X-10.
- **X-04** is isolated on the new path only; the legacy bridge is unchanged.

#### Gate result

PASS for the registered offline mock scope:

| Gate | Result |
|---|---|
| E-1 | PASS, restricted |
| E-2 | PASS, restricted |
| E-3 | PASS, mock |
| E-4 | PASS under enforceable expiry |
| E-5 | PASS against registered criteria after the C2 correction |
| Integrated pipeline | PASS, mock |
| Regression | PASS |
| Isolation | PASS, offline |

This is not an availability guarantee and not a physical safety verdict. G01 PARTIAL, calibration
INVALID, polarity UNKNOWN, physical output PROHIBITED, game integration BLOCKED, FFB-04 not authorized.

### PUB-01 — Public release engineering, local preparation (2026-12-14)

#### Objective and scope

Prepare a professional public projection of the FFB-03 baseline:

- documentation, offline CI, provenance and license inventory;
- privacy and secret audits;
- clean builds and a verified candidate archive.

Stop at the owner checkpoint. Select no license and perform no remote action.

#### Delivered work

- **Baseline verification.** The FFB-03 archive was verified by digest, CRC and member hashes (308 of 308,
  114 sources). The live tree was compared with the archive, and the held-out detector statistics were
  recomputed from the CSV.
- **Public projection of 118 files:**
  - 83 files byte-identical to the archive;
  - 1 individually approved file;
  - 3 files changed for publication: `CMakeLists.txt` and two schema documents;
  - 31 new files.

  Private reports, logs, captures, profiles, local state and private-data scripts were excluded.
- **Version.** `VERSION` and a CMake version derivation with a validation check.
- **Build wrapper and checks.**
  - `scripts/public/build.ps1` finds Visual Studio through `vswhere`, imports the developer environment per
    process and runs `ctest -V --no-tests=error`. Its exit code equals the number of failed presets.
  - `check_version.py`, `check_public_tree.py` and `source_guard.py`.
- **CI.** CI workflows were added and checked for YAML validity, pinned actions, read-only permissions and
  no untrusted interpolation.
- **Candidates.** Candidate r1 was superseded by candidate r2. Each has a detached checksum and a
  provenance manifest.

#### Interfaces, data and files

- New public files: all top-level documents, `docs/`, `.github/`, `scripts/public/`, `VERSION`,
  `.gitattributes` and `.gitignore`.
- `CMakeLists.txt` reads `VERSION` and fails configuration on an invalid SemVer string.
- No code, test or fixture change.

#### Defects, findings and corrections

- **PUB-F01.** The historical `scripts/audit.py` fails on the FFB-03 sources: it flags 17 lines containing
  the identifier `start`. The historical script and the core code were left unchanged.
  `scripts/public/source_guard.py` applies the same rules with a narrow exception, and adds checks of
  DirectInput header ownership and of the allowed call set. Three negative controls fail as intended:
  member call, uppercase `Start`, and a DirectInput reference.
- **PUB-F02.** In one run of candidate r1, the ASan `adapter` group (an injected device double, no device
  access) stalled at process start:
  - one thread;
  - about 0.05 s of kernel CPU and no user CPU.

  The run was terminated and recorded as a failure. Across PUB-01 there was 1 stall in 99 ASan executions.
  Cause unknown. Candidate r2 applies a 600 s default test timeout, so a stall fails instead of waiting.
- **PUB-F03.** The last line of `tests/ffb03/portable.sh` ends with CR. This was tested as benign in bash 5.
- **Tooling corrections before candidate r1.**
  - The wrapper's log function wrote to the success stream and would have corrupted returned exit codes.
    It now writes to the host stream.
  - The first staging CTest run lacked verbose output, so check counts could not be compared. Verbose
    output is now enabled.

#### Verification

- Staging build: 57/57 in all three presets.
- Candidate r1, run 1: Debug and Release 57/57. ASan failed (PUB-F02).
- Candidate r1, run 2: 57/57 in all three presets, plus an image audit.
- Candidate r2 from a fresh extraction: 57/57 in all three presets, image audit PASS and 43 of 43 historical
  check counts matched.
- GCC 15.2 supplements: PASS.
- Privacy scan of the r2 extraction: 0 private-token hits.
- A Git simulation in a temporary repository showed 118 files to add, 0 ignored, and no byte conversion
  even with `core.autocrlf=true`.

#### Measurements

Candidate r2 CTest wall times: Debug 59.02 s, Release 17.81 s, ASan 34.33 s. Host-specific.

#### Safety and authorization

- No hardware enumeration, device access or game access.
- Only mock CLI modes were run.
- No remote mutation, commit, tag or release.

#### Limitations and carried items

- The license was pending; PUB-01-PUBLISH resolved it.
- Remote CI was not run.
- The full textual similarity comparison against the REF-01 reference was not run.

#### Gate result

Ready for owner review, not published:

| Gate | Status |
|---|---|
| Baseline | PASS |
| Rights | Blocked pending owner |
| Privacy | PASS |
| Documentation | PASS |
| Builds | PASS |
| CI | PASS in local review; remote not run |
| Git authorization | Pending |
| Publication | Not run |

### PUB-01-PUBLISH — License adoption, engineering changelog and publication (started 2026-12-14)

#### Objective and scope

Finish the publication that PUB-01 prepared:

- adopt the license the owner selected;
- replace the short milestone table with this engineering changelog and make that changelog a permanent
  requirement;
- close the findings of an independent review;
- build and verify a final candidate;
- publish only with explicit owner approval at each checkpoint.

The work does not touch hardware, the game or FFB-04.

#### Delivered work

- **License.** The owner selected the GNU General Public License version 3 as `GPL-3.0-only`, version 3
  only, with no "or later" grant. The unmodified license text was obtained from the GNU project and its
  digest was recorded. License statements were made consistent across the README, CONTRIBUTING,
  PROVENANCE, the release process and the project status.
- **Changelog.** This changelog: a release entry with the mandatory engineering sections, and one detailed
  entry per milestone with the same nine subsections.
- **Changelog policy.** The changelog policy was added to `docs/RELEASE_PROCESS.md`,
  `docs/DEVELOPMENT_WORKFLOW.md`, `CONTRIBUTING.md` and the pull request template. The release-entry
  template is in `docs/CHANGELOG_ENTRY_TEMPLATE.md`.
- **Changelog validation.** `scripts/public/check_changelog.py` checks the structure of this file, and
  `scripts/public/test_check_changelog.py` tests it. Both run in the offline CI job.
- **Documentation corrections.**
  - PUB-F02 counts are reconciled from the execution logs, and PUB-F02 is added to
    `docs/PROJECT_STATUS.json`.
  - README statements about the CLI were checked against the actual option parser.
  - The repository spelling now matches the existing repository.
- **Stricter checks.**
  - `check_version.py` now requires the exact GPL v3 text and a consistent SPDX identifier.
  - `check_public_tree.py` rejects unresolved placeholders.

#### Interfaces, data and files

No code, schema, CLI or test registration changed. The new files are `LICENSE`,
`docs/CHANGELOG_ENTRY_TEMPLATE.md`, `scripts/public/check_changelog.py` and
`scripts/public/test_check_changelog.py`. The documentation and checks listed above changed.
Compatibility: no effect on builds or tests.

#### Defects, findings and corrections

- **PUB-F02.** The public documents gave two different denominators. The logs show 99 MSVC ASan executions
  of `adapter` during PUB-01, with 1 stall:
  - four full-suite ASan runs, one of which stalled;
  - 95 stress repeats: 40 sequential, 40 four-way parallel and 15 CTest repeats.

  The finding stays open.
- **Historical summary table.** The earlier table recorded the P01-WP01 test count as "not recorded" and
  dated P01-WP03-R to 2026-12-12. The record shows 8 groups and 2026-12-13.

#### Verification

- Checked when this entry was written:
  - baseline archive and candidate r2: digests, CRC, manifest and 118-file allowlist;
  - GPL text: digest;
  - the target repository: exists, public and empty (read-only queries).
- The local results for the final candidate were produced after this file was frozen. They are recorded
  in the release notes and the private publication record.

#### Measurements

Not applicable. No runtime code changed.

#### Safety and authorization

- Each publication step needs its own explicit owner approval: commit, push, tag and release.
- No hardware enumeration, device access, game access or FFB-04 work.

#### Limitations and carried items

- Hosted CI, commit, tag and release had not happened when this entry was written. Their outcomes are
  recorded where they are observed, outside the tagged tree.
- AI-assisted authorship and the possible confusion of the project name with an unrelated game engine were
  acknowledged as owner risks. No trademark clearance is claimed.

#### Gate result

In progress when this entry was written. Each publication gate is assessed separately: rights, privacy,
documentation, changelog, local builds, approved bytes, Git authorization, public commit, hosted CI, tag
and release.

[Unreleased]: https://github.com/LiranOG/Rage-Dynamics/compare/v0.5.0-alpha...HEAD
[0.5.0-alpha]: https://github.com/LiranOG/Rage-Dynamics/compare/v0.4.0-alpha...v0.5.0-alpha
[0.4.0-alpha]: https://github.com/LiranOG/Rage-Dynamics/releases/tag/v0.4.0-alpha
