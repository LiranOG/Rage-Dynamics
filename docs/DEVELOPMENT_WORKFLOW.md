# Development workflow

## Two trees

| Tree | Role |
|---|---|
| Private development tree | Where engineering work happens and where full evidence lives: reports, raw logs, captures, local state, historical archives. Never published as a whole. |
| Public repository (this one) | A curated projection: only reviewed files with recorded provenance. Not an automatic mirror. |

Changes reach this repository only through an explicit export: an allowlist of files, a privacy and
licensing review, offline builds and tests, and a maintainer-approved commit or pull request.

## Synchronization steps for each work package

1. Record the public baseline (commit and tag) the work starts from.
2. Implement and test in the development tree. Keep pre-registrations, failures and raw evidence there.
3. Review the changed files. Decide which belong in the public projection.
4. Export the allowlisted files byte for byte and log every exclusion or transformation.
5. Add the work package record to `CHANGELOG.md` under *Unreleased*, following the
   [changelog policy](RELEASE_PROCESS.md#changelog-policy): all nine record sections, evidence classes
   kept apart, failures kept and open items carried forward. Update `docs/PROJECT_STATUS.json` and the
   limitation pages. Change `VERSION` only for a release, and only after *Unreleased* has been promoted.
6. Run the privacy and provenance checks and the full offline build on a clean checkout:
   - `scripts/public/check_public_tree.py`, `check_version.py` and `source_guard.py --projection public`;
   - `check_changelog.py` and `test_check_changelog.py`.

   Then have the changelog record reviewed against the evidence.
7. Propose the exact commit message and open a pull request (or push, if the maintainer approves).
8. Record the published commit in the private publication ledger only after verifying it on GitHub.

Raw local work and new hardware code are never published automatically. Any code that could command
physical output needs its own safety and publication review before it is exported.

## License

Everything exported must be compatible with GPL-3.0-only and keep its notices. A file with unclear
provenance stays private until its provenance is cleared. The license is never changed silently.

## Branches

- `main` is the published line. Protect it when repository settings allow: changes by pull request,
  CI required.
- Feature branches: `type/short-description`.
- No force pushes, history rewrites, destructive cleans, automatic releases or automatic permission
  changes.

## Fixing mistakes

- Code or documentation errors: revert or fix through a normal pull request. History is not rewritten.
- Accidental disclosure of private data: stop, inform the maintainer privately, and rotate any affected
  credential. Deleting a commit does not undo a public copy that may already exist elsewhere.

## Dates and history

Commit dates are real commit times. Earlier milestones are documented in `CHANGELOG.md` but have no
reconstructed or backdated Git history.
