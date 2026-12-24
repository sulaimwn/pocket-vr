#!/usr/bin/env bash
# Keeps a build of the translator for 32-bit games, made by the owner's fork of Venture on GitHub, as a release of
# this repository, and has the workflow use it: tools/take_translator.sh <run of the fork's "Phone translator">
# Or one made elsewhere the same way: tools/take_translator.sh <folder with translator-arm64-v8a and translator-x86_64>
set -euo pipefail
cd "$(dirname "$0")/.."
FORK=sulaimwn/Venture; HERE=sulaimwn/pocket-vr; GH=${GH:-gh}; W=$(mktemp -d)
if [ -d "$1" ]; then cp -r "$1"/translator-* "$W/"; BY="the owner's PC, with that workflow's settings"
else "$GH" run download "$1" --repo $FORK --dir "$(cygpath -w "$W" 2> /dev/null || echo "$W")" --pattern 'translator-*'; BY="https://github.com/$FORK/actions/runs/$1"; fi
COMMIT=$(cut -d' ' -f2 "$W/translator-arm64-v8a/SOURCE.txt")
[ "$COMMIT" = "$(cut -d' ' -f2 "$W/translator-x86_64/SOURCE.txt")" ] || { echo "two different builds"; exit 1; }
for abi in arm64-v8a x86_64; do tar --owner=0 --group=0 --numeric-owner -czf "$W/translator-$abi.tar.gz" -C "$W/translator-$abi" .; done
"$GH" release create "translator-$COMMIT" --repo $HERE --prerelease --title "Translator ${COMMIT:0:7}" \
  --notes "Built from https://github.com/$FORK/tree/$COMMIT by $BY" "$W"/translator-*.tar.gz
sed -i "s/^  TRANSLATOR_COMMIT: .*/  TRANSLATOR_COMMIT: $COMMIT/" .github/workflows/build.yml
echo "$COMMIT"
