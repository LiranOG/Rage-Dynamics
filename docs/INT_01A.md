# INT-01A offline bridge

Part of `0.5.0-alpha`, GPL-3.0-only. Synthetic normalized input and synthetic telemetry. Uncalibrated. No native game interface, external service, hardware path or motor effects. ABI details and independent vectors are in [RDB1](../schemas/RDB1.md).

From the source root in x64 VS 2022 Developer Command Prompt with Ninja, CMake and Python 3.11 available, use a fresh output directory.

    cmake --preset release -B out/review-release
    cmake --build out/review-release -j 4
    python tests/int01/isolation.py out/review-release
    python scripts/ffb03_images.py out/review-release
    ctest --test-dir out/review-release -j 1 --no-tests=error --output-on-failure
    out\review-release\rd_bridge_host.exe --replay

Both audits read files only and must pass before CTest or the host runs anything. The image audit inspects imports, symbols and the Ninja graph of every listed target and builds its own empty ASan control program.

For Debug and ASan repeat with debug and asan preset names in fresh directories, in the same order. Ensure the matching compiler runtime directory is on PATH. The optional benchmark runs separately with no other performance test or physical session. It runs three Release trials each with and without a yielding CPU worker. `rd_bridge_ipc.exe --deadline-benchmark 100` is a separate observation of logical outcome and wall time for 5 ms budgets. It is not an acceptance test and gives no hard bound.

    out\review-release\rd_bridge_ipc.exe --benchmark
    python tests/int01/golden.py

For supplementary Linux tests from the source root run bash tests/int01/portable.sh bridge-local. It runs the seven INT-01A groups plus budget, denial, storage and vectors. This needs a working GCC C++20 ASan, UBSan and TSan toolchain and python3. The Windows child process is excluded there.

INT-01A-R2 rebases these groups onto FFB-04 T0-R1: groups 1–65 are inherited, 66–76 are INT-01A and 77–82 are INT-01A-R1. `python tests/int01/isolation.py` also audits every source compiled into the four bridge targets and the Python test tools before anything runs.

| Groups | Scope |
|---|---|
| 66–67 int01_input, int01_actions | Independent axes, codec errors, ordered edges, loss latch |
| 68–69 int01_fields, int01_tiers | All 49 fields, masks, identity, units and tier negatives |
| 70–72 int01_rates, int01_expiry, int01_threads | Replay, no lease revival and bounded FIFO |
| 73–75 int01_golden, int01_inert, int01_replay | Independent Python vectors, inert default and synthetic host |
| 76 int01_ipc | Win32 child, mapping faults, writer exit and timeout. No external endpoint |
| 77–78 int01_budget, int01_denial | R1: deadline arithmetic; wire validity separated from eligibility, exact denial reasons, no lease renewal |
| 79 int01_vectors | R1: denial and edge frames rebuilt independently from RDB1.md in Python |
| 80 int01_storage | R1: one off-stack storage block, injected allocation failure, no steady-state allocation, default stack |
| 81 int01_channel | R1: one deadline per receive, cancellation, writer faults, owned-child cleanup, handle counts. R2: late readiness, lock and arrival placed deterministically with a scripted counter |
| 82 int01_registration | R1: ordered registration, direct include, unregistered source and guard negative controls |

The reference FIFO uses exclusive try-lock. Busy requires preserving the row or declaring loss. Full closes the stream. The process test uses an anonymous pagefile mapping, restricted inherited handles, a kernel mutex and single outstanding publication with ready/ack events. No concurrent payload access or shared C++ atomic object. Abandonment rejects the mapping. No untrusted parties. This tests two local roles and gives no cross-machine or hard real-time guarantee. INT-01A-R1: the FIFO obtains one storage block at construction, off the call stack, and never allocates in push or pop; a refused allocation leaves it permanently lost. Each receive has one absolute deadline for readiness, lock and copy, expiring at equality, re-checked after every wake; a late, partial or rejected payload is zeroed and never accepted. Children run in a private kill-on-close job, and teardown stops only that child, bounded and idempotent.

Logical clock 1 is synthetic. No clock conversion. Replay uses the frozen eligibility check, a 500 Hz source and 120 Hz telemetry with a 250, 500 or 1000 Hz solver declaration. Additional cadence sweeps are diagnostics only. Repeated data must be explicit Hold. An invalid stream latches off. Only a new explicitly authorized session may establish another baseline. No implicit rearm, torque output or G4 implementation. INT-01A-R1: the telemetry decoder checks wire validity only and represents valid denial states. eligibility() and the replay lifecycle gate refuse TEL-45 focused false, TEL-44 paused true, TEL-43 player false and TEL-48 unsupported with their exact reasons, whatever the context, and never renew a lease from them.

The ipc benchmark wake stage uses `std::this_thread::sleep_for(1 ms)` as a deliberately coarse diagnostic of host wake-up lateness. It is not a scheduler and must not pace a deadline-critical loop. Its observations are not comparable with the PUB-F04 high-resolution waitable timer.

Physical gates remain closed. The unresolved availability, calibration, ownership and stuck-output findings are unchanged.
