#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Build the firmware with fm1-base: ./build.sh makes the package (app/build/SLUG.fwsc, SLUG from brand.json) and, from
# it, the installer page with the firmware inside (build/site/NAME Installer.html: tools/make_installer.py;
# OUT=DIR ./build.sh puts it elsewhere). The repository's site/ folder is the Test build workflow's
# (.github/workflows/test-build.yml): it rebuilds and commits it on every push to main.
# base/tools/build.py's options pass through: ./build.sh --host, ./build.sh --web, ./build.sh --release X.Y.
# Needs the JieLi toolchain and three AC79 SDK files (fm1-base's README: tools/setup_toolchain.sh).
set -e
cd "$(dirname "$0")"
python3 base/tools/build.py app "$@"
case " $* " in
    *" --host "*|*" --web "*|*" --rfm1 "*) exit 0 ;;     # (no package from these)
esac
slug=$(tools/brand_get.py slug)
pkg=app/build/$slug.fwsc                 # (a release's package carries its version: SLUG-X.Y.fwsc)
prev=
for a in "$@"; do
    [ "$prev" = --release ] && pkg="app/build/$slug-$a.fwsc"
    prev=$a
done
python3 tools/make_installer.py "$pkg" "${OUT:-build/site}"
