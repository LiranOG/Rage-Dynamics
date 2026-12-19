# SPDX-License-Identifier: GPL-3.0-only
"""INT-01A-R1 AUD-02 registration and source-guard regression. Run by CTest from the source root.

1. The configured build registers exactly the expected groups in order: 65 inherited (INT-01A-R2 rebase
   onto FFB-04 T0-R1), 11 INT-01A, 6 R1; 82 in all.
2. CMakeLists.txt includes tests/int01/targets.cmake directly, once. No project-include injection remains.
3. Every source in the INT-01A scopes is registered, included or a documented tool.
4. Negative controls on a temporary copy: the source guard rejects a DirectInput reference in each INT-01A
   scope and a forbidden token in a test, the private guard rejects an unreviewed CMakeLists.txt, the scan
   rejects an unregistered source and the text check rejects a dropped group.
Usage: python -I -B tests/int01/registration.py <build directory>
"""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

if not __debug__:
    raise RuntimeError("assertions required")
ROOT = Path(__file__).resolve().parents[2]
INHERITED = """ffb_contracts ffb_telemetry ffb_dependencies ffb_composition ffb_config ffb_timing ffb_safety
ffb_mutations ffb_property ffb_replay calibration contracts mock lifecycle timing persistence directinput adapter
poses guided events scheduler safety_limits safety_faults safety_lifetime safety_stress cli wp03_cli ffb_authority
ffb_chronology ffb_multirate ffb_portability ffb_closure ffb_records ffb_schema ffb_probes ffb02_config ffb02_terms
ffb02_budget ffb02_session ffb02_multirate ffb02_replay ffb02_convergence ffb02_sweep ffb02_definition
ffb02_heldout ffb02_faults ffb02_schema ffb02_performance ffb03_development ffb03_held ffb03_matrix ffb03_oracle
ffb03_threads ffb03_replay03 ffb03_pipeline ffb03_schema ffb03_waits ffb04_decode ffb04_policy ffb04_gate
ffb04_journal ffb04_lifecycle ffb04_lease ffb04_races""".split()
INT01A = "input actions fields tiers rates expiry threads golden inert replay ipc".split()
R1 = "budget denial vectors storage channel registration".split()
INT02 = "lifecycle leases multirate storage ipc cli diagnostics".split()
EXPECTED = INHERITED + ["int01_" + g for g in INT01A + R1] + ["int02_" + g for g in INT02]
SCOPES = ("core/bridge", "apps/offline", "adapters/transport", "tests/int01", "tests/int02")
TOOLS = {"tests/int01/isolation.py", "tests/int01/portable.sh", "tests/int02/portable.sh"}  # pre-execution audit, WSL scripts
failures = []


def expect(ok, message):
    if not ok:
        failures.append(message)


def registered_text(targets, macro="bridge_test"):
    """Group names registered by targets.cmake, in order, from its text."""
    names = []
    for line in targets.splitlines():
        m = re.match(r"\s*foreach\(group ([\w ]+)\)", line)
        if m:
            names += m.group(1).split()
        m = re.match(rf"\s*{re.escape(macro)}\((\w+) ", line)
        if m and m.group(1) != "${group}":
            names.append(m.group(1))
    return names


def unregistered(root):
    targets = (root / "tests/int01/targets.cmake").read_text(encoding="utf-8")
    if (root / "tests/int02/targets.cmake").is_file():
        targets += "\n" + (root / "tests/int02/targets.cmake").read_text(encoding="utf-8")
    texts = {p: p.read_text(encoding="utf-8", errors="replace") for s in SCOPES for p in (root / s).rglob("*")
             if p.is_file()}
    problems = []
    for p in texts:
        rel = p.relative_to(root).as_posix()
        if rel in TOOLS or p.suffix in (".md",):
            continue
        if p.suffix in (".cpp", ".py") and rel not in targets:
            problems.append(rel)
        if p.suffix == ".hpp" and not any(f'#include "{rel}"' in t or f'#include "{p.name}"' in t
                                          for q, t in texts.items() if q != p):
            problems.append(rel)
        if p.suffix not in (".cpp", ".py", ".hpp", ".cmake", ".sh"):
            problems.append(rel)
    return problems


