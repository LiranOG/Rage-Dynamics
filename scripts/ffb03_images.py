"""Offline import and symbol audit from an x64 VS environment. No target execution."""
from pathlib import Path
import subprocess, sys, hashlib, re
if not __debug__:
    raise RuntimeError("assertions required")
def sha(data):
    return hashlib.sha256(data).hexdigest()
banned=rb'(?i)directinput|dinput8|HidD_|HidP_|CreateEffect|SendForceFeedbackCommand|DeviceIoControl|ReadProcessMemory|WriteProcessMemory|OpenProcess\b|CreateRemoteThread|RegSetValue|WinUsb_|XInputSetState|SetupDiGetClassDevs'
for f in [*Path("core/ffb").glob("*.*"),*Path("tests/ffb03").glob("*.cpp"),*Path("tests/ffb03").glob("*.hpp")]:
    assert not re.search(banned,f.read_bytes()), f
    if f.name in ("pipeline.hpp","pipeline.cpp","output.hpp","output.cpp","eligibility.hpp"):
        assert not re.search(rb'bridgeToV1Mock|Domain::NM|Nm\(|adapters/',f.read_bytes()),f
import tempfile
with tempfile.TemporaryDirectory(dir="out") as folder:
    src=Path(folder)/"empty.cpp"
    src.write_text("int main() { return 0; }")
    exe=src.with_suffix(".exe")
    subprocess.run(["cl","/nologo","/MD","/O2","/Z7","/fsanitize=address",str(src),"/Fo"+str(src.with_suffix(".obj")),"/Fe"+str(exe),"/link","/DEBUG","/INCREMENTAL:NO"],check=True)
    control=subprocess.check_output(["dumpbin","/imports",str(exe)])
    print("Empty ASan control",sha(control),re.findall(banned,control))
for tree in map(Path,sys.argv[1:]):
    for target in ("rd_ffb_tests","rd_ffb_solver_tests","rd_ffb_probes","rd_ffb_bench","rd_owner","rd_pipeline","rd_numeric"):
        binary=tree/(target+".exe")
        print(target,sha(binary.read_bytes()))
        for name in [binary,*sorted((tree/"CMakeFiles"/(target+".dir")).rglob("*.obj"))]:
            args=["dumpbin","/imports" if name==binary else "/symbols",str(name)]
            text=subprocess.check_output(args,timeout=60)
            print(*args,"exit=0",sha(text))
            if name==binary and tree.name.endswith("-asan") and b"OpenProcess" in text:
                assert b"OpenProcess" in control and b"clang_rt.asan_dynamic" in text
                print("OpenProcess in both control and ASan image. Require clean project symbols.")
                text=text.replace(b"OpenProcess",b"")
            assert not re.search(banned,text), (name,re.findall(banned,text)[:5])
            if name==binary:
                print(re.findall(rb'(?im)^\s*([a-z0-9_.-]+\.dll)\s*$',text))
            elif target=="rd_pipeline":
                assert b"bridgeToV1Mock" not in text
    library=tree/"rd_ffb.lib"
    symbols=subprocess.check_output(["dumpbin","/symbols",str(library)],timeout=60)
    assert not re.search(banned,symbols)
    print(library,sha(symbols),"PASS")

