#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The firmware's web site, as GitHub Pages serves it, from a release package:
#   tools/make_site.sh VERSION PACKAGE [OUT]      (OUT: build/site)
#
#   index.html          the front page (app/site/landing.md)
#   install/            the web installer: fm1-base's (base/web/installer.html, Web MIDI in Chrome or Edge), which
#                       checks the package's identity and writes it, resumes a cut-off install, and offers
#                       m-bootloader after it
#   backup/             backup and restore of the U patches and settings (fm1.toml backup = true)
#   firmware/           the package (SLUG-VERSION.fwsc; brand.json), the download and what install/ writes
#   emu/                the emulator (web/emulator.html, tools/make_emulator.py): one file
#   manual/             the guide (docs/guide.html, tools/make_guide.py): one file
#   controls/           every control live over USB, on one screen (web/control); also the installer's Controls tab
#   studio/             the Theme Studio (web/theme_studio.html, tools/make_studio.py): your drawings to the FM-1
#   kit/                the theme kit (tools/make_kit.sh): templates, dot swatches, the artist's guide
#   words/              the screen reader's words files
#
# The front page, install/, backup/ and firmware/ are tools/make_site.py's, from fm1-base, as every fm1-base
# firmware's site; emu/ and manual/ are this firmware's own pages in place of its generic ones.
# PACKAGE: a release build (identity: fm1.toml id_prefix + XXYYZZ), from the release on GitHub (.github/workflows/release.yml)
# or base/tools/build.py app --release VERSION with the JieLi toolchain.
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/make_site.sh VERSION PACKAGE [OUT]}"
PKG="${2:?usage: tools/make_site.sh VERSION PACKAGE [OUT]}"
OUT="${3:-build/site}"
[ -f "$PKG" ] || { echo "make_site.sh: no package $PKG"; exit 1; }
# the emulator at this version (fm1-base's --web build, or tools/wasi/emcc without Emscripten), checked
if ! command -v emcc >/dev/null 2>&1; then
    PATH="$PWD/tools/wasi:$PATH"
    export PATH
fi
python3 base/tools/build.py app --web --release "$V"
node tests/web/emu_smoke.mjs app/build/emu/app.wasm
# fm1-base's site: the front page, the installer, the backup page, the package
python3 base/tools/make_site.py app "$PKG" "$V" "$OUT"
# the firmware's own emulator and guide, each one file, linked to each other and to the installer
export FW_VERSION="$V" FW_GUIDE_URL="../manual/" FW_EMU_URL="../emu/" FW_INSTALL_URL="../install/"
export FW_STUDIO_URL="../studio/" FW_KIT_URL="../kit/$(tools/brand_get.py slug)-theme-kit.zip"
rm -rf "$OUT/emu" "$OUT/manual" "$OUT/studio" "$OUT/kit" "$OUT/controls"
mkdir -p "$OUT/emu" "$OUT/manual" "$OUT/studio" "$OUT/kit" "$OUT/img" "$OUT/controls"
node tools/make_controls.mjs app/build/emu/app.wasm --check
python3 tools/make_controls_page.py "$OUT/controls/index.html"
python3 tools/make_emulator.py app/build/emu/app.wasm "$OUT/emu/index.html"
python3 tools/make_guide.py docs/guide.html "$OUT/manual/index.html"
python3 tools/make_studio.py "$OUT/studio/index.html"
tools/make_kit.sh "$OUT/kit/$(tools/brand_get.py slug)-theme-kit.zip"
cp docs/img/screen-home.png "$OUT/img/" 2>/dev/null || true
# the name people see on fm1-base's pages: fm1.toml's name is the build's file-safe one (SLUG in capitals); the pages
# only show it (the installer matches the package's identity, the backup page the magic)
for f in "$OUT/index.html" "$OUT/install/index.html" "$OUT/backup/index.html"; do
    [ -f "$f" ] || continue
    sed -i.bak "s/$(tools/brand_get.py slug | tr a-z A-Z)/$(tools/brand_get.py name)/g" "$f" && rm -f "$f.bak"
done
# the installer: before the first install, a full image of the FM-1 with M-Flasher (the backup page keeps the pet only)
if [ -f "$OUT/install/index.html" ]; then
    python3 - "$OUT/install/index.html" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
note = ('<p class="small mflasher"><strong>Before your first install:</strong> back up the whole FM-1 with '
        '<a href="https://github.com/jvitkauskas/m-flasher" target="_blank" rel="noopener">M-Flasher</a> '
        '(a full image of its flash), so you can always go back.</p>\n  ')
i = s.find('<p class="backup">')
if i >= 0 and "mflasher" not in s:
    s = s[:i] + note + s[i:]
    open(p, "w", encoding="utf-8").write(s)
PY
fi
# the installer: the plugin, for a DAW
[ -f "$OUT/install/index.html" ] && python3 tools/plugin_note.py "$OUT/install/index.html"
# the installer's second tab: Controls (the same page as controls/)
if [ -f "$OUT/install/index.html" ]; then
    python3 - "$OUT/install/index.html" <<'PY'
import sys
sys.path.insert(0, "tools")
from make_controls_page import with_controls
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
if 'id="obc"' not in s:
    open(p, "w", encoding="utf-8").write(with_controls(s))
PY
fi
# one look on every page (web/ohm.css): fm1-base's front, installer and backup pages too
for f in "$OUT/index.html" "$OUT/install/index.html" "$OUT/backup/index.html"; do
    [ -f "$f" ] && python3 tools/brand_style.py "$f"
done
echo "site: $OUT ($(cd "$OUT" && ls | tr '\n' ' '))"
