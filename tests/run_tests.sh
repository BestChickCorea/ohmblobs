#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The tests on the computer: the sequencer's, then the whole app in fm1-base's host simulator, every script in
# app/tests but screens.txt (the guide's pictures). LIFE=0 skips life.txt (25 simulated minutes; ~15 s).
set -e
cd "$(dirname "$0")/.."
SLUG="$(tools/brand_get.py slug)"
mkdir -p build
cc -std=c99 -O2 -DPET_TEST -Wall -Wextra -Werror -Iapp/pet -o build/test_seq app/pet/pet_music.c app/pet/pet_seq.c tests/test_seq.c
build/test_seq | tail -1
cc -std=c99 -O2 -DPET_TEST -DPLAT_HOST -Wall -Wextra -Werror -Iapp/pet -Ibase/include -o build/test_voice app/pet/pet_voice.c tests/test_voice.c -lm
build/test_voice | tail -1
python3 base/tools/build.py app --host >/dev/null 2>&1
fail=0
for t in app/tests/*.txt; do
    n=$(basename "$t" .txt)
    [ "$n" = screens ] && continue
    [ "$n" = life ] && [ "${LIFE:-1}" = 0 ] && continue
    mkdir -p "build/host-$n"
    if "app/build/host/${SLUG}_host" "$t" "build/host-$n" > "build/host-$n/log.txt" 2>&1 && ! grep -q FAIL "build/host-$n/log.txt"; then
        echo "  ok   $n ($(grep -c '^  ok' "build/host-$n/log.txt") checks)"
    else
        echo "  FAIL $n"; grep -E "FAIL|line" "build/host-$n/log.txt"; fail=1
    fi
done
# a theme of your own: sent as a computer sends it (the companion), and the browser's packer against the Python's
if python3 tests/theme_slot_test.py build/theme_slot > build/theme_slot.log 2>&1; then
    echo "  ok   theme slot ($(grep -c '^  ok' build/theme_slot.log) checks)"
else
    echo "  FAIL theme slot"; grep FAIL build/theme_slot.log; fail=1
fi
python3 tools/theme_pack.py --thm themes/sketchbook build/sketch.thm --name "My Sketch" >/dev/null
if command -v node >/dev/null 2>&1; then
    node tests/web/theme_pack_test.mjs build/sketch.thm | tail -1 | grep -q "all ok" && echo "  ok   the browser's packer" || { echo "  FAIL the browser's packer"; fail=1; }
fi
[ -f app/build/emu/app.wasm ] && command -v node >/dev/null 2>&1 && node tests/web/emu_smoke.mjs app/build/emu/app.wasm | tail -1
# the plugin (plugin/): its compile flags still the emulator's, and its core (cmake, when there is one)
tools/plugin_flags.py --check 2>/dev/null | tail -1 | grep -q "match" && echo "  ok   plugin flags" || { echo "FAIL plugin flags: run tools/plugin_flags.py"; fail=1; }
if command -v cmake >/dev/null 2>&1; then
    if cmake -S plugin -B build/plugin-core -DCMAKE_BUILD_TYPE=Release -DOB_CORE_ONLY=ON >/dev/null && cmake --build build/plugin-core --target obcore_test -j2 >/dev/null 2>&1 \
        && build/plugin-core/obcore_test | tail -1 | grep -q "all ok"; then echo "  ok   plugin core"; else echo "FAIL plugin core"; fail=1; fi
fi
# the assistant (tools/ohmblobs-mcp): its copy of the manual, and every tool against the firmware itself
node tools/ohmblobs-mcp/make_guide_json.mjs --check || fail=1
if [ -f app/build/emu/app.wasm ] && command -v node >/dev/null 2>&1; then
    if out=$(timeout 600 node tools/ohmblobs-mcp/test_mcp.mjs app/build/emu/app.wasm); then
        echo "  ok   assistant ($(echo "$out" | grep -c '^  ok') checks)"
    else
        echo "$out" | grep -E "FAIL" || echo "FAIL assistant (it took over 10 minutes)"; fail=1
    fi
fi
# the Controls page against the firmware itself, in Chrome (npm install --no-save puppeteer-core in tests/web)
if [ -f app/build/emu/app.wasm ] && command -v node >/dev/null 2>&1; then
    timeout 120 node tools/make_controls.mjs app/build/emu/app.wasm --check || { echo "FAIL controls.json check (or it took over 2 minutes)"; fail=1; }
    if [ -d tests/web/node_modules/puppeteer-core ]; then
        python3 tools/make_controls_page.py "build/ctl/$(tools/brand_get.py name) Controls.html" >/dev/null
        if out=$(timeout 300 node tests/web/controls_page.mjs "build/ctl/$(tools/brand_get.py name) Controls.html" app/build/emu/app.wasm); then
            echo "  ok   controls page ($(echo "$out" | grep -c '^  ok') checks)"
        else
            echo "$out" | grep -E "FAIL" || echo "FAIL controls page (it took over 5 minutes, or Chrome failed)"; fail=1
        fi
    else
        echo "  (no puppeteer-core in tests/web: the Controls page was not tested in Chrome)"
    fi
fi
exit $fail
