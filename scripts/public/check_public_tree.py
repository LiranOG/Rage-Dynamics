# SPDX-License-Identifier: GPL-3.0-only
"""Public tree hygiene check (PUB-01). Offline, standard library only, reads files only.

Fails on: device data and binary file types, symlinks, oversized files, unsafe or case-colliding paths,
local user paths, machine names, device instance paths, private keys and common token formats, email
addresses, GUIDs outside a documented allowlist, unresolved placeholders (an uppercase name in double
angle brackets), and broken relative Markdown links (including links into unpublished development
reports).

This is a guard against common mistakes, not proof that no sensitive data exists. Pattern scans have
limited coverage. Build outputs (out/, build*/) and Git metadata are skipped.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKIP_DIRS = {".git", "out", "__pycache__"}
MAX_BYTES = 512 * 1024
BANNED_SUFFIXES = {".rdp1", ".rdp2", ".jsonl", ".zip", ".7z", ".gz", ".tgz", ".exe", ".dll", ".lib", ".pdb",
                   ".obj", ".o", ".a", ".so", ".ilk", ".dmp", ".pyc", ".log", ".pem", ".key", ".pfx", ".p12",
                   ".bin", ".env"}
SAFE_PATH = re.compile(r"^[A-Za-z0-9_.\-/]+$")
AT = "@"
PATTERNS = {
    "local user path": re.compile(r"(?i)\b[A-Z]:[\\/]+Users[\\/]|/mnt/[a-z]/Users/|/home/[a-z][a-z0-9_-]*/"),
    "machine name": re.compile(r"\bDESKTOP-[A-Z0-9]{5,}\b"),
    "device instance path": re.compile(r"(?i)\b(?:USB|HID)\\{1,2}VID_"),
    "private key": re.compile(r"-----BEGIN [A-Z ]*PRIVATE " + r"KEY-----"),
    "token": re.compile(r"\b(?:gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{20,}|AKIA[0-9A-Z]{16}|"
                        r"xox[abpr]-[A-Za-z0-9-]{10,}|sk-[A-Za-z0-9]{32,})\b"),
    "assigned secret": re.compile(r"(?i)\b(?:api[_-]?key|secret|passw(?:or)?d|token)\s*[:=]\s*['\"][^'\"\s]{8,}['\"]"),
    "email address": re.compile(r"[A-Za-z0-9._%+-]+" + AT + r"[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}"),
    "unresolved placeholder": re.compile(r"<<[A-Z][A-Z0-9_]*>>"),
}
GUID = re.compile(r"(?i)\b[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\b")
# Public Windows API constant (IID_IDirectInputEffect) searched for in binaries by the historical guard.
# This file lists it once to define the allowlist.
_IID = "E7E1F7C0-88D2-11D0-9AD0-00A0C9A06E35"
GUID_ALLOWLIST = {("scripts/audit.py", _IID), ("scripts/public/check_public_tree.py", _IID)}
MD_LINK = re.compile(r"\]\(([^)\s]+)\)")


def files():
    for path in sorted(ROOT.rglob("*")):
        rel = path.relative_to(ROOT)
        if any(part in SKIP_DIRS or part.startswith("build") for part in rel.parts[:-1]) or \
                (rel.parts and rel.parts[0] in SKIP_DIRS):
            continue
        yield path, rel.as_posix()


def main() -> int:
    failures = []
    seen = {}
    count = 0
    for path, rel in files():
        if path.is_symlink():
            failures.append(f"{rel}: symbolic link")
            continue
        if path.is_dir():
            continue
        count += 1
        lower = rel.lower()
        if lower in seen:
            failures.append(f"{rel}: case collision with {seen[lower]}")
        seen[lower] = rel
        if not SAFE_PATH.match(rel) or any(p in ("", ".", "..") for p in rel.split("/")):
            failures.append(f"{rel}: unsafe path characters")
        if path.suffix.lower() in BANNED_SUFFIXES:
            failures.append(f"{rel}: forbidden file type")
        data = path.read_bytes()
        if len(data) > MAX_BYTES:
            failures.append(f"{rel}: larger than {MAX_BYTES} bytes")
        if b"\x00" in data:
            failures.append(f"{rel}: binary content")
            continue
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError:
            failures.append(f"{rel}: not UTF-8 text")
            continue
        for name, pattern in PATTERNS.items():
            for match in pattern.finditer(text):
                line = text.count("\n", 0, match.start()) + 1
                failures.append(f"{rel}:{line}: {name}")
        for match in GUID.finditer(text):
            if (rel, match.group(0).upper()) not in GUID_ALLOWLIST:
                line = text.count("\n", 0, match.start()) + 1
                failures.append(f"{rel}:{line}: GUID outside the documented allowlist")
        if path.suffix.lower() == ".md":
            for target in MD_LINK.findall(text):
                if re.match(r"(?i)^(https?:|mailto:|#)", target):
                    continue
                local = target.split("#", 1)[0]
                resolved = (path.parent / local).resolve()
                try:
                    resolved.relative_to(ROOT)
                except ValueError:
                    failures.append(f"{rel}: link leaves the repository: {target}")
                    continue
                if not resolved.exists():
                    failures.append(f"{rel}: broken link: {target}")
    print(f"files checked={count}")
    for failure in failures:
        print("FAIL", failure)
    print("public tree check", "FAIL" if failures else "PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
