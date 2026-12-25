#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The emulator, the guide and (when a package has been built) the installer, as files that open from disk, into OUT
# (default build/site; the Test build workflow gives site/, the folder kept in the repository):
#   OUT/NAME Emulator.html    the firmware's app in WebAssembly, the panel around it
#   OUT/NAME Guide.html       the guide, its screenshots inside
#   OUT/NAME Theme Studio.html  your drawings into a theme, sent to the FM-1 (or kept as mytheme.thm)
#   OUT/NAME Controls.html    every control live over USB, on one screen (web/control)
#   OUT/NAME.mcpb             with MCPB=1: the assistant (tools/ohmblobs-mcp), a Claude desktop extension
#   OUT/NAME Installer.html   back up and install, the firmware inside (./build.sh makes the package); Controls too
#   OUT/READ_ME_FIRST.txt     what to try                                   (NAME: brand.json)
# With Emscripten installed, fm1-base's own build is used; without it, tools/wasi/emcc (clang + a WASI C library:
# on Debian/Ubuntu apt install clang lld wasi-libc libclang-rt-18-dev-wasm32). Subtract 101's way.
set -e
cd "$(dirname "$0")/.."
OUT="${OUT:-build/site}"
NAME="$(tools/brand_get.py name)"
SLUG="$(tools/brand_get.py slug)"
mkdir -p "$OUT"
if ! command -v emcc >/dev/null 2>&1; then
    PATH="$PWD/tools/wasi:$PATH"
    export PATH
fi
python3 tools/brand.py
python3 base/tools/build.py app --web
node tests/web/emu_smoke.mjs app/build/emu/app.wasm
python3 tools/make_emulator.py app/build/emu/app.wasm "$OUT/$NAME Emulator.html"
python3 base/tools/build.py app --host >/dev/null
mkdir -p build/shots docs/img
"app/build/host/${SLUG}_host" app/tests/screens.txt build/shots >/dev/null
for f in build/shots/screen-*.png; do         # (not the ones other scripts make: bounce.txt's stars, awards.txt's, ...)
    case "$(basename "$f")" in screen-bounce.png|screen-trophy.png|screen-you-play.png|screen-event-*|screen-settings.png|screen-sounds.png|screen-sounds-mix.png|screen-harmony.png|screen-walk.png|screen-sandwich.png|screen-field-guide.png|screen-clock.png|screen-talk.png) continue ;; esac
    cp "$f" docs/img/
done
python3 tools/make_guide.py docs/guide.html "$OUT/$NAME Guide.html"
python3 tools/make_studio.py "$OUT/$NAME Theme Studio.html"
node tools/make_controls.mjs app/build/emu/app.wasm --check
python3 tools/make_controls_page.py "$OUT/$NAME Controls.html"
node tools/ohmblobs-mcp/make_guide_json.mjs --check
[ "${MCPB:-0}" = 1 ] && tools/make_mcpb.sh "$OUT/$NAME.mcpb"   # the assistant, for the Claude desktop app (needs npm)
tools/make_kit.sh "$OUT/$NAME Theme Kit.zip"
if [ -f "app/build/$SLUG.fwsc" ]; then
    python3 tools/make_installer.py "app/build/$SLUG.fwsc" "$OUT"
fi
v=$(sed -n 's/#define APP_VERSION "\(.*\)"/\1/p' app/app.h)
b="$(date '+%-d %b %Y') from $(git rev-parse --short HEAD 2>/dev/null || echo local)"
sed -e "s/{{VERSION}}/$v/" -e "s/{{BUILD}}/$b/" -e "s/{{NAME}}/$NAME/g" web/READ_ME_FIRST.txt > "$OUT/READ_ME_FIRST.txt"
echo "$OUT/: $(ls "$OUT" | tr '\n' ' ')"
