#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""fm1-base's companion client (base/web/fm1ports.js, base/web/companion/companion.js: ES modules) as one classic
script for pages that are one file (the Theme Studio, the emulator): window.FM1Companion = {Companion,
findCompanions, crc32, STATUS}.
    tools/bundle_companion.py  -> prints the script"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WEB = ROOT / "base" / "web"


def bundle():
    parts = []
    for f in (WEB / "fm1ports.js", WEB / "companion" / "companion.js"):
        s = f.read_text()
        s = re.sub(r"^import .*?;\s*$", "", s, flags=re.M)        # (the two are one scope here)
        s = re.sub(r"^export (const|function|class|async function|let) ", r"\1 ", s, flags=re.M)
        if "export " in re.sub(r"//.*", "", s):
            raise SystemExit(f"bundle_companion: an export left in {f}")
        parts.append(f"// ---- {f.relative_to(ROOT)} (MPL-2.0; see its header)\n" + s)
    return ("(function () {\n\"use strict\";\n" + "\n".join(parts) +
            "\nwindow.FM1Companion = { Companion, findCompanions, crc32, STATUS };\n})();\n")


if __name__ == "__main__":
    sys.stdout.write(bundle())
