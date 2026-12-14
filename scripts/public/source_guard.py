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
DI_FREE_SCOPES = ("core/ffb/", "core/safety/", "tests/ffb03/")
DI_HEADER_OWNERS = {"adapters/hardware/directinput/decode.hpp"}


def main() -> int:
    failures = []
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
        for number, line in enumerate(text.splitlines(), 1):
            for match in FORBIDDEN.finditer(line):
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
    if calls != ALLOWED_CALLS:
        failures.append(f"DirectInput call set changed: {sorted(calls ^ ALLOWED_CALLS)}")
    print(f"units={len(units)} device_calls={sorted(calls)}")
    print(f"documented 'start' identifier exceptions in {', '.join(START_SCOPES)}: {start_exceptions}")
    for failure in failures:
        print("FAIL", failure)
    print("source guard", "FAIL" if failures else "PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
