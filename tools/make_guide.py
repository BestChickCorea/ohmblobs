#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The guide as one file: docs/guide.html with its images (docs/img) inside as data URIs, and the names (brand.json)
and version filled in. From Subtract 101's tools/make_guide.py (MPL-2.0).
    tools/make_guide.py docs/guide.html "site/NAME Guide.html"
Environment: FW_VERSION, FW_EMU_URL (default "NAME Emulator.html", beside it), FW_STUDIO_URL, FW_INSTALL_URL."""
import base64
import datetime
import json
import os
import re
import subprocess
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from brand_style import styled  # noqa: E402  (web/ohm.css: the same look on every page)

root = Path(__file__).resolve().parent.parent
brand = json.loads((root / "brand.json").read_text())
name = brand["name"]
src = Path(sys.argv[1] if len(sys.argv) > 1 else root / "docs/guide.html")
out = Path(sys.argv[2] if len(sys.argv) > 2 else root / f"site/{name} Guide.html")
version = os.environ.get("FW_VERSION") or re.search(r'#define APP_VERSION "([^"]+)"', (root / "app/app.h").read_text()).group(1)
emu = os.environ.get("FW_EMU_URL", f"{name} Emulator.html")
install = os.environ.get("FW_INSTALL_URL", re.search(r'(?m)^install = "([^"]*)"', (root / "app/fm1.toml").read_text()).group(1))
commit = subprocess.run(["git", "-C", str(root), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
build = f"built {datetime.date.today().strftime('%-d %b %Y')} from {commit or 'local'}"

fill = {"VERSION": version, "BUILD": build, "INSTALL": install, "TOWN": brand["town"]}
for i, s in enumerate(brand["species"]):
    fill[f"S{i}"] = s["name"]
    fill[f"S{i}_KIND"] = s["kind"]
    fill[f"S{i}_LINE"] = s["line"]
for i, p in enumerate(brand["personas"]):
    fill[f"P{i}"] = p
for i, r in enumerate(brand["rooms"]):
    fill[f"R{i}"] = r
page = src.read_text().replace(f'href="{{{{NAME}}}} Emulator.html"', f'href="{emu}"')
studio = os.environ.get("FW_STUDIO_URL", f"{name} Theme Studio.html")
page = page.replace(f'href="{{{{NAME}}}} Theme Studio.html"', f'href="{studio}"')
fill["NAME"] = name
for k, v in fill.items():
    page = page.replace("{{" + k + "}}", v)
left = re.findall(r"\{\{[A-Z0-9_]+\}\}", page)
if left:
    sys.exit(f"make_guide: not filled in: {sorted(set(left))}")


def png_bytes(f):
    """the screenshot, recompressed losslessly when Pillow is here (the simulator writes them uncompressed)"""
    try:
        import io
        from PIL import Image
        im = Image.open(f).convert("RGB")
        b = io.BytesIO()
        if len(im.getcolors(256) or []) == 0:
            im.save(b, "PNG", optimize=True)
        else:
            im.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(b, "PNG", optimize=True)
        return b.getvalue()
    except Exception:
        return f.read_bytes()


def inline(m):
    f = src.parent / m.group(1)
    return f'src="data:image/png;base64,{base64.b64encode(png_bytes(f)).decode()}"'


page, n = re.subn(r'src="(img/[^"]+\.png)"', inline, page)
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(styled(page))
print(f"guide    {out} ({len(page)} bytes, {n} images inside)")
