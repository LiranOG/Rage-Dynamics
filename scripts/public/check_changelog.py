# SPDX-License-Identifier: GPL-3.0-only
"""Structural check of CHANGELOG.md (PUB-01-PUBLISH). Offline, standard library only.

What it checks:

- there is exactly one `## [Unreleased]` section, before every release, holding a list of changes (at
  least `- No changes yet.`) or the full set of mandatory sections;
- `VERSION` has a release entry; release headings are unique, valid SemVer and newest first;
- no release is older than the first public release, so no pre-public milestone is presented as a release;
- `Pending` is used only for the `VERSION` entry; every other release has a real date, not in the future;
- every release, and a structured Unreleased section, has all mandatory engineering sections, in order,
  each non-empty, and every work package record in it has the nine record sections;
- the pre-public history lists every completed pre-public milestone, in order, each with the nine record
  sections, and contains no tag, compare link or commit hash;
- link definitions exist only for dated releases and point at this repository;
- `docs/CHANGELOG_ENTRY_TEMPLATE.md` still contains every mandatory heading.

What it cannot check: whether an entry is true or complete. Every entry needs evidence-backed review
before a version changes (see docs/RELEASE_PROCESS.md).
"""
import datetime
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPOSITORY = "https://github.com/LiranOG/Rage-Dynamics"
FIRST_PUBLIC_VERSION = "0.4.0-alpha"
UNRELEASED = "## [Unreleased]"
HISTORY = "## Pre-public development history (internal milestones, not releases)"
TEMPLATE = Path("docs") / "CHANGELOG_ENTRY_TEMPLATE.md"
RELEASE_SECTIONS = (
    "Release identity",
    "Executive summary and scope",
    "Added",
    "Changed",
    "Fixed",
    "Removed",
    "Deprecated",
    "Security",
    "Architecture, mathematics and algorithms",
    "Interfaces and compatibility",
    "Verification and evidence",
    "Performance and resource use",
    "Safety, security and limitations",
    "Release and distribution",
    "Work package records",
)
IDENTITY_FIELDS = ("Version", "Date", "Previous version", "Status", "Work packages")
RECORD_SECTIONS = (
    "Objective and scope",
    "Delivered work",
    "Interfaces, data and files",
    "Defects, findings and corrections",
    "Verification",
    "Measurements",
    "Safety and authorization",
    "Limitations and carried items",
    "Gate result",
)
PRE_PUBLIC_MILESTONES = ("P00", "P01-WP01", "P01-WP02", "P01-WP03", "REF-01", "P01-WP03-R", "FFB-01",
                         "FFB-01-AUDIT", "FFB-02", "FFB-03", "PUB-01", "PUB-01-PUBLISH")
SEMVER = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
                    r"(?:-((?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*)(?:\.(?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*))*))?"
                    r"(?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$")
RELEASE_HEADING = re.compile(r"^## \[(?P<version>[^\]]+)\] - (?P<date>\d{4}-\d{2}-\d{2}|Pending)$")
LINK_DEFINITION = re.compile(r"^\[(?P<label>[^\]]+)\]:\s*(?P<url>\S+)\s*$")
RECORD_HEADING = re.compile(r"^(?P<id>[A-Z][A-Z0-9]*(?:-[A-Z0-9]+)*) — .+ \((?:started )?\d{4}-\d{2}-\d{2}\)$")
TAG_REFERENCE = re.compile(r"\bv\d+\.\d+\.\d+")
COMMIT_HASH = re.compile(r"\b[0-9a-f]{40}\b")


def semver_key(version):
    """Sort key implementing SemVer 2.0 precedence (build metadata ignored)."""
    match = SEMVER.match(version)
    core = tuple(int(match.group(i)) for i in (1, 2, 3))
    pre = match.group(4)
    if pre is None:
        return core, (1,)
    parts = []
    for item in pre.split("."):
        parts.append((0, int(item), "") if item.isdigit() else (1, 0, item))
    return core, (0, tuple(parts), len(parts))


def _sections(lines, start, end, prefix):
    """Return [(title, first_line, last_line_exclusive)] of headings with this exact prefix."""
    found = [(i, lines[i][len(prefix):]) for i in range(start, end) if lines[i].startswith(prefix)]
    out = []
    for k, (i, title) in enumerate(found):
        stop = found[k + 1][0] if k + 1 < len(found) else end
        out.append((title, i, stop))
    return out


