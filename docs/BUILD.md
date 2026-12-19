# Building

## Requirements

| Tool | Minimum | Notes |
|---|---|---|
| Windows | x64 | The top-level `CMakeLists.txt` stops unless the compiler is MSVC targeting x64. |
| Visual Studio 2022 or Build Tools 2022 | MSVC x64 tools (`Microsoft.VisualStudio.Component.VC.Tools.x86.x64`), Windows SDK | The AddressSanitizer component is needed for the `asan` preset. The verified toolset is 14.44 with SDK 10.0.26100. |
| CMake | 3.25 | Presets file version 6. The Visual Studio "C++ CMake tools for Windows" component provides CMake and Ninja. |
| Ninja | current | Generator used by all presets. |
| Python | 3.9 | `find_package(Python3 3.9)`. Integration tests and a code generation step use it. Standard library only. |
| PowerShell | 5.1 or 7 | For `scripts/public/build.ps1`. |

No other dependencies are downloaded or vendored. DirectInput libraries (`dinput8`, `dxguid`) come from the
Windows SDK and are linked only into the input probe and its test harness.

## Recommended: wrapper script

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/public/build.ps1 -Label run1 -PrivateBenchJournal Off
```

Options: `-Presets debug,release,asan` (default: all three), `-Jobs 4`, `-ExpectedTests 89`,
`-PrivateBenchJournal Off` (required in this public tree: it has no private diagnostic journal header, and On
stops at configure),
`-DefaultTestTimeout 600` (seconds, for groups without their own CTest `TIMEOUT`), and `-ImageAudit` to run
the binary import and symbol audit (`scripts/ffb03_images.py`) after all three presets pass.

The wrapper:

1. Uses the current shell if it already is an x64 Visual Studio developer environment. Otherwise it locates
   Visual Studio with `vswhere.exe` and imports `VsDevCmd.bat -arch=x64` into its own process. Global settings
   and other shells are not changed.
2. Checks that `cmake` (3.25 or newer), `ninja` and `ctest` exist and stops with an explicit message if not.
3. For each preset, refuses to reuse a label, configures into `out/<Label>-<preset>`, builds, runs CTest and
   checks that the expected number of tests ran with zero failures.
4. Writes `out/<Label>-<preset>.log` and prints `RESULT preset=<name> PASS|FAIL`. The exit code is the number
   of failed presets.

`-ExecutionPolicy Bypass` applies to that one PowerShell process only.

## Manual build in a developer shell

From an *x64 Native Tools* prompt or *Developer PowerShell for VS 2022* with x64 tools:

```powershell
cmake --preset debug -DRD_PRIVATE_BENCH_JOURNAL=OFF      # or release, asan
cmake --build out/debug
ctest --preset debug
```

Presets: `debug` (Debug), `release` (Release), `asan` (RelWithDebInfo with `/fsanitize=address`). All targets
build with `/W4 /WX /permissive- /EHsc /utf-8` and C++20.

## Version

`VERSION` holds the canonical version string, for example `0.5.0-alpha`. CMake reads it, rejects malformed
values and sets the numeric project version (`0.5.0`). `python scripts/public/check_version.py` checks that
README, changelog and `docs/PROJECT_STATUS.json` agree with it.

## Supplementary GCC checks (Linux or WSL)

These compile selected offline FFB groups with GCC and C++20. They are **not** a full build and do not make
Linux a supported platform.

```bash
bash scripts/ffb02_portable.sh mylabel .     # FFB-01/FFB-02 groups, -O2 and ASan+UBSan
bash tests/ffb03/portable.sh mylabel full    # FFB-03 groups, -O2, ASan+UBSan and TSan
bash tests/ffb04/portable.sh                 # FFB-04 groups, same three variants
bash tests/int01/portable.sh mylabel-int01   # INT-01A portable groups, same three variants
bash tests/int02/portable.sh mylabel-int02   # INT-02 portable groups, same three variants
```

`scripts/ffb02_portable.sh` writes its log under `reports/P01/logs/<label>/` (ignored by Git).
`tests/ffb03/portable.sh` writes `out/<label>/portable.log`. The others print to the terminal. All need `g++` with C++20 support and Python 3.
They were last verified with GCC 15.2. Older GCC releases are untested.

## Line endings

`.gitattributes` disables all line-ending conversion. Some historical sources and fixtures contain CRLF or
mixed line endings, and `tests/fixtures/expected.golden` is compared byte for byte. Do not re-save fixtures
with a different line ending.

## Troubleshooting

- *"Use the VS x64 developer environment"*: CMake found a non-MSVC or non-x64 compiler. Use the wrapper or a
  developer shell for x64.
- *"Label already used"*: pick a new `-Label`. Earlier output is never overwritten.
- *Python not found by CMake*: install Python 3.9 or newer and make sure `python` resolves, or pass
  `-DPython3_EXECUTABLE=...` when configuring manually.
