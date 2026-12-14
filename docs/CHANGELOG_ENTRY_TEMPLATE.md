# Changelog entry template

Copy the blocks below into [CHANGELOG.md](../CHANGELOG.md). The policy that governs them is in
[RELEASE_PROCESS.md](RELEASE_PROCESS.md#changelog-policy). `scripts/public/check_changelog.py` checks the
headings, their order and that no section is empty. It does not check that the content is true.

Rules that apply to every section:

- **Unknown values.** Write `Not applicable`, `Not run` or `Unknown`, with the reason, instead of leaving a
  section empty or estimating a value.
- **Evidence classes.** Name the class of every result: software, mock, simulation, physical input or
  physical output. A design is not an implementation. A mock or simulation result is not a hardware
  result.
- **Failures.** Keep failed runs, reruns and corrections. A later pass does not erase an earlier failure.
- **Privacy.** No private paths, device identifiers, captures, credentials or game material. Cite public
  files, or private reports by their ID.
- **Placeholders.** Replace every angle-bracket placeholder below. Delete the guidance lines.

## 1. Unreleased section with one work package record

Use this structure as soon as the first change after a release is accepted. Until then, `## [Unreleased]`
holds the single line `- No changes yet.`

```markdown
## [Unreleased]

### Release identity

| Field | Value |
|---|---|
| Version | Not yet assigned |
| Date | Not released |
| Previous version | <last published version, or None> |
| Compare link | <compare link from the last published tag to HEAD, or None> |
| Status | <alpha, beta, rc or stable intended> |
| Work packages | <IDs accepted since the last release> |

### Executive summary and scope

<What changed since the previous release, and what did not.>

### Added

- <New capability, file or check, with its public path and requirement or finding ID.>

### Changed

- <Changed behaviour, interface or document.>

### Fixed

- <Defect ID: what was wrong, how it was found, how it was fixed, which test covers it.>

### Removed

- <Removed item and why, or Not applicable.>

### Deprecated

- <Deprecated item and its replacement, or None.>

### Security

- <Security-relevant change, or None.>

### Architecture, mathematics and algorithms

<Changed subsystems, contracts, equations, units, assumptions and numerical behaviour. Mark design
separately from code.>

### Interfaces and compatibility

<API, schema, configuration and CLI changes. Supported platforms and hardware. Migration steps. Breaking
changes, or None.>

### Verification and evidence

<Configurations, actual test counts, sanitizer and CI results, failures and reruns. Keep local, hosted,
mock, simulation and physical results separate.>

### Performance and resource use

<Measurements with units, conditions, distributions and baselines, or Not run. No invented speed-ups.>

### Safety, security and limitations

<Open finding IDs, residual risks and gate states, or a link to docs/LIMITATIONS.md together with the
items that changed. Never drop an unresolved item silently.>

### Release and distribution

<Source or binary policy, reproducible build information, GPL-3.0-only Corresponding Source obligations
for any binaries, and checksums and links only when they exist.>

### Work package records

#### <WORK-PACKAGE-ID> — <Title> (<YYYY-MM-DD>)

##### Objective and scope

<Goal, authorization and boundaries.>

##### Delivered work

<Features, architecture and mathematics actually implemented. Research and design marked as such.>

##### Interfaces, data and files

<Public modules and files affected, API, schema, configuration and CLI changes, compatibility and migration.>

##### Defects, findings and corrections

<Defect and finding IDs, root cause or Unknown, fix or disposition, failed experiments kept.>

##### Verification

<Test methods and actual results, with configuration and evidence class.>

##### Measurements

<Measured values with units and conditions, or Not applicable.>

##### Safety and authorization

<What was authorized, what was not done, and the physical-output state.>

##### Limitations and carried items

<Open items, deferred work and blockers carried forward.>

##### Gate result

<Each gate and its result, for example PASS, PARTIAL, FAIL, BLOCKED or NOT_RUN, with the basis.>
```

## 2. Promoting Unreleased to a release

Do this before `VERSION` changes:

1. Replace `## [Unreleased]` with `## [<x.y.z>] - Pending`. Keep every section and every work package
   record.
2. Fill the release identity:

   ```markdown
   | Field | Value |
   |---|---|
   | Version | `<x.y.z>` |
   | Date | Pending publication |
   | Previous version | `<previous version>` |
   | Compare link | <added when the tag exists> |
   | Status | <alpha, beta, rc or stable> |
   | Work packages | <IDs> |
   ```

3. Add a new `## [Unreleased]` above it containing `- No changes yet.`
4. Update `VERSION`, `docs/PROJECT_STATUS.json` and the README status line, then run
   `python scripts/public/check_version.py` and `python scripts/public/check_changelog.py`.
5. After the release is actually published, a normal forward change records it:
   - replace `Pending` with the real date;
   - add the link definitions at the end of the file:

     ```markdown
     [Unreleased]: https://github.com/LiranOG/Rage-Dynamics/compare/v<x.y.z>...HEAD
     [<x.y.z>]: https://github.com/LiranOG/Rage-Dynamics/compare/v<previous>...v<x.y.z>
     ```

     For the first release only, use the tag link, for example
     `https://github.com/LiranOG/Rage-Dynamics/releases/tag/v0.4.0-alpha`.

Never edit a published entry to change what happened. Correct a historical fact in a new entry. Say what
was wrong and cite the evidence.