def _has_content(lines, start, end):
    return any(line.strip() and not line.startswith("#") for line in lines[start + 1:end])


def _check_records(lines, start, end, level, where, failures):
    """Check work package records: headings at `level`, each with RECORD_SECTIONS one level deeper."""
    records = _sections(lines, start, end, "#" * level + " ")
    ids = []
    for title, rs, re_ in records:
        match = RECORD_HEADING.match(title)
        if not match:
            failures.append(f"{where}: record heading must read 'ID — title (YYYY-MM-DD)': {title!r}")
            continue
        ids.append(match.group("id"))
        subs = _sections(lines, rs, re_, "#" * (level + 1) + " ")
        titles = tuple(t for t, _, _ in subs)
        if titles != RECORD_SECTIONS:
            failures.append(f"{where}: record {match.group('id')} sections {list(titles)} differ from {list(RECORD_SECTIONS)}")
        for t, ss, se in subs:
            if not _has_content(lines, ss, se):
                failures.append(f"{where}: record {match.group('id')} section '{t}' is empty")
    return ids


def _check_entry(lines, start, end, where, failures):
    """Check that an entry contains RELEASE_SECTIONS in order, each non-empty."""
    subs = _sections(lines, start, end, "### ")
    titles = tuple(t for t, _, _ in subs)
    if titles != RELEASE_SECTIONS:
        failures.append(f"{where}: sections {list(titles)} differ from the mandatory {list(RELEASE_SECTIONS)}")
    for title, ss, se in subs:
        if not _has_content(lines, ss, se):
            failures.append(f"{where}: section '{title}' is empty")
        if title == "Release identity":
            block = "\n".join(lines[ss:se])
            for field in IDENTITY_FIELDS:
                if not re.search(rf"^\| {re.escape(field)} \|", block, re.M):
                    failures.append(f"{where}: release identity lacks the '{field}' row")
        if title == "Work package records":
            _check_records(lines, ss, se, 4, f"{where} work package records", failures)


