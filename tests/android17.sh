#!/usr/bin/env bash
# The test game for an emulator's own processor with a mod in it, in the two ways that are usual: tests/android17.sh <folder with the apks>.
# It has the newest Frida, whose scripts bring their half for Java along. That one is 7.0.13, because 7.1.0 crashes on Android 17 (its
# makers know, frida-java-bridge 422 on GitHub).
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
curl -fsSL -o "$work/gadget.so.xz" https://github.com/frida/frida/releases/download/17.32.3/frida-gadget-17.32.3-android-x86_64.so.xz
echo "537d186b94cbec168d1cf3505113928766a3abee3d10f75f865613e1ba2fe44a  $work/gadget.so.xz" | sha256sum -c && xz -d "$work/gadget.so.xz"
command -v patchelf > /dev/null || { sudo apt-get update -q > /dev/null; sudo apt-get install -y -q patchelf > /dev/null; }
{ echo "import Java from 'frida-java-bridge';"; cat tests/mod/mod.js; } > "$work/mod.js"
(cd "$work" && npm init -y > /dev/null && npm install frida@17.32.3 frida-compile@19.1.0 frida-java-bridge@7.0.13 | tail -3 && npx frida-compile mod.js -o out.js -c > /dev/null)
python3 tests/mod/mod.py "$1/demo-unity-x86_64.apk" "$1/mod17-needed.apk" --gadget "$work/gadget.so" --script "$work/out.js" --by libword.so --name libmod-gadget.so
python3 tests/mod/mod.py "$1/demo-unity-x86_64.apk" "$1/mod17-java.apk" --gadget "$work/gadget.so" --script "$work/out.js" --by none
