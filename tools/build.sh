#!/usr/bin/env bash
# Builds the test app and the demo games. Needs a JDK 17+, cmake, ninja, python3 and
# an Android SDK in ANDROID_HOME (platform 36, build-tools 36, an NDK). build.sh [out]
set -euo pipefail
cd "$(dirname "$0")/.."; ROOT=$PWD; OUT=${1:-$ROOT/out}; mkdir -p "$OUT"
BT=${BUILD_TOOLS:-$ANDROID_HOME/build-tools/36.0.0}; JAR=${ANDROID_JAR:-$ANDROID_HOME/platforms/android-36/android.jar}
NDK=${ANDROID_NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | sort -V | tail -1)}
XR_TAG=release-1.1.65; XR=$OUT/openxr
[ -f "$XR/include/openxr/openxr.h" ] || { mkdir -p "$XR"; curl -fsSL "https://codeload.github.com/KhronosGroup/OpenXR-SDK/tar.gz/refs/tags/$XR_TAG" | tar xz --strip-components=1 -C "$XR"; }
cmake -S app/cpp -B "$OUT/native" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=29 -DANDROID_STL=c++_static -DOPENXR_INCLUDE="$XR/include" > "$OUT/cmake.log" || { tail -30 "$OUT/cmake.log"; exit 1; }
cmake --build "$OUT/native"
STRIP=$(ls "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip)
KEY=${FLATPLAY_KEY:-$HOME/.flatplay/dev.keystore}
[ -f "$KEY" ] || { mkdir -p "$(dirname "$KEY")"; keytool -genkeypair -keystore "$KEY" -storepass android -keypass android -alias dev -keyalg RSA -validity 10000 -dname "CN=FlatPlay test" 2>/dev/null; }
finish() { # unsigned.apk out.apk
  "$BT/zipalign" -f -P 16 4 "$1" "$1.aligned"; "$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --ks-key-alias dev --out "$2" "$1.aligned"; rm -f "$1" "$1.aligned" "$2.idsig"; }

for kind in gles vulkan; do
  W=$OUT/demo-$kind; rm -rf "$W"; mkdir -p "$W/lib/arm64-v8a"; sed "s/@SUFFIX@/$kind/g" demo/AndroidManifest.xml > "$W/AndroidManifest.xml"
  "$STRIP" -o "$W/lib/arm64-v8a/libphonegame.so" "$OUT/native/demo-$kind/libphonegame.so"
  "$BT/aapt2" link -I "$JAR" --manifest "$W/AndroidManifest.xml" -o "$W/u.apk"; (cd "$W" && zip -q -r u.apk lib); finish "$W/u.apk" "$OUT/demo-$kind.apk"
done

W=$OUT/app; rm -rf "$W"; mkdir -p "$W"/{stubs,classes,dex,made,assets,lib/arm64-v8a}
java tools/PassingPackages.java "$JAR" "$W/made/PassingPackages.java"
javac -nowarn -source 17 -target 17 -cp "$JAR" -d "$W/stubs" $(find stubs -name '*.java') 2>&1 | grep -v "^warning\|^Note\|^[0-9]* warning" || true
javac -Xlint:-options -source 17 -target 17 -cp "$JAR:$W/stubs" -d "$W/classes" $(find app/java -name '*.java') "$W/made/PassingPackages.java"
"$BT/d8" --release --min-api 29 --lib "$JAR" --classpath "$W/stubs" --output "$W/dex" $(find "$W/classes" -name '*.class')
cp "$OUT/demo-vulkan.apk" "$W/assets/demo.apk"; "$STRIP" -o "$W/lib/arm64-v8a/libopenxr_loader.so" "$OUT/native/libopenxr_loader.so"
MANIFEST=app/AndroidManifest.xml
if [ "${LAB:-1}" = 1 ]; then # the test build may also do what a store build may not
  sed 's#<uses-feature android:glEsVersion#<uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />\n    &#' "$MANIFEST" > "$W/AndroidManifest.xml"; MANIFEST=$W/AndroidManifest.xml; fi
"$BT/aapt2" link -I "$JAR" --manifest "$MANIFEST" -A "$W/assets" -o "$W/u.apk"
(cd "$W/dex" && zip -q ../u.apk classes*.dex); (cd "$W" && zip -q -r u.apk lib); finish "$W/u.apk" "$OUT/flatplay.apk"
ls -la "$OUT"/*.apk
