#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The tests on the computer: the sequencer's, then the whole app in fm1-base's host simulator, every script in
# app/tests but screens.txt (the guide's pictures). LIFE=0 skips life.txt (25 simulated minutes; ~15 s).
set -e
cd "$(dirname "$0")/.."
SLUG="$(tools/brand_get.py slug)"
mkdir -p build
cc -std=c99 -O2 -Wall -Wextra -Werror -Iapp/pet -o build/test_seq app/pet/pet_music.c app/pet/pet_seq.c tests/test_seq.c
build/test_seq | tail -1
cc -std=c99 -O2 -Wall -Wextra -Werror -Iapp/pet -Ibase/include -o build/test_voice app/pet/pet_voice.c tests/test_voice.c -lm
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
[ -f app/build/emu/app.wasm ] && node tests/web/emu_smoke.mjs app/build/emu/app.wasm | tail -1
exit $fail
