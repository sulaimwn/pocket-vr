#!/usr/bin/env bash
# Plays 32-bit games with a translator that is not published: tools/try_translator.sh <folder> <build's run> "<games>" [android]
# The folder has translator-arm64-v8a and/or translator-x86_64 in it. Its commit must be pushed to the fork, as the licence asks.
# It is kept in the draft release "trial-<commit>", which only the owner sees; delete it when the trial is over.
set -euo pipefail
HERE=sulaimwn/pocket-vr; GH=${GH:-gh}; W=$(mktemp -d); cp -r "$1"/translator-* "$W/"
NAME=trial-$(cut -d' ' -f2 "$(ls "$W"/translator-*/SOURCE.txt | head -1)" | cut -c1-12)
for one in "$W"/translator-*/; do tar --owner=0 --group=0 --numeric-owner -czf "${one%/}.tar.gz" -C "$one" .; done
files=("$W"/translator-*.tar.gz); if command -v cygpath > /dev/null; then files=(); for one in "$W"/translator-*.tar.gz; do files+=("$(cygpath -w "$one")"); done; fi
"$GH" release view "$NAME" --repo $HERE > /dev/null 2>&1 || "$GH" release create "$NAME" --repo $HERE --draft --prerelease --title "$NAME" --notes "A translator on trial. Not for players."
"$GH" release upload "$NAME" --repo $HERE --clobber "${files[@]}"
"$GH" workflow run play.yml --repo $HERE --ref "${REF:-compat}" -f run="$2" -f games="$3" -f android="${4:-arm-14}" -f translator="$NAME" -f trace="${TRACE:-}"
