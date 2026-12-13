#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The theme kit, one zip for whoever draws: themes/_templates (the blanks with their marker dots, the dot swatches),
# themes/README.md (the artist's guide), themes/catalog.json, and the Sketchbook drawings as an example.
#   tools/make_kit.sh OUT.zip
set -e
cd "$(dirname "$0")/.."
OUTZIP="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
NAME="$(tools/brand_get.py name)"
tmp=$(mktemp -d)
kit="$tmp/$NAME Theme Kit"
mkdir -p "$kit"
cp -R themes/_templates "$kit/templates"
cp -R themes/sketchbook "$kit/example (sketchbook)"
cp themes/README.md "$kit/Artist Guide.md"
cp themes/catalog.json "$kit/catalog.json"
rm -f "$OUTZIP"
(cd "$tmp" && zip -qr "$OUTZIP" "$NAME Theme Kit")
rm -rf "$tmp"
echo "kit      $1"
