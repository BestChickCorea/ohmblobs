#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The browser emulator as one file that opens from disk (Subtract 101's way):
#   OUT/Synthagotchi Emulator.html    the firmware's app in WebAssembly, the panel around it
#   OUT/READ_ME_FIRST.txt             what to try
# With Emscripten installed, fm1-base's own build is used; without it, tools/wasi/emcc (clang + a WASI C library:
# on Debian/Ubuntu apt install clang lld wasi-libc libclang-rt-18-dev-wasm32).
set -e
cd "$(dirname "$0")/.."
OUT="${OUT:-build/site}"
mkdir -p "$OUT"
if ! command -v emcc >/dev/null 2>&1; then
    PATH="$PWD/tools/wasi:$PATH"
    export PATH
fi
python3 base/tools/build.py app --web
node tests/web/emu_smoke.mjs app/build/emu/app.wasm
python3 tools/make_emulator.py app/build/emu/app.wasm "$OUT/Synthagotchi Emulator.html"
python3 base/tools/build.py app --host >/dev/null
mkdir -p docs/img
app/build/host/synthagotchi_host app/tests/screens.txt docs/img >/dev/null
v=$(sed -n 's/#define APP_VERSION "\(.*\)"/\1/p' app/app.h)
b="$(date '+%-d %b %Y') from $(git rev-parse --short HEAD 2>/dev/null || echo local)"
sed -e "s/{{VERSION}}/$v/" -e "s/{{BUILD}}/$b/" web/READ_ME_FIRST.txt > "$OUT/READ_ME_FIRST.txt"
echo "$OUT/: $(ls "$OUT" | tr '\n' ' ')"
