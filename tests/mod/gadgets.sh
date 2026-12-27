#!/usr/bin/env bash
# Frida's own gadgets, from its releases: gadgets.sh arm64 gadgets "17.32.3 16.7.19". For 17, whose scripts bring the bridge to Java along, the mod with it.
set -euo pipefail
mkdir -p "$2"
for v in $3; do
  curl -fsSL "https://github.com/frida/frida/releases/download/$v/frida-gadget-$v-android-$1.so.xz" | xz -d > "$2/$v.so"
  case $v in 17.*)
    [ -d bridge ] || { mkdir bridge; (cd bridge && npm init -y > /dev/null && npm install --silent frida-compile frida-java-bridge > /dev/null && npm ls --depth 0); }
    { echo "import Java from 'frida-java-bridge';"; cat "$(dirname "$0")/mod.js"; } > bridge/mod.js
    (cd bridge && npx frida-compile mod.js -o out.js -c > /dev/null); cp bridge/out.js "$2/$v.js" ;;
  esac
done
ls -la "$2"
