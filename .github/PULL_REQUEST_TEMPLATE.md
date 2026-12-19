## Summary

<!-- What changes and why. One topic per pull request. -->

## Scope

- [ ] Offline only: no device enumeration, device output, driver, registry or power changes, game access or network access in code or tests.
- [ ] No physical output path added (effect creation, force commands, HID output, escapes).
- [ ] Existing CTest groups keep their order and meaning; new groups are appended.
- [ ] Historical fixtures and golden files are unchanged, or the change is explained below.

## Tests

- [ ] `scripts/public/build.ps1` passes for debug, release and asan (state the totals): <!-- 89/89 x3 -->
- [ ] `check_public_tree.py`, `check_version.py`, `source_guard.py --projection public`, `check_changelog.py` and `test_check_changelog.py` pass.
- [ ] Safety-relevant changes include a test that fails before and passes after.

## Provenance and license

- [ ] I have the right to submit this contribution under GPL-3.0-only, the project license.
- [ ] I wrote this code, or every third-party source is named below with a GPL-3.0-only compatible license.
- [ ] Substantial AI-generated content, if any, is disclosed below.
- [ ] Nothing is copied from unlicensed projects, game files or decompiled code.

## Privacy

- [ ] No device instance IDs, serial numbers, captures, calibration profiles, local paths, machine names, credentials or tokens.

## Documentation

- [ ] `CHANGELOG.md` updated under *Unreleased*: a full work package record (nine sections), or an itemized entry for a fix. No earlier entry deleted or rewritten.
- [ ] Changelog statements are backed by evidence. Mock, simulation and physical results are kept apart, and failures and open items are carried forward.
- [ ] Claims stay within the evidence (no physical, real-time or game-compatibility claims without proof).
