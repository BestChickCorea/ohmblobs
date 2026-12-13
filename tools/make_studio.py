#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The Theme Studio page as one file: web/theme_studio.html with the packer (web/theme_pack.js), the catalog
(themes/catalog.json) and fm1-base's companion client inside; names from brand.json. Environment: FW_VERSION,
FW_KIT_URL (the theme kit: default the repository's themes/ on GitHub).
    tools/make_studio.py OUT.html"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from bundle_companion import bundle  # noqa: E402

brand = json.loads((ROOT / "brand.json").read_text())
import os  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))
from brand_style import styled  # noqa: E402  (web/ohm.css: the same look on every page)
version = os.environ.get("FW_VERSION") or re.search(r'#define APP_VERSION "([^"]+)"', (ROOT / "app" / "app.h").read_text())[1]
page = (ROOT / "web" / "theme_studio.html").read_text()
catalog = json.dumps(json.loads((ROOT / "themes" / "catalog.json").read_text()), separators=(",", ":"))
fill = {
    "{{NAME}}": brand["name"],
    "{{VERSION}}": version,
    "{{TEMPLATES}}": os.environ.get("FW_KIT_URL", f"https://github.com/{brand['repo']}/tree/main/themes"),
    "/*{{THEME_PACK_JS}}*/": (ROOT / "web" / "theme_pack.js").read_text(),
    "/*{{COMPANION_JS}}*/": bundle(),
    "/*{{CATALOG}}*/": catalog,
}
for k, v in fill.items():
    if k not in page:
        raise SystemExit(f"make_studio: {k} not in the page")
    page = page.replace(k, v)
out = Path(sys.argv[1])
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(styled(page))
print(f"studio   {out} ({len(page.encode()) // 1024} KB)")
