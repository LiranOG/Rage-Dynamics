# SPDX-License-Identifier: GPL-3.0-only
"""Version and license consistency check (PUB-01, PUB-01-PUBLISH). Offline, standard library only.

VERSION is the single canonical SemVer string. This check confirms that CMakeLists.txt derives its
numeric project version from it, and that README.md, CHANGELOG.md and docs/PROJECT_STATUS.json agree.

License: LICENSE must be the unmodified GNU GPL version 3 text, and the project must state the SPDX
identifier GPL-3.0-only (version 3 only) consistently. Structure of CHANGELOG.md is checked separately by
check_changelog.py.
"""
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPDX = "GPL-3.0-only"
# SHA-256 of https://www.gnu.org/licenses/gpl-3.0.txt (35,149 bytes, GPL version 3, 29 June 2007).
GPL3_SHA256 = "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"
SEMVER = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
                    r"(?:-((?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*)(?:\.(?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*))*))?"
                    r"(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$")


def main() -> int:
    failures = []
    raw = (ROOT / "VERSION").read_bytes()
    text = raw.decode("ascii")
    if not text.endswith("\n") or text.count("\n") != 1:
        failures.append("VERSION must contain exactly one line ending in LF")
    version = text.strip()
    match = SEMVER.match(version)
    if not match:
        failures.append(f"VERSION is not SemVer 2.0: {version!r}")
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    if 'file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" RD_VERSION_STRING' not in cmake:
        failures.append("CMakeLists.txt does not read VERSION")
    if re.search(r"project\(RageDynamics VERSION [0-9]", cmake):
        failures.append("CMakeLists.txt hard-codes a numeric project version")
    if f"`{version}`" not in (ROOT / "README.md").read_text(encoding="utf-8"):
        failures.append("README.md does not state the version")
    changelog = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    if not re.search(rf"^## \[{re.escape(version)}\]", changelog, re.M):
        failures.append("CHANGELOG.md has no section for the version")
    if "## [Unreleased]" not in changelog:
        failures.append("CHANGELOG.md has no Unreleased section")
    status = json.loads((ROOT / "docs" / "PROJECT_STATUS.json").read_text(encoding="utf-8"))
    if status.get("version") != version:
        failures.append("docs/PROJECT_STATUS.json version differs")
    license_path = ROOT / "LICENSE"
    has_license = license_path.exists()
    if not has_license:
        failures.append("LICENSE is missing")
    elif hashlib.sha256(license_path.read_bytes()).hexdigest() != GPL3_SHA256:
        failures.append("LICENSE is not the unmodified GNU GPL version 3 text")
    if status.get("license") != SPDX:
        failures.append(f"docs/PROJECT_STATUS.json license must be {SPDX}")
    if status.get("license_file_sha256") != GPL3_SHA256:
        failures.append("docs/PROJECT_STATUS.json license_file_sha256 differs from the GPL version 3 text")
    for rel in ("README.md", "CONTRIBUTING.md", "docs/PROVENANCE.md", "CHANGELOG.md"):
        doc = (ROOT / rel).read_text(encoding="utf-8")
        if SPDX not in doc:
            failures.append(f"{rel} does not state {SPDX}")
        if "GPL-3.0-or-later" in doc or "at your option) any later version" in doc:
            failures.append(f"{rel} grants or names an or-later license")
    print(f"VERSION={version} numeric={'.'.join(match.groups()[:3]) if match else '?'} "
          f"license_file={has_license} spdx={status.get('license')}")
    for failure in failures:
        print("FAIL", failure)
    print("version and license check", "FAIL" if failures else "PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
