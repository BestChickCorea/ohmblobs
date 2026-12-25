#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Ohmblobs.mcpb: the assistant (tools/ohmblobs-mcp) as a Claude desktop extension, its USB MIDI package with the builds for
# macOS and Windows inside. Needs node and npm. The versions are package-lock.json's.
#   tools/make_mcpb.sh OUT_FILE
set -e
cd "$(dirname "$0")/.."
OUTF="${1:?usage: tools/make_mcpb.sh OUT_FILE}"
B=build/mcpb
node tools/ohmblobs-mcp/make_mcpb.mjs $B docs/img/screen-home.png
cp tools/ohmblobs-mcp/package-lock.json $B/
(cd $B && npm ci --omit=dev --ignore-scripts --no-audit --no-fund --silent)
rm -f $B/package-lock.json $B/node_modules/.package-lock.json
find $B -exec touch -h -d '1980-01-02 00:00:00' {} + 2>/dev/null || find $B -exec touch -h -t 198001020000 {} +
mkdir -p "$(dirname "$OUTF")"
# the same files give the same bytes: one date, one order, one set of permissions
python3 -I - "$B" "$OUTF" <<'PY'
import sys, zipfile
from pathlib import Path
src, out = Path(sys.argv[1]), sys.argv[2]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for f in sorted((p for p in src.rglob("*") if p.is_file()), key=lambda p: p.relative_to(src).as_posix()):
        i = zipfile.ZipInfo(f.relative_to(src).as_posix(), (1980, 1, 2, 0, 0, 0))
        i.compress_type, i.external_attr, i.create_system = zipfile.ZIP_DEFLATED, 0o100644 << 16, 3
        z.writestr(i, f.read_bytes())
PY
echo "mcpb     $OUTF ($(wc -c < "$OUTF" | tr -d ' ') bytes)"
