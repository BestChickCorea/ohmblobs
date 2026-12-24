#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Ohmblobs's Controls page (web/control): every control live over USB, on one screen. One HTML file that opens from
disk (no downloads), and the same page as the installer's Controls tab (FM 101's and Subtract 101's way).

    tools/make_controls_page.py OUT.html       the page on its own (the site's controls/, "NAME Controls.html")
    from make_controls_page import with_controls; html = with_controls(installer_html)   the installer's second tab

Its scripts: fm1-base's web/fm1ports.js (finding FM-1s), web/control/ob.js (the messages), web/control/panel.js (the
page), as one module, with web/control/controls.json inside (what it shows before an FM-1 is connected)."""
import json
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = ROOT / "base"
CTL = ROOT / "web" / "control"
sys.path.insert(0, str(BASE / "tools"))
import make_site as ms  # noqa: E402  (fm1-base's: strip_module)
sys.path.insert(0, str(Path(__file__).resolve().parent))
from brand_style import styled  # noqa: E402

BRAND = json.loads((ROOT / "brand.json").read_text())


def one(html, what, old, new):
    if html.count(old) != 1:
        raise SystemExit(f"{what}: expected one {old!r}, found {html.count(old)}")
    return html.replace(old, new)


def controls_js():
    js = "\n".join(ms.strip_module(p.read_text(encoding="utf-8"))
                   for p in (BASE / "web" / "fm1ports.js", CTL / "ob.js", CTL / "panel.js"))
    snap = json.loads((CTL / "controls.json").read_text(encoding="utf-8"))
    snap["version"] = os.environ.get("FW_VERSION", "") or re.search(
        r'#define APP_VERSION "([^"]+)"', (ROOT / "app" / "app.h").read_text()).group(1)
    return one(js, "web/control/panel.js", "/*SNAP*/null", json.dumps(snap, separators=(",", ":")).replace("<", "\\u003c"))


def with_controls(html):
    """the installer with its Controls tab beside Install"""
    html = one(html, "installer", "</style>\n</head>", (CTL / "panel.css").read_text(encoding="utf-8") + "</style>\n</head>")
    html = one(html, "installer", "<body>\n", '<body>\n<div class="tabs" role="tablist" aria-label="This page">'
               '<button type="button" role="tab" id="tab-install" aria-selected="true">Install</button>'
               '<button type="button" role="tab" id="tab-controls" aria-selected="false" aria-controls="obc">Controls</button>'
               '</div>\n')
    return one(html, "installer", "</body>",
               '<div id="obc" role="tabpanel" aria-labelledby="tab-controls" hidden></div>\n<script type="module">\n'
               + controls_js() + "\n</script>\n</body>")


def page():
    name = BRAND["name"]
    html = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Controls · {name}</title>
<style>
html, body {{ margin: 0; }}
{(CTL / "panel.css").read_text(encoding="utf-8")}</style>
</head>
<body>
<div id="obc" role="main" aria-label="{name} Controls"></div>
<script type="module">
{controls_js()}
</script>
</body>
</html>
"""
    return styled(html)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    out = Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page(), encoding="utf-8")
    print(f"controls {out} ({out.stat().st_size // 1024} KB)")
