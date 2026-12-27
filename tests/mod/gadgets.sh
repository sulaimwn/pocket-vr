#!/usr/bin/env bash
# Frida's own gadgets, from its releases: gadgets.sh arm64 gadgets "17.32.3 16.7.19". For 17, whose scripts bring the bridge to Java along, the mod with it.
set -euo pipefail
mkdir -p "$2"
for v in $3; do
  g=${v%@*}; b=latest; [ "$v" = "$g" ] || b=${v#*@}  # 17.32.3@7.0.13: with that bridge to Java; @guard: the newest with frida-java-bridge's issue 422 corrected
  curl -fsSL "https://github.com/frida/frida/releases/download/$g/frida-gadget-$g-android-$1.so.xz" | xz -d > "$2/$v.so"
  case $v in 17.*)
    rm -rf ./bridge; mkdir bridge
    (cd bridge && npm init -y > /dev/null && npm install --silent frida-compile "frida-java-bridge@$([ "$b" = guard ] && echo 7.1.0 || echo "$b")" > /dev/null && npm ls --depth 0)
    if [ "$b" = guard ]; then
      python3 - <<'GUARD'
from pathlib import Path
p = Path("bridge/node_modules/frida-java-bridge/lib/android.js"); s = p.read_text()
old = "  env.getFieldId(classRef, 'x', 'Z');\n"; assert s.count(old) == 1, s.count(old)
p.write_text(s.replace(old, "  if (env.getClassName(classRef).startsWith('[')) return;\n" + old)); print("guarded")
GUARD
    fi
    { echo "import Java from 'frida-java-bridge';"; cat "$(dirname "$0")/mod.js"; } > bridge/mod.js
    (cd bridge && npx frida-compile mod.js -o out.js -c > /dev/null); cp bridge/out.js "$2/$v.js" ;;
  esac
done
ls -la "$2"
