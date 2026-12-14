"""Source guard for this input-only package. Supplement with call-path review and PE imports."""
import hashlib
from pathlib import Path
import re
import sys

roots = ("adapters","core","apps","tests")
units = sorted(p for root in roots for p in Path(root).rglob("*") if p.suffix in {".hpp",".cpp",".c",".h",".inl"})
forbidden = re.compile(r"\b(CreateEffect|SendForceFeedbackCommand|Start|SetParameters|SetProperty|"
                       r"DISCL_EXCLUSIVE|DISFFC_\w+|DIPROP_(?:FFGAIN|AUTOCENTER)|IDirectInputEffect\w*|"
                       r"SendDeviceData|Escape|HidD_\w+|HidP_\w+|DeviceIoControl|WriteFile\w*|LoadLibrary\w*|"
                       r"GetProcAddress|ViGEm\w*|XInput\w*|timeBeginPeriod|NtSetTimerResolution|SetPriorityClass|REALTIME_PRIORITY_CLASS|EnumEffects|RunControlPanel|WriteEffectToFile)\b", re.I)
allowed = {"CreateDevice","EnumDevices","GetDeviceStatus","GetCapabilities","GetProperty","GetObjectInfo",
           "SetDataFormat","EnumObjects","SetCooperativeLevel","Acquire","Unacquire","Poll","GetDeviceState"}
calls = set()
failures = []
print("scan",forbidden.pattern)
for path in units:
    text = path.read_text(encoding="utf8")
    print(hashlib.sha256(path.read_bytes()).hexdigest(), path)
    for index,line in enumerate(text.splitlines(),1):
        if forbidden.search(line):
            failures.append(f"{path}:{index} {line}")
        if re.search(r"(?:\bapi_|\bdev_)->|\bdev\.|DirectInput8Create\(|DISCL_",line):
            print(" ",index,line.strip())
    if path.name == "directinput.cpp":
        calls.update(re.findall(r"(?:api_->|dev_->|\bdev\.)(\w+)\s*\(",text))
        flags = re.findall(r"SetCooperativeLevel\(([^)]+)\)",text)
        if [re.sub(r"\s","",s) for s in flags] != ["window_,DISCL_NONEXCLUSIVE|DISCL_BACKGROUND"]:
            failures.append(str(flags))
if calls != allowed:
    failures.append("DirectInput call set changed "+str(calls ^ allowed))
print("device call set", sorted(calls))
print("units",len(units),"failures",failures)
if len(sys.argv)>1:
    from uuid import UUID
    for file in sys.argv[1:]:
        data = Path(file).read_bytes()
        print(file,hashlib.sha256(data).hexdigest(),len(data))
        tokens = [b'CreateEffect', b'SendForceFeedbackCommand', b'HidD_', b'DeviceIoControl',
                  b'WriteFile', b'XInput', b'ViGEm', b'SetPriorityClass', b'timeBeginPeriod']
        bad = [token for token in tokens if token.lower() in data.lower()]
        guids = ['E7E1F7C0-88D2-11D0-9AD0-00A0C9A06E35'] + [
            f'13541C{i:02X}-8E33-11D0-9AD0-00A0C9A06E35' for i in range(32,44)]
        matches = [g for g in guids if UUID(g).bytes_le in data]
        print("effect GUIDs present",matches,"output marker strings",bad)
        if matches or bad:
            failures.append(file)
        if file.endswith("rd_mock_safety.exe") and b'DINPUT8' in data.upper():
            failures.append("mock supervisor has a DI dependency")
sys.exit(int(bool(failures)))
