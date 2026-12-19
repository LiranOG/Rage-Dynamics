# SPDX-License-Identifier: GPL-3.0-only
"""Positive and negative tests for check_changelog.py. Offline, standard library only.

Run: python -I -B scripts/public/test_check_changelog.py
The real CHANGELOG.md must pass as it is. The mutation tests start from a canonical pre-publication form
of it (only the first release, Pending, no link definitions, empty Unreleased), so they keep working after
releases are dated or added. Each negative test applies one mutation in memory and expects a specific failure.
"""
import datetime
import importlib.util
import re
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
_spec = importlib.util.spec_from_file_location("check_changelog", HERE / "check_changelog.py")
cc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(cc)

RAW = (ROOT / "CHANGELOG.md").read_bytes().decode("utf-8")


def pre_publication(text):
    """Canonical baseline for the mutation tests, derived from the current file whatever its state."""
    newest = re.search(r"(?m)^## \[\d", text).start()  # PUB-02: drop entries newer than the first release
    text = text[:newest] + text[re.search(r"(?m)^## \[0\.4\.0-alpha\] - ", text).start():]
    text = re.sub(r"(?m)^## \[0\.4\.0-alpha\] - \d{4}-\d{2}-\d{2}$", "## [0.4.0-alpha] - Pending", text)
    text = re.sub(r"(?m)^\[(?:Unreleased|\d[^\]]*)\]: \S+\n?", "", text)
    start = text.index("## [Unreleased]\n") + len("## [Unreleased]\n")
    end = text.index("\n## ", start) + 1
    text = text[:start] + "\n- No changes yet.\n\n" + text[end:]
    return text.rstrip("\n") + "\n"


TEXT = pre_publication(RAW)
CURRENT = (ROOT / "VERSION").read_bytes().decode("ascii").strip()
VERSION = cc.FIRST_PUBLIC_VERSION  # the version of the mutation baseline TEXT
TEMPLATE = (ROOT / cc.TEMPLATE).read_bytes().decode("utf-8")
TODAY = datetime.date(2027, 1, 31)
REPO = cc.REPOSITORY


def run(text=TEXT, version=VERSION, template=TEMPLATE, today=TODAY):
    return cc.check(text, version, template, today)


