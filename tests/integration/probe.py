"""Black-box tests. Every successful device command must explicitly use the mock."""
import json
import math
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()
if not __debug__:
    raise RuntimeError("assertions must be enabled")


def run(*args, code=0):
    cmd = [str(exe), *map(str, args)]
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    print(subprocess.list2cmdline(cmd), "exit", result.returncode, result.stderr.strip())
    assert result.returncode == code, result.stderr
    if code == 0 and "--out" not in args:
        assert result.stdout.strip(), (cmd, "empty stdout")
    return result.stdout


def validate(text):
    rows = [json.loads(line) for line in text.splitlines()]
    assert len(rows) == 131 and all(r["v"] == 1 for r in rows)
    header, *samples, close, summary = rows
    assert header["event"] == "opened" and header["device"]["backend"] == "mock"
    assert header["profile"]["steer"] == 2
    assert close["event"] == "closed" and close["status"]["code"] == "ok"
    assert not close["interrupted"] and summary["event"] == "summary"
    assert summary["samples"] == summary["attempts"] == 128
    assert summary["failed_reads"] == summary["invalid_inputs"] == 0
    assert summary["duplicates"] == 1 and summary["changes"] == 126
    assert summary["usb_rate_hz"] is None and summary["end_to_end_ns"] is None
    assert summary["log_batch_ns"] >= 0 and summary["missed_deadlines"] == 0
    assert summary["warmup_pending_reads"] == 0 and summary["warmup_ns"] == 0  # mock has no DEF-01 warm-up
    for n, s in enumerate(samples):
        assert s["event"] == "sample" and s["state"] == "ACTIVE" and s["seq"] == n + 1
        assert s["device_ref"] == header["device"]["device_ref"] and s["status"]["code"] == "ok"
        assert s["duplicate"] == (n == 1)
        assert s["input"]["steering_rad"] is None and -1 <= s["input"]["steering"] <= 1
        assert s["input"]["left"] == (n == 10) and s["input"]["right"] == (n == 11)
        assert 0 <= s["input"]["brake"] <= 1 and 0 <= s["input"]["accelerator"] <= 1
        assert s["pov"]["0"] == (9000 if n == 12 else 4294967295)
        if n:
            assert s["ts_ns"] - samples[n-1]["ts_ns"] == 1000000 + n % 4 * 50000
    assert samples[2]["input"]["steering"] == -1 and samples[62]["input"]["steering"] == 1
    for name, field in [("read","read_ns"), ("normalize","normalize_ns"), ("process","process_ns"),
                        ("buffer","buffer_ns"), ("poll_interval","host_start_ns"), ("change_interval","ts_ns")]:
        values = [s[field] for s in samples]
        if name == "change_interval":
            values = values[2:]
        if name.endswith("_interval"):
            values = [b-a for a, b in zip(values, values[1:])]
        values.sort()
        stats = summary["timing_ns"][name]
        assert stats["count"] == len(values) and 0 <= stats["min"] == values[0] and stats["max"] == values[-1]
        assert math.isclose(stats["mean"], statistics.mean(values))
        assert math.isclose(stats["jitter"], statistics.pstdev(values), abs_tol=1e-7)
        for rank in [50,95,99]:
            assert stats[f"p{rank}"] == values[math.ceil(rank*len(values)/100)-1]
    print("validated JSONL, controls, ordering and six statistical series", summary)


if len(sys.argv) == 3:
    validate(Path(sys.argv[2]).read_text(encoding="utf8"))
else:
    assert "--supervised" in run() and "input only" in run("--help")
    run("--record", code=2)
    run("--record", "--device", "no-confirmation", code=2)
    run("--calibrate", "--device", "no-confirmation", "--profile", "x.rdp1", code=2)
    run("--mock", "--ms", "90000", code=2)
    run("--mock", "--device", "unknown", code=2)
    run("--mock", "--list", "--record", code=2)
    devices = json.loads(run("--mock", "--list"))
    assert devices == json.loads(run("--mock", "--capabilities"))
    d, = devices["devices"]
    assert d["counts"] == {"axes":4, "buttons":3, "povs":1}
    assert d["mapping_complete"] and len(d["objects"]) == 8 and d["vid"] is None
    assert d["ff_verified"] is False and d["advertised_ff"] is False
    validate(run("--mock"))
    fault = [json.loads(row) for row in run("--mock", "--disconnect", code=3).splitlines()]
    assert fault[-3]["event"] == "disconnect" and "axes" not in fault[-3] and "input" not in fault[-3]
    assert fault[-2]["event"] == "closed" and fault[-1]["failed_reads"] == 1 and fault[-1]["samples"] == 5
    with tempfile.TemporaryDirectory(dir=".") as tmp:
        profile = Path(tmp)/"test.rdp1"
        log = Path(tmp)/"test.jsonl"
        assert json.loads(run("--mock","--calibrate","--profile",profile))["saved"]
        run("--mock","--record","--profile",profile,"--out",log)
        run("--mock","--out",log,code=2)
        validate(log.read_text(encoding="utf8"))
        profile.write_text(profile.read_text().replace("RD_PROFILE 1", "RD_PROFILE 2"))
        run("--mock","--record","--profile",profile,code=2)
    print("CLI assertions passed")
