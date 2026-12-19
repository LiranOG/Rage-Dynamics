# SPDX-License-Identifier: GPL-3.0-only
"""Audit from x64 Developer Command Prompt. Never run an audited executable."""
from pathlib import Path as P
import subprocess,sys,re,hashlib
if not __debug__: raise RuntimeError("assertions required")
bad=re.compile(rb'(?i)directinput|dinput8|hid\.dll|Hid[DP]_|xinput|winusb|gameinput|setupdi|'
               rb'deviceiocontrol|createeffect|sendforcefeedbackcommand|ws2_32|winhttp|wininet|'
               rb'WriteProcessMemory|ReadProcessMemory|CreateRemoteThread|rd_di\b|rd_query\b|rd_ownership|'
               rb'adapters[/\\]hardware|wheel_probe|ffb_bench[/\\]main|rd_bench_contract|survey\.cpp|ownership\.cpp')
# INT-01A-R2 DR-04: device opens and COM creation in project sources, graph, objects and libraries. Not applied to
# linked-image imports: the ASan runtime glue of an empty program already imports CreateFileW (and OpenProcess).
project=re.compile(rb'(?i)createfile[aw2]?\b|cocreateinstance|guid_joystick')
# INT-01A-R2 DR-04: Python and shell test tools in tests/int01 load no native module or device library.
tools=re.compile(rb'\b(ctypes|cffi|windll|oledll|win32api|win32file|win32com|pywinusb|hidapi|pyusb)\b')
system=re.compile(rb'(?i)(kernel32|ucrtbased?|msvcp140(?:_2d?|d?(?:_atomic_wait)?)|vcruntime140(?:_\d+)?d?|'
                  rb'api-ms-win-crt-[a-z0-9-]+|clang_rt.asan_dynamic-x86_64)\.dll')
def audit(text,own=True):
    hit=bad.search(text) or (own and project.search(text))
    if hit: raise ValueError(str(hit.group()))
def command(*args):
    return subprocess.check_output(args,timeout=45)
for d in ('apps/offline','adapters/transport','core/bridge','tests/int01','tests/int02'):
    for f in P(d).iterdir():
        if f.suffix in ('.cpp','.hpp','.cmake'):
            audit(f.read_bytes())
        if f.suffix in ('.py','.sh') and f.name!='isolation.py' and tools.search(f.read_bytes()):
            raise ValueError(f'native loader in test tool {f}')
assert tools.search(b'import ctypes') and not tools.search(b'import subprocess')  # self-test
for tree in map(P,sys.argv[1:]):
    for target in ('rd_bridge_host','rd_bridge_ipc','rd_bridge_tests','rd_bridge_storage',
                   'rd_int02_host','rd_int02_tests','rd_int02_ipc'):
        graph=command('ninja','-C',str(tree),'-t','commands',target)
        audit(graph)
        for item in (b'rd_bridge.lib',b'rd_ffb.lib',b'rd_safety.lib'):
            assert item in graph.lower()
        if target.startswith('rd_int02_'):
            assert b'rd_int02_core.lib' in graph.lower()
        # INT-01A-R2 DR-04: every source compiled for the target, wherever it lives, passes the text audit.
        compiled=[m.group(1) or m.group(2) for m in re.finditer(rb'\s[-/]c\s+(?:"([^"]+)"|(\S+))',graph)]
        assert compiled
        for source in compiled:
            audit(P(source.decode()).read_bytes())
        for mutation in (b' dinput8.lib',b' rd_di.lib',b' HID.dll',b' adapters/hardware/other.cpp',b' CreateFileW'):
            try:audit(graph+mutation)
            except ValueError:continue
            raise AssertionError('mutation survived')
        binary=tree/(target+'.exe')
        imports=command('dumpbin','/imports',str(binary))
        audit(imports,own=False)
        libs=re.findall(rb'(?im)^\s*([\w.-]+\.dll)\s*$',imports)
        assert libs and all(system.fullmatch(lib) for lib in libs),libs
        if target not in ('rd_bridge_ipc','rd_int02_ipc'):
            assert not re.search(rb'\b(CreateProcessW|CreateFileMappingW|MapViewOfFile)\b',imports)
        print(binary,hashlib.sha256(binary.read_bytes()).hexdigest(),libs,f'mutations=5 rejected sources={len(compiled)}')
        objs=list((tree/'CMakeFiles'/(target+'.dir')).rglob('*.obj'))
        assert objs
        for obj in objs:
            audit(command('dumpbin','/symbols',str(obj)))
    for name in ('rd_bridge','rd_int02_core','rd_ffb','rd_safety'):
        lib=tree/(name+'.lib')
        audit(command('dumpbin','/symbols',str(lib)))
        print(lib,hashlib.sha256(lib.read_bytes()).hexdigest())
print('PASS project dependency graph, objects, libraries and linked imports. OS/CRT internals outside audit.')
