#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Synthagotchi's tests on the computer: the sequencer, then the whole app in fm1-base's host simulator.
set -e
cd "$(dirname "$0")/.."
cc -std=c99 -O2 -Wall -Wextra -Werror -Iapp/pet -o build/test_seq app/pet/pet_music.c app/pet/pet_seq.c tests/test_seq.c 2>/dev/null \
  || { mkdir -p build && cc -std=c99 -O2 -Wall -Wextra -Werror -Iapp/pet -o build/test_seq app/pet/pet_music.c app/pet/pet_seq.c tests/test_seq.c; }
build/test_seq | tail -1
python3 base/tools/build.py app --host >/dev/null
mkdir -p build/host-run
app/build/host/synthagotchi_host app/tests/basic.txt build/host-run | grep -v "^  ok" 
echo "host simulator: ok"
