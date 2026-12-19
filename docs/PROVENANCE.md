# Provenance, licensing status and dependencies

## License

| Item | Value |
|---|---|
| SPDX identifier | `GPL-3.0-only` |
| License text | [LICENSE](../LICENSE): the unmodified GNU General Public License version 3, 29 June 2007, from the GNU project. 35,149 bytes; SHA-256 `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986`. |
| Version choice | Version 3 only. No "or any later version" grant. |
| Adopted | Selected by the project owner during PUB-01-PUBLISH (December 2026). |

Notice:

Copyright (C) 2026 LiranOG

RAGE DYNAMICS is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, version 3 of the License.

RAGE DYNAMICS is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
for more details.

You should have received a copy of the GNU General Public License along with RAGE DYNAMICS. If not, see
<https://www.gnu.org/licenses/>.

The license covers the project-owned files in this repository. It grants only the rights that the
copyright holders actually have. It is not applied to third-party material, and none is included. The
safety, contribution and release documents are engineering guidance and project policy. They are not
additional terms under section 7 of the license.

## Authorship

Most of the code and documentation was produced with AI coding assistants, working under the project
owner's direction, review and acceptance. The owner selected the license and is the copyright holder
named above, to the extent that copyright subsists in this material. AI-assisted authorship can affect
whether, and how far, copyright protection applies to parts of the work. This statement does not
determine ownership in law.

## Origin of the public tree

This repository is a curated projection of the project's private development tree, not a mirror of it.

| Part | Origin |
|---|---|
| `adapters/`, `apps/`, `core/`, `schemas/`, `tests/` (one tooling test excluded), `.clang-format`, `CMakeLists.txt`, `CMakePresets.json`, three scripts in `scripts/` | Copied byte for byte from the verified FFB-03 source archive (SHA-256 `bb54aa0fc378468dc14035d1e4f346821a5bde659b960d087df93c89ef7ca361`). |
| `CMakeLists.txt` | In 0.4.0-alpha: one publication change, the project version is read from `VERSION`. In 0.5.0-alpha: the reviewed file of the private tree, which adds the FFB-04 and INT targets. |
| Files added or changed for 0.5.0-alpha in `adapters/transport/`, `apps/`, `core/`, `schemas/`, `tests/` and `scripts/` | Copied byte for byte from the verified private INT-02-R1 source archive (SHA-256 `ebbdb2c5137e97b7598589e2d27ebf9c0acb9d6cca2924ae945d120670ccc148`), which matches the adopted private tree. Project-owned work, produced as described under Authorship. Exceptions: `tests/ffb04/portable.sh`, `scripts/ffb02_portable.sh` and `scripts/public/test_check_changelog.py` were adjusted for publication, `scripts/public/source_guard.py` keeps LF line endings, `scripts/public/projection_public.txt` exists only here, and the status lines of `docs/INT_01A.md` and `docs/INT_02.md` were updated. |
| `schemas/FFB_V2.md`, `schemas/FORMATS.md` | Links to unpublished reports replaced by a note that the record is private. |
| `profiles/README.md` | Individually approved file from the development tree. |
| Top-level documents, `docs/`, `.github/`, `scripts/public/`, `VERSION`, `.gitattributes`, `.gitignore` | Written for publication. |
| `LICENSE` | Unmodified GPL version 3 text, see above. |

Private development reports, raw and sanitized logs, captures, calibration profiles, local state, packaging
scripts and verifiers that depend on private data are intentionally not included. Historical package
manifests describe historical archives only and are not part of this tree.

## Third-party code and data

No third-party source code, binaries, assets or data are vendored in this repository.

| Component | Use | Distributed here? | Notes |
|---|---|---|---|
| Windows SDK headers and import libraries (`windows.h`, `dinput.h`, `dinput8.lib`, `dxguid.lib`, `user32.lib`, `ole32.lib`) | Build of the input probe and its tests | No | System-provided. Used under the SDK's own terms when you build. |
| MSVC C++ standard library and runtime | All targets | No | Build-time toolchain; built binaries depend on the Visual C++ runtime. No binaries are published. |
| MSVC AddressSanitizer runtime | `asan` preset only | No | Toolchain component. |
| Python standard library | Integration tests, code generation for one test | No | No third-party Python packages are used. |
| CMake, Ninja | Build tools | No | — |
| `actions/checkout` (GitHub Actions) | CI only, pinned to a full commit SHA | No | MIT-licensed. Runs on GitHub's infrastructure; not part of the program. |

GPL compatibility: nothing above is copied into or distributed with this repository. The Windows SDK
libraries, the Visual C++ runtime and the AddressSanitizer runtime are system or toolchain components
that a builder obtains separately. Anyone who distributes binaries must check their own obligations for
those components, together with the GPL's Corresponding Source requirements. No binaries are published
here.

Public API constants (for example the DirectInput interface identifier `IID_IDirectInputEffect` that
`scripts/audit.py` searches for in binaries) are part of documented Windows APIs. They identify no device
or person.

## Hardware, vendor and project names

The Thrustmaster T300 and Microsoft DirectInput are named as factual compatibility references. No vendor
software, firmware, drivers, logos or documentation are included. Vendor and product names are
trademarks of their owners. The name RAGE DYNAMICS is independent. It is not affiliated with any game
engine, publisher or product with a similar name, and implies no such connection.

## Reference material

During the research-only milestone REF-01, the project studied the publicly visible source of
GTAVManualTransmission (`ikt32/GTAVManualTransmission`, commit `74019c83`) as a conceptual design
reference. That repository has no identified software license, so it was treated as all rights reserved
and used read-only. According to the project's development records, no code, text or assets from it were
copied or adapted. PUB-01 checked the public sources for identifiers specific to that project and found
none. A full textual similarity comparison has not been run. This statement is a provenance record, not a
legal certification of clean-room development or non-infringement. The GPL-3.0-only license of this project
does not apply to, and grants no rights in, that reference.

## Game material

No game files, assets, screenshots, offsets, signatures, hooks or decompiled code are included or accepted.
Game integration is blocked until an authorized environment and a documented or permitted interface exist.

## Fixtures

All fixtures under `tests/fixtures/` are synthetic. They were produced by the project's own code and tests
and contain no recordings of real devices or people.