# UQ-01: the guard runs in the mode the checked tree declares. A public projection carries the pinned manifest and is
# checked with --projection public, which itself requires that exact file set; the private tree is checked as before.
def guard(root):
    mode = ["--projection", "public"] if (root / "scripts/public/projection_public.txt").exists() else []
    r = subprocess.run([sys.executable, "-I", "-B", str(root / "scripts/public/source_guard.py"), *mode],
                       capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: registration.py <build directory>")
    build = Path(sys.argv[1]).resolve()
    # 1. Registration as actually configured.
    listing = subprocess.run(["ctest", "--test-dir", str(build), "-N"], capture_output=True, text=True,
                             timeout=60, check=True).stdout
    actual = re.findall(r"Test +#\d+: (\S+)", listing)
    if actual != EXPECTED:
        first = next((a, e) for a, e in zip(actual + [""] * len(EXPECTED), EXPECTED + [""] * len(actual)) if a != e)
        failures.append(f"registered groups differ: {len(actual)} vs {len(EXPECTED)}, first difference {first}")
    print(f"registered={len(actual)} inherited={len(INHERITED)} int01a={len(INT01A)} r1={len(R1)} int02={len(INT02)}")
    # 2. Direct inclusion, no injection helper.
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    expect(cmake.count("include(tests/int01/targets.cmake)") == 1, "targets.cmake not included exactly once")
    expect(not (ROOT / "tests/int01/enable.cmake").exists(), "project-include helper still present")
    for name in ("CMakeLists.txt", "CMakePresets.json"):
        expect("CMAKE_PROJECT_INCLUDE" not in (ROOT / name).read_text(encoding="utf-8"), f"injection in {name}")
    targets = (ROOT / "tests/int01/targets.cmake").read_text(encoding="utf-8")
    expect(registered_text(targets) == INT01A + R1, f"targets.cmake groups {registered_text(targets)}")
    expect(targets.count("include(tests/int02/targets.cmake)") == 1, "int02 targets.cmake not included once")
    int02_targets = (ROOT / "tests/int02/targets.cmake").read_text(encoding="utf-8")
    expect(registered_text(int02_targets, "int02_test") == INT02,
           f"int02 targets.cmake groups {registered_text(int02_targets, 'int02_test')}")
    # 3. Source scan.
    expect(not unregistered(ROOT), f"unregistered sources {unregistered(ROOT)}")
    # 4. Negative controls on a copy. The original tree is never modified.
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        copy = Path(tmp)
        # UQ-01: the complete source tree (build outputs and VCS metadata excluded), so that a public projection
        # copy still matches its pinned manifest.
        def skipped(folder, names):  # directories only, matching the guard; never a file such as BUILD.md
            return [n for n in names if (Path(folder) / n).is_dir() and
                    (n in ("out", "__pycache__", ".git") or n.startswith("build"))]
        shutil.copytree(ROOT, copy, dirs_exist_ok=True, ignore=skipped)
        rc, out = guard(copy)
        expect(rc == 0, f"positive control: guard failed on the unmodified copy\n{out}")
        controls = 0

        def mutated(rel, text, why):
            nonlocal controls
            path = copy / rel
            before = path.read_bytes()
            path.write_bytes(before + text.encode())
            rc, out = guard(copy)
            path.write_bytes(before)
            controls += 1
            expect(rc == 1 and why in out, f"guard accepted {text.strip()!r} in {rel}\n{out[-400:]}")

        for rel in ("core/bridge/wire.cpp", "core/bridge/deadline.hpp", "core/bridge/host.cpp",
                    "adapters/transport/section.hpp", "apps/offline/main.cpp", "apps/offline/int02_host.cpp",
                    "tests/int01/check.cpp", "tests/int01/storage.cpp", "tests/int02/host_tests.cpp"):
            mutated(rel, "\n// IDirectInput8\n", "DirectInput reference in an offline FFB or safety source")
        mutated("tests/int01/ipc.cpp", "\n// SetProperty\n", "forbidden token")
        mutated("tests/int02/ipc_faults.cpp", "\n// SetProperty\n", "forbidden token")
        # INT-01A-R2 (DR-04) and INT-02: prefixed DirectInput names, COM creation and device opens in the bridge.
        for rel, text in (("core/bridge/wire.cpp", "\n// IID_IDirectInput8W\n"),
                          ("core/bridge/host.cpp", "\n// CoCreateInstance\n"),
                          ("adapters/transport/section.hpp", "\n// CoCreateInstance\n"),
                          ("tests/int01/ipc.cpp", "\n// CreateFileW\n"),
                          ("tests/int02/host_tests.cpp", "\n// CreateFileW\n")):
            mutated(rel, text, "device or COM reference in the synthetic bridge")
        if "PINS" in (copy / "scripts/public/source_guard.py").read_text(encoding="utf-8"):
            mutated("CMakeLists.txt", "\n", "outside reviewed source freeze")
        extra = copy / "core/bridge/extra.cpp"
        extra.write_text("// SPDX-License-Identifier: GPL-3.0-only\n", encoding="utf-8")
        controls += 1
        expect(unregistered(copy) == ["core/bridge/extra.cpp"], "unregistered source accepted")
        extra.unlink()
        controls += 1
        dropped = targets.replace("foreach(group budget denial)", "foreach(group denial)")
        expect(registered_text(dropped) != INT01A + R1, "dropped group accepted")
        controls += 1
        dropped_int02 = int02_targets.replace("foreach(group lifecycle leases multirate storage)",
                                              "foreach(group leases multirate storage)")
        expect(registered_text(dropped_int02, "int02_test") != INT02, "dropped int02 group accepted")
        print(f"negative controls={controls} rejected")
    for f in failures:
        print("FAIL", f)
    print("registration", "FAIL" if failures else "PASS")
    return 1 if failures else 0


sys.exit(main())
