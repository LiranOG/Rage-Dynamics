# SPDX-License-Identifier: GPL-3.0-only
"""Public source guard for the input-only device boundary (PUB-01).

This applies the checks of the historical guard scripts/audit.py (kept unchanged as a development
record) with one documented exception:

  The historical guard forbids the bare identifier "start" in every source, because
  IDirectInputEffect::Start would begin a force-feedback effect. FFB-03 added a memory-only
  output runtime whose factory is named Runtime::start and whose loops use local "start"
  timestamps. The exact lowercase identifier "start" is accepted ONLY in core/ffb/ and
  tests/ffb03/, ONLY in files that contain no DirectInput reference at all, and NEVER as a member
  call (after "." or "->"). Everywhere else the original rule applies.

Additional checks:
  * DirectInput headers may be included only by the DirectInput adapter.
  * The DirectInput call set in directinput.cpp must equal the historical read-only allowlist.
  * The cooperative level must be exactly non-exclusive and background.
  * core/ffb, core/safety and tests/ffb03 must not reference DirectInput at all.

Offline. Reads sources only. Exit status 0 on success, 1 on any violation.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ROOTS = ("adapters", "core", "apps", "tests")
SUFFIXES = {".hpp", ".cpp", ".c", ".h", ".inl"}
FORBIDDEN = re.compile(
    r"\b(CreateEffect|SendForceFeedbackCommand|Start|SetParameters|SetProperty|"
    r"DISCL_EXCLUSIVE|DISFFC_\w+|DIPROP_(?:FFGAIN|AUTOCENTER)|IDirectInputEffect\w*|"
    r"SendDeviceData|Escape|HidD_\w+|HidP_\w+|DeviceIoControl|WriteFile\w*|LoadLibrary\w*|"
    r"GetProcAddress|ViGEm\w*|XInput\w*|timeBeginPeriod|NtSetTimerResolution|SetPriorityClass|"
    r"REALTIME_PRIORITY_CLASS|EnumEffects|RunControlPanel|WriteEffectToFile)\b", re.I)
ALLOWED_CALLS = {"CreateDevice", "EnumDevices", "GetDeviceStatus", "GetCapabilities", "GetProperty",
                 "GetObjectInfo", "SetDataFormat", "EnumObjects", "SetCooperativeLevel", "Acquire",
                 "Unacquire", "Poll", "GetDeviceState"}
DI_REFERENCE = re.compile(r"\bdinput8?\b|\bIDirectInput\w*|\bDirectInput8Create\b|\bDIEFFECT\b|"
                          r"\bDIJOYSTATE\w*|\bDISCL_\w+|#include\s*[<\"]dinput", re.I)
START_SCOPES = ("core/ffb/", "tests/ffb03/")
DI_FREE_SCOPES = ("core/ffb/", "core/safety/", "tests/ffb03/", "tests/ffb04/",
                  "core/hardware/bench.", "apps/ffb_bench/route.hpp",
                  # INT-01A-R1 (AUD-02) and INT-02: synthetic bridge, transport fixture, offline hosts and tests.
                  "core/bridge/", "adapters/transport/", "apps/offline/", "tests/int01/", "tests/int02/")
DI_HEADER_OWNERS = {"adapters/hardware/directinput/decode.hpp"}
# INT-01A-R2 (DR-04) and INT-02: synthetic bridge scopes reference no input-device, HID or COM-creation API,
# including prefixed names such as IID_IDirectInput8W or CLSID_DirectInput8 that DI_REFERENCE misses.
BRIDGE_SCOPES = ("core/bridge/", "adapters/transport/", "apps/offline/", "tests/int01/", "tests/int02/")
BRIDGE_DEVICE = re.compile(r"(?i)directinput|\bdinput8?\b|\bGUID_(?:Joystick|SysKeyboard|SysMouse)\b|"
                           r"\bCoCreateInstance\w*|\bCoGetClassObject\b|\bCreateFile[AW2]?\b|\bxinput|"
                           r"\bhid[dp]_|setupdi|winusb|gameinput")


# Private opt-in only. Any byte change needs a new review. Never allow an entire class of tokens.
import hashlib
PINS = {'adapters/hardware/directinput/survey.cpp': 'ec92db0bb9e3826189f6a23dca987ef90741ce330c55cc8c7f987581e1b997f5', 'adapters/hardware/directinput/survey.hpp': '4b6b16d394ab70f25c89f187978485d51ea6472d36becc8e9680592791eb9d64', 'adapters/hardware/directinput/ownership.cpp': '41531e93e3853547d102e8c0b7395f1ea845fc00b44c84ed95d21e86b9f9ab23', 'apps/ffb_bench/main.cpp': 'b8ad78f637d6b7a0949fdad45eb0e67b962f5d0a479eed19054c1373df4000b4', 'apps/ffb_bench/route.hpp': '025200107d7dfb3d5bae8122c3d3c4fc04528ff6f9b8f65fc5b893b15a85d595', 'apps/ffb_bench/journal.hpp': 'a105715b9b1fc7c05cad1559dc5e0f3405c15557525dadbfa30f823cbe5a1c6a', 'CMakeLists.txt': 'afcbd56ff92a6870df198e84763c0c78fc11aeb2b4dea2667d4b5723e478102c'}
EXACT = {('adapters/hardware/directinput/ownership.cpp', 63, 'DISFFC_STOPALL'), ('adapters/hardware/directinput/ownership.cpp', 63, 'SendForceFeedbackCommand'), ('adapters/hardware/directinput/ownership.cpp', 33, 'DISCL_EXCLUSIVE'), ('adapters/hardware/directinput/survey.cpp', 127, 'EnumEffects'), ('adapters/hardware/directinput/ownership.cpp', 51, 'DIPROP_AUTOCENTER'), ('adapters/hardware/directinput/ownership.cpp', 50, 'DIPROP_FFGAIN')}
# UQ-01: explicit projection mode. With no argument the guard checks the private tree exactly as before: every
# pinned file must exist and match. "--projection public" is the only other mode. It needs the public projection
# manifest, whose bytes are pinned below, and the tree must then hold exactly the files that manifest lists: a
# missing public file, an extra file or any other omission fails. Only PUBLIC_OMISSIONS may be absent, and each
# must be absent. Every check of every present unit runs unchanged in both modes. A private-mode run fails if
# the tree carries the public manifest, so neither tree can pass as the other.
PUBLIC_MANIFEST = "scripts/public/projection_public.txt"
PUBLIC_MANIFEST_SHA256 = "dc76d5850bc151ab72d4bf7072f50f6d7ac82a8f46bda94a1a16a70029c7d7f2"
PUBLIC_OMISSIONS = ("adapters/hardware/directinput/survey.cpp", "adapters/hardware/directinput/survey.hpp",
                    "adapters/hardware/directinput/ownership.cpp", "apps/ffb_bench/main.cpp",
                    "apps/ffb_bench/journal.hpp")
SKIP_PARTS = {".git", "out", "__pycache__"}


def review(failures, public=False):
    for path, expected in PINS.items():
        if public and path in PUBLIC_OMISSIONS:
            continue  # projection() requires these to be absent
        if not (ROOT / path).is_file():
            failures.append(f"{path}: pinned file missing")
        elif hashlib.sha256((ROOT / path).read_bytes()).hexdigest() != expected:
            failures.append(f"{path}: outside reviewed source freeze")
    if public or any(not (ROOT / path).is_file() for path in PINS):
        return  # public: the sequences below live only in the omitted files; private: a missing pin already failed
    directory = ROOT / "adapters/hardware/directinput"
    for source, methods in [
        ("survey.cpp", "GetDeviceInfo GetProperty EnumDevices CreateDevice GetCapabilities EnumObjects EnumEffects GetEffectInfo GetDeviceStatus Release Release"),
        ("ownership.cpp", "SetDataFormat SetCooperativeLevel Acquire GetProperty GetProperty GetForceFeedbackState SendForceFeedbackCommand Unacquire"),
    ]:
        code = (directory / source).read_text(encoding="utf-8")
        if re.findall(r"->(\w+)\s*\(", code) != methods.split():
            failures.append(f"{source}: native call sequence")
    code = (directory / "ownership.cpp").read_text(encoding="utf-8")
    if re.findall(r"SendForceFeedbackCommand\(([^)]+)\)", code) != ["DISFFC_STOPALL"]:
        failures.append("cleanup command changed")
    app = (ROOT / "apps/ffb_bench/main.cpp").read_text(encoding="utf-8")
    if app.count("checkpoint()") != 2 or app.count("cycle.query(") != 1 or "cycle.own(" in app:
        failures.append("unexpected diagnostic entry")


def projection(failures, public):
    manifest = ROOT / PUBLIC_MANIFEST
    if not public:
        if manifest.exists():
            failures.append(f"{PUBLIC_MANIFEST}: public projection manifest in a private-mode run")
        return
    if not manifest.is_file():
        failures.append("public mode without the public projection manifest")
        return
    data = manifest.read_bytes()
    if hashlib.sha256(data).hexdigest() != PUBLIC_MANIFEST_SHA256:
        failures.append(f"{PUBLIC_MANIFEST}: differs from its reviewed pin")
        return
    listed = [line for line in data.decode("utf-8").splitlines() if line and not line.startswith("#")]
    present = sorted(p.relative_to(ROOT).as_posix() for p in ROOT.rglob("*") if p.is_file() and not
                     any(part in SKIP_PARTS or part.startswith("build") for part in p.relative_to(ROOT).parts[:-1]))
    for rel in sorted(set(listed) - set(present)):
        failures.append(f"{rel}: public file missing from the projection")
    for rel in sorted(set(present) - set(listed)):
        failures.append(f"{rel}: file outside the public projection manifest")
    for rel in PUBLIC_OMISSIONS:
        if rel in listed:
            failures.append(f"{rel}: private file listed in the public manifest")
        if (ROOT / rel).exists():
            failures.append(f"{rel}: private file present in the public projection")
    print(f"projection=public manifest_files={len(listed)} present={len(present)} omissions={len(PUBLIC_OMISSIONS)}")


def main(argv) -> int:
    if argv not in ([], ["--projection", "public"]):
        print("usage: source_guard.py [--projection public]")
        return 2
    public = argv == ["--projection", "public"]
    print("mode:", "public projection" if public else "private tree")
    failures = []
    review(failures, public)
    projection(failures, public)
    start_exceptions = 0
    calls = set()
    units = sorted(p for r in ROOTS for p in (ROOT / r).rglob("*") if p.suffix in SUFFIXES)
    for path in units:
        rel = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8")
        has_di = bool(DI_REFERENCE.search(text))
        if re.search(r"#include\s*[<\"]dinput", text) and rel not in DI_HEADER_OWNERS:
            failures.append(f"{rel}: DirectInput header outside the adapter")
        if rel.startswith(DI_FREE_SCOPES) and has_di:
            failures.append(f"{rel}: DirectInput reference in an offline FFB or safety source")
        if rel.startswith(BRIDGE_SCOPES) and BRIDGE_DEVICE.search(text):
            failures.append(f"{rel}: device or COM reference in the synthetic bridge")
        for number, line in enumerate(text.splitlines(), 1):
            for match in FORBIDDEN.finditer(line):
                if (rel, number, match.group(0)) in EXACT:
                    continue
                before = line[:match.start()].rstrip()
                member_call = before.endswith("->") or before.endswith(".")
                if (match.group(0) == "start" and rel.startswith(START_SCOPES) and not has_di
                        and not member_call):
                    start_exceptions += 1
                    continue
                failures.append(f"{rel}:{number}: forbidden token {match.group(0)!r}")
        if path.name == "directinput.cpp":
            calls.update(re.findall(r"(?:api_->|dev_->|\bdev\.)(\w+)\s*\(", text))
            flags = [re.sub(r"\s", "", s) for s in re.findall(r"SetCooperativeLevel\(([^)]+)\)", text)]
            if flags != ["window_,DISCL_NONEXCLUSIVE|DISCL_BACKGROUND"]:
                failures.append(f"{rel}: unexpected cooperative level {flags}")
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    if re.findall(r"target_link_libraries\(rd_bench_tests\s+([^)]+)\)", cmake) != ["PRIVATE rd_bench_contract"]:
        failures.append("unexpected offline bench linkage")
    if re.search(r"target_link_libraries\(rd_bench_contract\b", cmake):
        failures.append("unexpected bench contract dependency")
    if calls != ALLOWED_CALLS:
        failures.append(f"DirectInput call set changed: {sorted(calls ^ ALLOWED_CALLS)}")
    print(f"units={len(units)} device_calls={sorted(calls)}")
    print(f"documented 'start' identifier exceptions in {', '.join(START_SCOPES)}: {start_exceptions}")
    for failure in failures:
        print("FAIL", failure)
    print("source guard", "FAIL" if failures else "PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
