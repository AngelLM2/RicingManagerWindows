#!/usr/bin/env python3
"""Nothing vanished from the window: every `Api` name the pages used at a git revision is still used.

    coverage.py [revision]     (HEAD by default; exit 1 when something is missing)
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UI = "apps/settings/ui"


def names(texts):
    return set(re.findall(r"\bApi\.([a-z][a-z0-9-]*)", "\n".join(texts)))


def main():
    revision = sys.argv[1] if len(sys.argv) > 1 else "HEAD"
    git = lambda *a: subprocess.run(["git", "-C", str(ROOT), *a], capture_output=True, text=True, check=True).stdout
    files = [f for f in git("ls-tree", "-r", "--name-only", revision, UI).split() if f.endswith(".slint")]
    before = names(git("show", f"{revision}:{f}") for f in files)
    now_texts = [p.read_text(encoding="utf-8") for p in (ROOT / UI).rglob("*.slint")]
    now = names(now_texts)
    api = (ROOT / UI / "api.slint").read_text(encoding="utf-8")
    declared = set(re.findall(r"(?:property <[^>]+>|callback) ([a-z][a-z0-9-]*)", api))
    missing, unused, unknown = sorted(before - now), sorted(declared - now), sorted(now - declared)
    for title, found in (("used before, not now", missing), ("declared, used by no page", unused), ("used, not declared", unknown)):
        print(f"{title}: {', '.join(found) or 'none'}")
    return 1 if missing or unknown else 0


sys.exit(main())
