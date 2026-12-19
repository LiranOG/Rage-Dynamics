# Release process

## Versioning

- `VERSION` holds the canonical [SemVer 2.0](https://semver.org/spec/v2.0.0.html) string, for example
  `0.5.0-alpha`. CMake takes the numeric core (`0.5.0`) for `project(VERSION ...)`.
- Tags are `v` plus the version, for example `v0.5.0-alpha`, created as **annotated** tags on a verified commit.
- In `0.x`, anything may change between releases. Pre-release labels (`-alpha`, `-beta`, `-rc.N`) mark maturity.
- Milestone IDs (FFB-03, PUB-01) are not versions. Earlier milestones were never released and have no tags.

`v0.5.0-alpha` is the offline integration release. Earlier documents tentatively reserved that number for physical
FFB. Physical output, calibration, physics estimation and game integration have **no assigned version**. Each needs
its own evidence and authorization first. `v1.0.0-rc.1` and `v1.0.0` need a separate production approval.

## Alpha releases are source-only

At alpha stage a release is a tag plus release notes. GitHub's automatic source archives are the only
downloads. No executables, drivers, installers, game adapters or hardware-ready packages are published.
CI build outputs are diagnostics and are not offered as downloads.

## Changelog policy

This policy is a permanent project requirement. It applies to every work package, every version change and
every release, up to `v1.0.0`, through production, and in later maintenance.

1. **One record per work package.** Every accepted work package adds a record under `## [Unreleased]`, in
   *Work package records*. The record has nine sections: objective and scope; delivered work; interfaces,
   data and files; defects, findings and corrections; verification; measurements; safety and
   authorization; limitations and carried items; gate result. A material fix outside a work package adds
   an itemized entry. Use [CHANGELOG_ENTRY_TEMPLATE.md](CHANGELOG_ENTRY_TEMPLATE.md).
2. **Unreleased is always maintained.** It is updated even when no release is planned. When there is
   nothing to record, it holds `- No changes yet.`
3. **Mandatory release sections.** Every release entry has these sections, in this order:
   1. release identity;
   2. executive summary and scope;
   3. Added;
   4. Changed;
   5. Fixed;
   6. Removed;
   7. Deprecated;
   8. Security;
   9. architecture, mathematics and algorithms;
   10. interfaces and compatibility;
   11. verification and evidence;
   12. performance and resource use;
   13. safety, security and limitations;
   14. release and distribution;
   15. work package records.

   Unknown or inapplicable items say `Not applicable`, `Not run` or `Unknown`, with the reason.
4. **Promote before VERSION changes.** The complete accumulated delta in *Unreleased* becomes the new
   release entry, marked `Pending`, before `VERSION` changes. Earlier entries and the pre-public history are
   kept unchanged.
5. **No truncation and no silent edits.** Old entries are never deleted, shortened or rewritten. Corrections
   to historical facts are made in a new entry, with the evidence and a statement of what was wrong.
6. **Evidence only.**
   - No invented dates, counts, measurements, test results, features, commits, tags or releases.
   - Design is kept separate from implementation.
   - Software, mock, simulation, physical-input and physical-output evidence are kept apart, as are
     local and hosted results.
   - Failed runs stay recorded.
7. **Unresolved issues are carried forward.** An entry keeps each open finding, or links to
   [LIMITATIONS.md](LIMITATIONS.md) together with what changed. Nothing is dropped silently.
8. **No future promises.** Roadmap items do not appear among completed changes.
9. **Receipts stay outside tagged trees.** Results known only after a commit or tag, such as hosted CI
   runs, release links, archive digests and the release date, are recorded in the release notes and in a
   later forward change. A tag is never moved or rewritten to add them.
10. **Release notes link to the detailed entry.** Release notes may be short, but they must link to the
    full changelog entry. A version is never published with only a marketing summary.
11. **Checks and review.** `scripts/public/check_changelog.py` and its tests check the structure:
    - one Unreleased section;
    - an entry for `VERSION`;
    - unique release headings, newest first;
    - the mandatory sections;
    - full pre-public milestone coverage;
    - no pre-public release, tag or commit hash.

    Structure is not truth. Before a version change, a human or agent reviewer checks every new entry
    against the evidence and records that review in the work package's private record.

## GPL-3.0-only obligations

The project is licensed under GPL-3.0-only. When anyone conveys this software, including the maintainers:

- **Source releases** are the repository tree at the tag. The tree includes `LICENSE` and the notices.
- **Binary releases**, if they are ever made, must be accompanied by the Corresponding Source for the same
  version, as section 6 of the license describes. The license text and the notices must be included.
  Third-party components need their own notices.
- **Modified versions** must carry prominent notices stating what was modified, and when.
- **No added restrictions.** Safety documentation, contribution rules and release terms are guidance and
  policy, not license conditions. No release may add terms that restrict the rights the GPL grants.
- **No relicensing.** The project will not change the license, or add an "or later" grant, without a
  separate, explicit decision by all affected copyright holders. Any such change would be recorded in the
  changelog.

## Steps

1. **Freeze.** Decide the scope. Promote *Unreleased* as the changelog policy describes. Update `VERSION`,
   `docs/PROJECT_STATUS.json` and the limitation pages.
2. **Check.** On a clean clone, the following must all pass:
   - `scripts/public/build.ps1` with all presets and `-ImageAudit`;
   - `check_version.py`, `check_public_tree.py` and `source_guard.py --projection public`;
   - `check_changelog.py` and `test_check_changelog.py`.
3. **Review.** Review the full diff since the last release for privacy and provenance. Check the evidence
   behind every changelog entry. Check that the license and notices are present and consistent.
4. **CI.** The workflow on the release commit must have actually completed successfully on GitHub.
5. **Tag.** `git tag -a vX.Y.Z-label -m "RAGE DYNAMICS vX.Y.Z-label"` on the verified commit; push the tag
   normally (never force).
6. **Release.** Create a GitHub release from the tag, marked **pre-release** for any `-alpha`, `-beta` or
   `-rc` version. The notes should:
   - summarise the release and link to its detailed changelog entry;
   - list the limitations;
   - state the license;
   - state clearly that it is not a game mod, not a hardware controller and has no physical output.
7. **Verify.** On GitHub, check the release page, the tag's target commit and the source archives. Record
   the verified commit, tag, CI run and URLs in the private publication ledger. Then record the release
   date and links in `CHANGELOG.md` with a normal forward change.

If a step fails, stop and fix forward. Do not delete and recreate public tags or releases to hide a mistake.

## Future binary releases

Binaries need their own gate:

- a reproducible mapping to the source;
- the GPL-3.0-only Corresponding Source offered as section 6 of the license requires;
- checksums;
- the license and third-party notices;
- an SBOM or provenance attestation where supported;
- installation and uninstallation instructions;
- explicit safety verification.

Binaries are described as signed only if they were actually signed and the signature was verified.
