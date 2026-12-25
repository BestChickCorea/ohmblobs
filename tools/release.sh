#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Make a release: tools/release.sh X.Y.Z
#   1. checks the version (X.Y.Z, each 0-99; an optional -suffix makes a pre-release) and that CHANGELOG.md has
#      a "## [X.Y.Z]" entry, and that nothing is left uncommitted
#   2. sets APP_VERSION in app/app.h (the one place the version lives) and the README's status line
#   3. runs the tests (tests/run_tests.sh)
#   4. commits "Release X.Y.Z" and tags it vX.Y.Z (annotated)
#   5. builds the release into build/release/X.Y.Z/: the emulator and guide (anywhere), the source zip, and with the JieLi
#      toolchain the firmware package (SLUG-X.Y.Z.fwsc, identity id_prefix + XXYYZZ) and its installer page
# Pushing the tag to GitHub (git push origin vX.Y.Z) makes the signed release there too (.github/workflows/release.yml).
set -e
cd "$(dirname "$0")/.."
v="$1"
case "$v" in
    "") echo "usage: tools/release.sh X.Y.Z"; exit 2 ;;
esac
echo "$v" | grep -Eq '^[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}(-[A-Za-z0-9]+)?$' ||
    { echo "release: $v is not X.Y.Z (each 0-99, an optional -suffix)"; exit 2; }
grep -q "^## \[$v\]" CHANGELOG.md || { echo "release: CHANGELOG.md has no '## [$v]' entry: write what changed first"; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "release: uncommitted changes: commit or stash them first"; git status --short; exit 1; }
git rev-parse -q --verify "refs/tags/v$v" >/dev/null && { echo "release: v$v is already tagged"; exit 1; }

name=$(tools/brand_get.py name)
slug=$(tools/brand_get.py slug)
sed -i.bak "s/^#define APP_VERSION \".*\"/#define APP_VERSION \"$v\"/" app/app.h && rm -f app/app.h.bak
sed -i.bak "s/Status: prototype ([^)]*)/Status: prototype ($v)/" README.md && rm -f README.md.bak
grep -q "#define APP_VERSION \"$v\"" app/app.h || { echo "release: could not set APP_VERSION"; exit 1; }

tests/run_tests.sh

git add app/app.h README.md
git commit -q -m "Release $v" || true
git tag -a "v$v" -m "$name $v"
echo "release: tagged v$v"

out="build/release/$v"
rm -rf "$out"                            # (nothing left over from an earlier try)
mkdir -p "$out"
OUT="$out" FW_VERSION="$v" MCPB=1 tools/build_web.sh >/dev/null
if ./build.sh --release "$v" >"$out/build.log" 2>&1; then
    cp "app/build/$slug-$v.fwsc" "$out/"
    for f in build/site/*Installer.html; do cp "$f" "$out/"; done   # (the folder carries the version; the pages
                                                                     # keep their names, which link to each other)
    echo "release: firmware $out/$slug-$v.fwsc and its installer page"
else
    echo "release: no firmware build here (the JieLi toolchain: base/tools/setup_toolchain.sh); see $out/build.log"
fi
# the source, fm1-base and felucca-bsp included (everything git tracks, at the tag)
{ git ls-files; git -C base ls-files | sed 's|^|base/|'; git -C base/bsp ls-files | sed 's|^|base/bsp/|'; } |
    sed "s|^|$slug-$v/|" > "$out/.files"   # (each repository's own list: some shells won't let git enter submodules)
ln -sfn "$PWD" "$out/$slug-$v"
(cd "$out" && zip -q "$slug-$v-source.zip" -@ < .files && rm -f .files "$slug-$v")
tools/release_notes.sh "$v" > "$out/RELEASE-NOTES.md"
echo "release: $out/"
ls -1 "$out"