def replace_once(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


def release_block(text, version):
    start = text.index(f"## [{version}] - ")
    end = text.index("\n## ", start + 1) + 1
    return start, end


def published_state(text, date="2026-12-15"):
    """The current changelog as it would look after 0.4.0-alpha is dated and linked."""
    text = replace_once(text, "## [0.4.0-alpha] - Pending", f"## [0.4.0-alpha] - {date}")
    return text.rstrip("\n") + (f"\n\n[Unreleased]: {REPO}/compare/v0.4.0-alpha...HEAD\n"
                                f"[0.4.0-alpha]: {REPO}/releases/tag/v0.4.0-alpha\n")


class Positive(unittest.TestCase):
    def test_current_changelog_passes(self):
        self.assertEqual(run(RAW, version=CURRENT), [])

    def test_pre_publication_baseline_passes(self):
        self.assertEqual(run(), [])

    def test_published_state_passes(self):
        self.assertEqual(run(published_state(TEXT)), [])

    def test_next_pending_release_passes(self):
        text = published_state(TEXT)
        start, end = release_block(text, "0.4.0-alpha")
        entry = text[start:end].replace("## [0.4.0-alpha] - 2026-12-15", "## [0.5.0-alpha] - Pending")
        text = text[:start] + entry + text[start:]
        self.assertEqual(run(text, version="0.5.0-alpha"), [])

    def test_structured_unreleased_with_record_passes(self):
        start, end = release_block(TEXT, "0.4.0-alpha")
        body = TEXT[start:end].split("\n", 1)[1]
        record = "#### FFB-04 — Example record (2027-01-05)\n\n" + "".join(
            f"##### {s}\n\nText.\n\n" for s in cc.RECORD_SECTIONS)
        body = body.replace("### Work package records\n", "### Work package records\n\n" + record, 1)
        u = TEXT.index("## [Unreleased]\n")
        u_end = TEXT.index("\n## ", u + 1) + 1
        text = TEXT[:u] + "## [Unreleased]\n" + body + TEXT[u_end:]
        self.assertEqual(run(text), [])

    def test_template_has_every_heading(self):
        self.assertEqual([f for f in run() if "TEMPLATE" in f or "CHANGELOG_ENTRY_TEMPLATE" in f], [])


class Negative(unittest.TestCase):
    def expect(self, failures, pattern):
        self.assertTrue(any(re.search(pattern, f) for f in failures), f"no failure matching {pattern!r}: {failures}")

    def test_missing_unreleased(self):
        self.expect(run(replace_once(TEXT, "## [Unreleased]\n", "## Upcoming\n")), r"exactly one '## \[Unreleased\]'")

    def test_duplicate_unreleased(self):
        text = replace_once(TEXT, "## [0.4.0-alpha] - Pending", "## [Unreleased]\n\n- x\n\n## [0.4.0-alpha] - Pending")
        self.expect(run(text), r"exactly one '## \[Unreleased\]'")

    def test_empty_unreleased(self):
        self.expect(run(replace_once(TEXT, "- No changes yet.\n", "")), r"Unreleased section is empty")

    def test_missing_version_entry(self):
        self.expect(run(version="0.5.0-alpha"), r"no release entry for VERSION 0\.5\.0-alpha")

    def test_current_file_without_its_version_entry(self):
        start, end = release_block(RAW, CURRENT)
        self.expect(run(RAW[:start] + RAW[end:], version=CURRENT), rf"no release entry for VERSION {re.escape(CURRENT)}")

    def test_link_for_pending_release_after_published_one(self):
        text = published_state(TEXT)
        start, end = release_block(text, "0.4.0-alpha")
        entry = text[start:end].replace("## [0.4.0-alpha] - 2026-12-15", "## [0.5.0-alpha] - Pending")
        text = text[:start] + entry + text[start:] + f"[0.5.0-alpha]: {REPO}/compare/v0.4.0-alpha...v0.5.0-alpha\n"
        self.assertEqual(run(text, version="0.5.0-alpha"),
                         ["[0.5.0-alpha] link defined for a release that is still Pending"])

    def test_duplicate_release(self):
        start, end = release_block(TEXT, "0.4.0-alpha")
        text = TEXT[:start] + TEXT[start:end] + TEXT[start:end] + TEXT[end:]
        self.expect(run(text), r"release 0\.4\.0-alpha appears more than once")

    def test_missing_section(self):
        text = replace_once(TEXT, "### Deprecated\n\n- None.\n\n", "")
        self.expect(run(text), r"sections .* differ from the mandatory")

    def test_sections_out_of_order(self):
        text = replace_once(TEXT, "### Deprecated\n\n- None.\n\n### Security\n", "### Security\n")
        text = replace_once(text, "### Architecture, mathematics and algorithms\n",
                            "### Deprecated\n\n- None.\n\n### Architecture, mathematics and algorithms\n")
        self.expect(run(text), r"sections .* differ from the mandatory")

    def test_empty_section(self):
        self.expect(run(replace_once(TEXT, "### Deprecated\n\n- None.\n", "### Deprecated\n")), r"section 'Deprecated' is empty")

    def test_missing_identity_row(self):
        text = re.sub(r"(?m)^\| Previous version \|.*\n", "", TEXT, count=1)
        self.expect(run(text), r"release identity lacks the 'Previous version' row")

    def test_missing_milestone(self):
        start = TEXT.index("### FFB-02 — ")
        end = TEXT.index("### FFB-03 — ")
        self.expect(run(TEXT[:start] + TEXT[end:]), r"lacks milestones: \['FFB-02'\]")

    def test_milestone_order(self):
        a, b = TEXT.index("### FFB-01 — "), TEXT.index("### FFB-01-AUDIT — ")
        c = TEXT.index("### FFB-02 — ")
        text = TEXT[:a] + TEXT[b:c] + TEXT[a:b] + TEXT[c:]
        self.expect(run(text), r"must appear once each, in order")

    def test_milestone_missing_subsection(self):
        start = TEXT.index("### REF-01 — ")
        sub = TEXT.index("#### Measurements\n", start)
        nxt = TEXT.index("#### Safety and authorization\n", sub)
        self.expect(run(TEXT[:sub] + TEXT[nxt:]), r"record REF-01 sections")

    def test_fabricated_pre_public_release(self):
        fake = "## [0.3.0] - 2026-12-13\n\n" + "".join(f"### {s}\n\nx\n\n" for s in cc.RELEASE_SECTIONS)
        fake = fake.replace("### Release identity\n\nx\n", "### Release identity\n\n" + "".join(
            f"| {f} | x |\n" for f in cc.IDENTITY_FIELDS))
        start, end = release_block(TEXT, "0.4.0-alpha")
        text = TEXT[:end] + fake + TEXT[end:]
        self.expect(run(text), r"older than the first public release")

    def test_tag_reference_in_history(self):
        text = replace_once(TEXT, "#### Gate result\n\nG00 PARTIAL", "#### Gate result\n\nTagged v0.1.0. G00 PARTIAL")
        self.expect(run(text), r"pre-public history contains a tag reference")

    def test_commit_hash_in_history(self):
        text = replace_once(TEXT, "#### Gate result\n\nG00 PARTIAL", "#### Gate result\n\nCommit " + "ab" * 20 + ". G00 PARTIAL")
        self.expect(run(text), r"pre-public history contains a commit hash")

    def test_release_link_in_history(self):
        text = replace_once(TEXT, "#### Gate result\n\nG00 PARTIAL", f"#### Gate result\n\nSee {REPO}/releases/tag/x. G00 PARTIAL")
        self.expect(run(text), r"pre-public history contains a release link")

    def test_pending_on_older_release(self):
        text = published_state(TEXT)
        start, end = release_block(text, "0.4.0-alpha")
        newer = text[start:end].replace("## [0.4.0-alpha] - 2026-12-15", "## [0.5.0-alpha] - 2027-01-10")
        text = text[:start] + newer + text[start:].replace("## [0.4.0-alpha] - 2026-12-15", "## [0.4.0-alpha] - Pending", 1)
        failures = run(text, version="0.5.0-alpha", today=datetime.date(2027, 2, 1))
        self.expect(failures, r"only the VERSION entry \(0\.5\.0-alpha\) may be Pending")

    def test_future_date(self):
        text = published_state(TEXT, date="2027-03-01")  # after TODAY
        self.expect(run(text), r"date 2027-03-01 is in the future")

    def test_link_for_pending_release(self):
        text = TEXT.rstrip("\n") + f"\n\n[0.4.0-alpha]: {REPO}/releases/tag/v0.4.0-alpha\n"
        self.expect(run(text), r"link defined for a release that is still Pending")

    def test_unreleased_link_before_any_release(self):
        text = TEXT.rstrip("\n") + f"\n\n[Unreleased]: {REPO}/compare/v0.4.0-alpha...HEAD\n"
        self.expect(run(text), r"\[Unreleased\] link defined before any release is published")

    def test_published_release_without_link(self):
        text = replace_once(TEXT, "## [0.4.0-alpha] - Pending", "## [0.4.0-alpha] - 2026-12-14")
        self.expect(run(text), r"release 0\.4\.0-alpha is published but has no link definition")

    def test_wrong_repository_link(self):
        text = published_state(TEXT).replace(f"{REPO}/releases/tag/v0.4.0-alpha", "https://example.com/v0.4.0-alpha")
        self.expect(run(text), r"\[0\.4\.0-alpha\] link must point at")

    def test_releases_out_of_order(self):
        text = published_state(TEXT)
        start, end = release_block(text, "0.4.0-alpha")
        newer = text[start:end].replace("## [0.4.0-alpha] - 2026-12-15", "## [0.5.0-alpha] - Pending")
        text = text[:end] + newer + text[end:]
        self.expect(run(text, version="0.5.0-alpha"), r"newest first")

    def test_malformed_release_heading(self):
        text = replace_once(TEXT, "## [0.4.0-alpha] - Pending", "## [0.4.0-alpha] — not yet published")
        self.expect(run(text), r"malformed release heading")

    def test_history_missing(self):
        text = replace_once(TEXT, "## Pre-public development history (internal milestones, not releases)", "## History")
        self.expect(run(text), r"expected exactly one '## Pre-public development history")

    def test_template_missing_heading(self):
        self.expect(run(template=TEMPLATE.replace("\n### Security\n", "\n### Safety\n", 1)), r"lacks '### Security'")

    def test_crlf_rejected(self):
        self.expect(run(TEXT.replace("\n", "\r\n")), r"LF line endings")


if __name__ == "__main__":
    unittest.main(verbosity=2)
