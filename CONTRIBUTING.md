# Contributing

Thank you for your interest. RAGE DYNAMICS is an alpha research project with strict safety and provenance
rules. Please read this page, [SAFETY](docs/SAFETY.md) and [LIMITATIONS](docs/LIMITATIONS.md) before you open
a pull request.

## License of contributions

RAGE DYNAMICS is licensed under the GNU General Public License version 3 only (`GPL-3.0-only`, see
[LICENSE](LICENSE)). By submitting a contribution, you agree that it is provided under GPL-3.0-only, the
same license as the project. You keep the copyright in your contribution. There is no contributor license
agreement and no sign-off requirement. The project will not relicense contributions without the
agreement of their copyright holders.

Submit only material you have the right to license this way. If a tool, for example an AI coding
assistant, generated a substantial part of your contribution, say so in the pull request. You remain
responsible for checking that you may submit it.

What GPL-3.0-only means in practice:

- You may use, study, modify and share the software, including commercially.
- If you **convey** (distribute) the program or a modified version, you must pass on the same freedoms:
  - license the whole work under GPL-3.0-only;
  - keep the copyright and license notices;
  - mark your modifications;
  - for object code, provide the Corresponding Source as section 6 of the license describes.
- You do not have to publish changes you only use privately.
- The license text governs. This summary is not legal advice.

The project's rules below describe what this repository accepts and how it is tested. They are not
additional license terms and do not limit your rights under the GPL.

## Ground rules

1. **No game material.** Do not submit game files, assets, screenshots, offsets, memory signatures, hooks,
   decompiled or disassembled code, or tools that circumvent protections. Do not use leaked, repacked or
   modified game builds for anything related to this project.
2. **No hardware in automated tests.** Tests must use mocks, injected device doubles and synthetic fixtures.
   They must not enumerate, open or write to controllers, change drivers, the registry or power settings.
3. **No physical output code** without a separate, explicit maintainer decision and a published safety plan.
   Pull requests that add device effect creation or output calls will be closed.
4. **Provenance.** Submit only code and data you wrote, or that is available under a license compatible with
   GPL-3.0-only. Keep its notices. Do not copy from projects without a license: "publicly visible" is not
   "licensed". Name every third-party source and its license in the pull request.
5. **No private data.** No device instance IDs, serial numbers, captures, calibration profiles, local paths,
   machine names, credentials or tokens.
6. **Honest claims.** Documentation must not claim physical validation, calibration, real-time guarantees
   or game compatibility without evidence.

## Clean build

Windows x64 with Visual Studio 2022 or Build Tools 2022 (MSVC x64, Windows SDK, ASan), CMake 3.25+, Ninja and
Python 3.9+:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/public/build.ps1 -Label my-change-1 -PrivateBenchJournal Off
python scripts/public/check_version.py
python scripts/public/check_public_tree.py
python scripts/public/source_guard.py --projection public
python scripts/public/check_changelog.py
python scripts/public/test_check_changelog.py
```

All three presets must report 89/89 (or the new total, if your change adds registered tests). See
[docs/BUILD.md](docs/BUILD.md) and [docs/TESTING.md](docs/TESTING.md).

## Branches and pull requests

- Work on a feature branch named `type/short-description`, for example `fix/lease-overflow` or `docs/build-notes`.
- Keep one topic per pull request. Do not mix refactoring with behaviour changes.
- Use [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/) style subjects: `feat:`, `fix:`,
  `docs:`, `test:`, `build:`, `ci:`, `chore:`.
- Preserve the order and semantics of existing CTest groups. Add new groups at the end of `CMakeLists.txt`.
- Never edit historical fixtures or golden files to make a test pass. A required fixture change needs its
  own explanation and review.
- Update `CHANGELOG.md` under *Unreleased*. Every accepted work package adds a full record with the nine
  record sections, and every material fix adds an itemized entry. Use
  [docs/CHANGELOG_ENTRY_TEMPLATE.md](docs/CHANGELOG_ENTRY_TEMPLATE.md) and the policy in
  [docs/RELEASE_PROCESS.md](docs/RELEASE_PROCESS.md#changelog-policy).
- Never delete or rewrite an earlier changelog entry. Correct a historical fact in a new entry and cite
  the evidence.
- Fill in the pull request checklist (tests, scope, provenance, safety and privacy).

## Review

A maintainer reviews every pull request. Safety-relevant code (session, lease, owner, transport, actuator,
watchdog, solver, detector, eligibility) requires a test that fails before the change and passes after it,
plus an explanation of the failure mode. CI must pass. Merges use pull requests; force pushes to `main` are
not used.

## Reporting issues

Use the issue templates for reproducible offline bugs, feature requests and documentation. Report security
problems and anything that could make a device move unexpectedly **privately**, as described in
[SECURITY.md](SECURITY.md). Never post instructions that would reproduce a hazardous motor behaviour.
