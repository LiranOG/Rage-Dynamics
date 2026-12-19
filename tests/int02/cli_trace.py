# SPDX-License-Identifier: GPL-3.0-only
"""INT-02 standalone CLI and machine-readable acceptance trace verification.
Pure Python standard library only (no native module loaders).
Usage: python -I -B tests/int02/cli_trace.py <path-to-rd_int02_host>
"""
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path

if not __debug__:
    raise RuntimeError("assertions required")


def run_cli(exe: Path, *args: str):
    p = subprocess.run([str(exe), *args], capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout, p.stderr


def check_diagnostics(doc, rc, hz, duration_ms, clock, complete):
    count = 0

    def require(condition, field):
        nonlocal count
        count += 1
        if not condition:
            raise AssertionError(f"diagnostics {clock} {field}: rc={rc} {doc}")

    def nonnegative_number(value):
        return type(value) in (int, float) and math.isfinite(value) and value >= 0

    require(doc["mode"] == "measured_host_diagnostics" and doc["clock"] == clock, "mode/clock")
    require(doc["host_availability_only"] is True and doc["physical_force_claimed"] is False
            and doc["hard_realtime_claimed"] is False, "claim scope")
    require(type(doc["precise_wait_available"]) is bool, "wait availability")
    require(doc["complete"] is complete and (rc == 0 if complete else rc == 6), "completion/exit")
    require(doc["outcome"] == ("complete" if complete else "aborted"), "structured outcome")
    require(doc["requested_compute_hz"] == hz and doc["requested_duration_ms"] == duration_ms, "request")
    requested_ticks = (hz * duration_ms + 999) // 1000
    require(doc["requested_compute_ticks"] == requested_ticks, "requested ticks")
    done, observed = doc["completed_compute_ticks"], doc["observed_compute_ticks"]
    skipped, remaining = doc["skipped_schedule_slots"], doc["unobserved_schedule_slots"]
    misses = doc["slot_deadline_misses"]
    require(all(type(n) is int for n in (done, observed, skipped, remaining, misses)), "integral counters")
    require(0 <= done <= observed <= requested_ticks, "observed/completed count")
    require(0 <= misses <= observed, "deadline miss count")
    require(0 <= skipped <= requested_ticks and 0 <= remaining <= requested_ticks
            and observed + skipped + remaining == requested_ticks, "slot accounting")
    window = doc["observed_window_ns"]
    require(type(window) is int and 0 < window <= (duration_ms + 1000) * 1_000_000, "window bound")
    require(math.isclose(doc["observed_wall_ms"], window / 1e6, abs_tol=.001), "wall/window consistency")
    require(math.isclose(doc["observed_compute_hz"], observed * 1e9 / window, abs_tol=.001), "rate consistency")
    for key in ("observed_wall_ms", "observed_compute_hz", "process_cpu_ms", "process_cpu_pct_single_core"):
        require(nonnegative_number(doc[key]), key)
    for key in ("step_compute_us", "wake_lateness_us"):
        stats = doc[key]
        ordered = [stats[k] for k in ("min", "p50", "p95", "p99", "max")]
        require(all(nonnegative_number(v) for v in (*ordered, stats["mean"])), key + " finite")
        require(ordered == sorted(ordered) and ordered[0] <= stats["mean"] <= ordered[-1], key + " bounds")
    for name, cap in (("input", 32), ("telemetry", 16), ("sink", 8)):
        depth = doc["queues"][f"max_{name}_depth"]
        require(type(depth) is int and 0 <= depth <= cap, name + " queue bound")
    require(doc["counters"]["sink_applied"] == done and
            0 <= doc["counters"]["sink_nonzero_applied"] <= done, "inert sink accounting")
    require(doc["shutdown"]["clean"] is True and doc["shutdown"]["pending_sink_commands"] == 0
            and doc["final_status"] == "hostStopped", "shutdown")
    failure = doc["failure"]
    if complete:
        require(done == observed == requested_ticks and window >= duration_ms * 1_000_000, "complete window")
        require(failure == {"stage": "none", "reason": "none", "status": "ok", "fault": "none", "tick": 0},
                "complete failure fields")
    else:
        require(failure["reason"] != "none" and failure["stage"] != "none", "aborted first failure")
        require(0 <= failure["tick"] <= observed, "failure tick")
    return count


def diagnostics(exe, virtual_only):
    checks = 0
    modes = [("uniform", 250, True), ("uniform", 500, True), ("uniform", 1000, True),
             ("jitter", 1000, True), ("legacy-jitter", 1000, False), ("overrun", 1000, False)]
    if not virtual_only:
        modes.append(("measured", 500, True))  # Preserve the original group's 500 Hz / 120 ms invocation.
    for pattern, hz, complete in modes:
        clock = "steady" if pattern == "measured" else "virtual"
        args = ["--measured"] if pattern == "measured" else ["--diagnostics-replay", pattern]
        rc, out, err = run_cli(exe, *args, "--compute-hz", str(hz), "--duration-ms", "120")
        print(f"diagnostics {pattern} {hz} Hz exit={rc}", flush=True)
        doc = json.loads(out)
        print(json.dumps(doc, sort_keys=True), flush=True)
        checks += check_diagnostics(doc, rc, hz, 120, clock, complete)
        if pattern == "jitter":
            assert doc["wake_lateness_us"]["max"] == 500
            checks += 1
        if pattern == "legacy-jitter":
            assert doc["failure"] == {"stage": "step", "reason": "effectiveCheckRejected",
                                      "status": "effectiveCheckRejected", "fault": "configuration", "tick": 3}
            assert doc["observed_compute_ticks"] == 3 and doc["completed_compute_ticks"] == 2
            assert doc["observed_window_ns"] == 2_030_000 and doc["wake_lateness_us"]["max"] == 500
            assert doc["pre_shutdown_status"] == "effectiveCheckRejected"
            checks += 4
            # Recreate the old false success: short run, clean shutdown and exit zero.
            fake = json.loads(out)
            fake.update(complete=True, outcome="complete",
                        failure={"stage": "none", "reason": "none", "status": "ok", "fault": "none", "tick": 0})
            try:
                check_diagnostics(fake, 0, hz, 120, clock, True)
            except AssertionError as exc:
                assert "complete window" in str(exc)
                checks += 1
            else:
                raise AssertionError("short-run false success was accepted")
        if pattern == "overrun":
            assert doc["failure"] == {"stage": "step", "reason": "leaseExpired", "status": "leaseExpired",
                                      "fault": "expired", "tick": 2}
            assert doc["skipped_schedule_slots"] == 32 and doc["completed_compute_ticks"] == 1
            checks += 2
        if err:
            print(err, end="", flush=True)

    print(f"int02_diagnostics PASS checks={checks}")
    return 0


def main() -> int:
    if len(sys.argv) == 3 and sys.argv[2] in ("--diagnostics", "--virtual-diagnostics"):
        return diagnostics(Path(sys.argv[1]).resolve(), sys.argv[2] == "--virtual-diagnostics")
    if len(sys.argv) != 2:
        raise SystemExit("usage: cli_trace.py <rd_int02_host>")
    exe = Path(sys.argv[1]).resolve()
    checks = 0

    def expect(cond: bool, msg: str):
        nonlocal checks
        checks += 1
        if not cond:
            raise AssertionError(msg)

    # 1. Negative CLI flags (live/hardware/process/unbounded) must be refused with exit code 2.
    for bad_args in (
        ("--live",),
        ("--device", "0"),
        ("--attach-process", "1234"),
        ("--compute-hz", "125"),
        ("--steps", "0"),
        ("--steps", "99999"),
        ("--duration-ms", "5"),
        ("--scenario", "unknown_mode"),
    ):
        rc, out, err = run_cli(exe, *bad_args)
        expect(rc == 2, f"expected rc=2 for {bad_args}, got rc={rc}: {out} {err}")

    # 2. Dry-run verification across all three qualified ModelV1 compute rates (250, 500, 1000 Hz).
    for hz in ("250", "500", "1000"):
        rc, out, err = run_cli(exe, "--dry-run", "--compute-hz", hz)
        expect(rc == 0, f"dry-run failed for {hz} Hz: {err}")
        doc = json.loads(out)
        expect(doc["mode"] == "dry_run" and doc["offline_only"] is True, "dry-run metadata")
        expect(doc["physical_force_claimed"] is False and doc["eligible"] is True, "dry-run eligibility")

    # 3. Default finite demo run + JSON trace output file covering all 5 contract-derived scenarios.
    with tempfile.TemporaryDirectory() as tmp:
        trace_path = Path(tmp) / "int02_trace.json"
        rc, out, err = run_cli(exe, "--json", str(trace_path))
        expect(rc == 0, f"default demo failed rc={rc}: {err}\n{out}")
        expect(trace_path.is_file(), "json trace file not written")
        file_text = trace_path.read_text(encoding="utf-8")
        expect(file_text == out, "stdout and --json file content differ")

        doc = json.loads(file_text)
        expect(doc["package"] == "INT-02" and doc["offline_only"] is True, "header fields")
        expect(doc["domain"] == "NORMALIZED_SYNTHETIC" and doc["physical_force_claimed"] is False, "domain safety")
        expect(doc["all_passed"] is True, "all_passed false")

        by_name = {s["name"]: s for s in doc["scenarios"]}
        expect(
            set(by_name) == {"nominal", "lease-expiry", "denial-recovery", "stalled-shutdown", "solver-comparison"},
            f"unexpected scenario set: {set(by_name)}",
        )
        for name, sc in by_name.items():
            expect(sc["passed"] is True, f"scenario {name} did not pass: {sc}")

        # Scenario 1: fresh authorized session, nontrivial mock command, distinct source/solver/sink counters.
        s1 = by_name["nominal"]
        c1 = s1["counters"]
        expect(c1["inputs_accepted"] == 101 and c1["telemetry_accepted"] == 25, f"s1 source counts: {c1}")
        expect(c1["solver_evaluations"] == 50 and c1["sink_applied"] == 50, f"s1 solver/sink counts: {c1}")
        expect(c1["inputs_accepted"] != c1["solver_evaluations"], "s1 distinct source vs solver counter")
        expect(c1["sink_nonzero_applied"] > 0 and c1["sink_rejected"] == 0, f"s1 sink activity: {c1}")
        expect(s1["min_applied_normalized"] < -0.10, f"s1 nontrivial command: {s1}")

        # Scenario 2: expired/invalidated lease with command already queued rejects with recorded reason.
        s2 = by_name["lease-expiry"]
        c2 = s2["counters"]
        expect(c2["sink_rejected"] >= 2 and c2["sink_rejected_lease_expired"] >= 1, f"s2 expiry reject: {c2}")
        expect(c2["sink_rejected_invalidated"] >= 1, f"s2 invalidation reject: {c2}")
        expect(s2["recorded_reject_reason"] == "rejectedLeaseExpired", f"s2 reason: {s2}")
        expect(abs(s2["rejected_attempted_demand"]) > 0.05, f"s2 attempted demand recorded: {s2}")

        # Scenario 3: denial policy + no implicit re-arm + explicit fresh epoch recovery.
        s3 = by_name["denial-recovery"]
        c3 = s3["counters"]
        expect(c3["telemetry_denied"] >= 1 and c3["grants_rejected"] >= 1, f"s3 denial/recovery: {c3}")
        expect(c3["grants_accepted"] >= 2 and s3["final_phase"] == "active", f"s3 fresh recovery: {s3}")

        # Scenario 4: stalled telemetry, ordered shutdown and one post-stop input refusal.
        s4 = by_name["stalled-shutdown"]
        c4 = s4["counters"]
        expect(s4["final_phase"] == "stopped" and c4["sink_rejected_after_stop"] >= 1, f"s4 stop: {s4}")
        expect(c4["input_queue_refused"] == 1, "s4 single input refusal after shutdown")

        # Scenario 5: two distinct valid trajectories exercising TierASolver meaningfully.
        s5 = by_name["solver-comparison"]
        expect(s5["min_applied_normalized"] < -0.20 and s5["max_applied_normalized"] <= 0.0, f"s5 primary: {s5}")
        expect(
            s5["comparison_secondary_max"] > 0.10 and s5["comparison_secondary_min"] < -0.05,
            f"s5 secondary opposition: {s5}",
        )

    print(f"int02_cli PASS checks={checks}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
