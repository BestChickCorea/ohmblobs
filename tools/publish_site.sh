#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Publish the firmware's site (tools/make_site.sh) to GitHub Pages: the gh-pages branch of this repository, replaced
# whole (the branch holds only the generated site). As fm1-base's tools/publish_site.sh.
#   tools/publish_site.sh VERSION PACKAGE
# PACKAGE: the release's package, downloaded from the release (gh release download vVERSION -p '*.fwsc'), so the site
# offers exactly the package the release built and attested.
# GitHub Pages then serves it at https://OWNER.github.io/REPOSITORY/ (Settings > Pages: deploy from the
# gh-pages branch; a private repository needs a plan with Pages for private repositories).
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/publish_site.sh VERSION PACKAGE}"
PKG="$(cd "$(dirname "${2:?usage: tools/publish_site.sh VERSION PACKAGE}")" && pwd)/$(basename "$2")"
tools/make_site.sh "$V" "$PKG" build/site
REMOTE="$(git remote get-url origin)"
SHA="$(git rev-parse --short HEAD)"
cd build/site
rm -rf .git
git init -q -b gh-pages
git add -A
git commit -q -m "Site for $(cd ../.. && tools/brand_get.py name) $V (from $SHA)"
git push -q -f "$REMOTE" gh-pages
rm -rf .git
REPO="$(printf %s "$REMOTE" | sed -E 's#(git@github.com:|https://github.com/)##; s#\.git$##')"
gh api -X POST "repos/$REPO/pages/builds" >/dev/null 2>&1 || echo "(could not ask GitHub Pages to build: check the repository's Pages settings)"
echo "pushed the site for version $V to gh-pages"
