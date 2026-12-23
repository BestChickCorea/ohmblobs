#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The release notes for X.Y.Z: what changed (CHANGELOG.md's entry), then what every release says: how it was built
# (the compiler, if known: BUILD-INFO.txt from the build, or $2), what was and wasn't tested on a real FM-1
# (HARDWARE-TESTED.txt, kept with the source and edited for each release), what happens to saved data, the licence.
#   tools/release_notes.sh X.Y.Z [BUILD-INFO.txt] > notes.md
set -e
cd "$(dirname "$0")/.."
v="$1"
info="$2"
[ -n "$v" ] || { echo "usage: tools/release_notes.sh X.Y.Z [BUILD-INFO.txt]" >&2; exit 2; }
awk -v v="$v" '
    $0 ~ "^## \\[" v "\\]" { on = 1; next }
    on && /^## \[/ { exit }
    on { print }
' CHANGELOG.md
echo
echo "---"
echo
echo "**Before you install:** back up your FM-1 with M-Flasher first (a full image of its flash), so you can always go back."
echo
echo "**Saved data:** your pet, awards, records and settings are kept. Saves from older versions are upgraded in"
echo "place the first time this version starts; an older version may not read a newer save, so keep"
echo "a backup (the site's Backup page) before going back."
echo
echo "**Tested:**"
if [ -f HARDWARE-TESTED.txt ]; then sed 's/^/- /' HARDWARE-TESTED.txt; else echo "- Not stated for this release."; fi
echo
echo "**Built with:**"
if [ -n "$info" ] && [ -f "$info" ]; then sed 's/^/- /' "$info"
else echo "- On GitHub by the shared FM-1 builder (zvenson/fm1-build); the compiler's version is in BUILD-INFO.txt beside the packages."
fi
echo "- fm1-base $(git -C base rev-parse --short HEAD 2>/dev/null || echo '?'), felucca-bsp $(git -C base/bsp rev-parse --short HEAD 2>/dev/null || echo '?')"
echo
echo "**Licence:** MPL-2.0 (LICENSE); fm1-base and its parts under their own licences (base/LICENSING.md)."