def check(text, version, template_text, today):
    failures = []
    if "\r" in text:
        failures.append("CHANGELOG.md must use LF line endings")
    lines = text.split("\n")
    h2 = [(i, line) for i, line in enumerate(lines) if line.startswith("## ")]
    h2_index = [i for i, _ in h2]

    def section_end(i):
        later = [j for j in h2_index if j > i]
        return later[0] if later else len(lines)

    if not SEMVER.match(version):
        failures.append(f"VERSION is not SemVer: {version!r}")
        return failures

    unreleased = [i for i, line in h2 if line == UNRELEASED]
    if len(unreleased) != 1:
        failures.append(f"expected exactly one '{UNRELEASED}' heading, found {len(unreleased)}")

    releases = []
    for i, line in h2:
        if line.startswith("## [") and line != UNRELEASED:
            match = RELEASE_HEADING.match(line)
            if not match:
                failures.append(f"line {i + 1}: malformed release heading {line!r} (use '## [x.y.z] - YYYY-MM-DD' or '- Pending')")
                continue
            if not SEMVER.match(match.group("version")):
                failures.append(f"line {i + 1}: release version is not SemVer: {match.group('version')!r}")
                continue
            releases.append((i, match.group("version"), match.group("date")))

    if unreleased:
        u = unreleased[0]
        if any(i < u for i, _, _ in releases):
            failures.append("the Unreleased section must come before every release")
        u_end = section_end(u)
        if any(lines[k].startswith("### ") for k in range(u + 1, u_end)):
            _check_entry(lines, u, u_end, "Unreleased", failures)
        elif not any(lines[k].startswith("- ") for k in range(u + 1, u_end)):
            failures.append("the Unreleased section is empty; list the changes, or write '- No changes yet.'")

    versions = [v for _, v, _ in releases]
    for v in sorted({v for v in versions if versions.count(v) > 1}):
        failures.append(f"release {v} appears more than once")
    if version not in versions:
        failures.append(f"no release entry for VERSION {version}")
    keys = [semver_key(v) for v in versions]
    if keys != sorted(keys, reverse=True) or len(set(keys)) != len(keys):
        failures.append("releases must be listed newest first, by SemVer precedence")
    for i, v, d in releases:
        where = f"release {v}"
        if semver_key(v) < semver_key(FIRST_PUBLIC_VERSION):
            failures.append(f"{where}: older than the first public release {FIRST_PUBLIC_VERSION}; pre-public milestones are not releases")
        if d == "Pending":
            if v != version:
                failures.append(f"{where}: only the VERSION entry ({version}) may be Pending")
        else:
            try:
                when = datetime.date.fromisoformat(d)
            except ValueError:
                failures.append(f"{where}: invalid date {d}")
            else:
                if when > today:
                    failures.append(f"{where}: date {d} is in the future")
        _check_entry(lines, i, section_end(i), where, failures)
    dated = [v for _, v, d in releases if d != "Pending"]
    if any(d == "Pending" for _, _, d in releases) and versions and releases[0][2] != "Pending":
        failures.append("a Pending release must be the newest entry")

    history = [i for i, line in h2 if line == HISTORY]
    if len(history) != 1:
        failures.append(f"expected exactly one '{HISTORY}' heading, found {len(history)}")
    else:
        h = history[0]
        if any(i > h for i, _, _ in releases) or (unreleased and unreleased[0] > h):
            failures.append("the pre-public history must follow every release entry")
        h_end = section_end(h)
        ids = _check_records(lines, h, h_end, 3, "pre-public history", failures)
        missing = [m for m in PRE_PUBLIC_MILESTONES if m not in ids]
        if missing:
            failures.append(f"pre-public history lacks milestones: {missing}")
        if ids != list(PRE_PUBLIC_MILESTONES):
            failures.append(f"pre-public milestones must appear once each, in order {list(PRE_PUBLIC_MILESTONES)}; found {ids}")
        # Link definitions conventionally sit at the end of the file, after the history; skip them here.
        block = "\n".join(line for line in lines[h:h_end] if not LINK_DEFINITION.match(line))
        for pattern, label in ((TAG_REFERENCE, "tag reference"), (COMMIT_HASH, "commit hash")):
            for match in pattern.finditer(block):
                failures.append(f"pre-public history contains a {label}: {match.group(0)!r}")
        for needle in ("/releases/tag/", "/compare/"):
            if needle in block:
                failures.append(f"pre-public history contains a release link ({needle})")

    for line in lines:
        match = LINK_DEFINITION.match(line)
        if not match:
            continue
        label, url = match.group("label"), match.group("url")
        if label == "Unreleased":
            if not dated:
                failures.append("[Unreleased] link defined before any release is published")
            elif url != f"{REPOSITORY}/compare/v{dated[0]}...HEAD":
                failures.append(f"[Unreleased] link must be {REPOSITORY}/compare/v{dated[0]}...HEAD")
        elif label in versions:
            if label not in dated:
                failures.append(f"[{label}] link defined for a release that is still Pending")
            elif not (url == f"{REPOSITORY}/releases/tag/v{label}" or
                      re.fullmatch(re.escape(REPOSITORY) + r"/compare/v[^.]+\.[^.]+\.[^.]+\S*\.\.\.v" + re.escape(label), url)):
                failures.append(f"[{label}] link must point at {REPOSITORY}/releases/tag/v{label} or a compare link")
    defined = {m.group("label") for m in map(LINK_DEFINITION.match, lines) if m}
    for v in dated:
        if v not in defined:
            failures.append(f"release {v} is published but has no link definition")
    if dated and "Unreleased" not in defined:
        failures.append("[Unreleased] link definition missing")

    if template_text is None:
        failures.append(f"{TEMPLATE.as_posix()} is missing")
    else:
        for title in RELEASE_SECTIONS:
            if f"\n### {title}\n" not in template_text:
                failures.append(f"{TEMPLATE.as_posix()} lacks '### {title}'")
        for title in RECORD_SECTIONS:
            if f"\n##### {title}\n" not in template_text:
                failures.append(f"{TEMPLATE.as_posix()} lacks '##### {title}'")
    return failures


def main():
    text = (ROOT / "CHANGELOG.md").read_bytes().decode("utf-8")
    version = (ROOT / "VERSION").read_bytes().decode("ascii").strip()
    template_path = ROOT / TEMPLATE
    template_text = template_path.read_bytes().decode("utf-8") if template_path.exists() else None
    today = datetime.datetime.now(datetime.timezone.utc).date() + datetime.timedelta(days=1)
    failures = check(text, version, template_text, today)
    print(f"VERSION={version} releases checked; pre-public milestones required={len(PRE_PUBLIC_MILESTONES)}")
    for failure in failures:
        print("FAIL", failure)
    print("changelog structure check", "FAIL" if failures else "PASS")
    print("Note: structure only. Factual accuracy needs evidence-backed review.")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
