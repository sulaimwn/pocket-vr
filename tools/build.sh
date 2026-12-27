#!/usr/bin/env bash
# Builds the test app and the demo games. Needs a JDK 17+, cmake, ninja, python3, curl, zip and
# an Android SDK in ANDROID_HOME (platform 36, build-tools 36, an NDK). build.sh [out]
# TRANSLATOR: a folder with the two libraries for 32-bit games (README.md says where they come from).
set -euo pipefail
cd "$(dirname "$0")/.."; ABI=${ABI:-arm64-v8a}; ROOT=$PWD; OUT=${1:-$ROOT/out}; mkdir -p "$OUT"
BT=${BUILD_TOOLS:-$ANDROID_HOME/build-tools/36.0.0}; JAR=${ANDROID_JAR:-$ANDROID_HOME/platforms/android-36/android.jar}
NDK=${ANDROID_NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | sort -V | tail -1)}
XR_COMMIT=24a1f2b92d212501a2b1b8d30ffd53abf55fcfa8; XR=$OUT/openxr  # release-1.1.65
[ -f "$XR/include/openxr/openxr.h" ] || { mkdir -p "$XR"; curl -fsSL "https://codeload.github.com/KhronosGroup/OpenXR-SDK/tar.gz/$XR_COMMIT" | tar xz --strip-components=1 -C "$XR"; }
cmake -S app/cpp -B "$OUT/native" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DFLAT_LAB=$([ "${LAB:-1}" = 1 ] && echo ON || echo OFF) -DANDROID_ABI=$ABI -DANDROID_PLATFORM=29 -DANDROID_STL=c++_static -DOPENXR_INCLUDE="$XR/include" > "$OUT/cmake.log" || { tail -30 "$OUT/cmake.log"; exit 1; }
cmake --build "$OUT/native"
STRIP=$(ls "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip)
KEY=${FLATPLAY_KEY:-$HOME/.flatplay/dev.keystore}
# Another key would make phones refuse the update, and removing the app first loses the games.
[ -f "$KEY" ] || [ -z "${CI:-}" ] || { echo "no signing key"; exit 1; }
[ -f "$KEY" ] || { mkdir -p "$(dirname "$KEY")"; keytool -genkeypair -keystore "$KEY" -storepass android -keypass android -alias dev -keyalg RSA -validity 10000 -dname "CN=FlatPlay test" 2>/dev/null; }
finish() { # unsigned.apk out.apk
  "$BT/zipalign" -f -P 16 4 "$1" "$1.aligned"; "$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --ks-key-alias dev --out "$2" "$1.aligned"; rm -f "$1" "$1.aligned" "$2.idsig"; }

for kind in gles vulkan vrapi; do
  W=$OUT/demo-$kind; rm -rf "$W"; mkdir -p "$W/lib/$ABI"; sed "s/demo @SUFFIX@/demo$([ $kind = vulkan ] || echo " $kind")/; s/@SUFFIX@/$kind/g$([ $kind != vrapi ] || echo '; s/targetSdkVersion="32"/targetSdkVersion="23"/')" demo/AndroidManifest.xml > "$W/AndroidManifest.xml"
  "$STRIP" -o "$W/lib/$ABI/libphonegame.so" "$OUT/native/demo-$kind/libphonegame.so"
  "$BT/aapt2" link -I "$JAR" --manifest "$W/AndroidManifest.xml" -o "$W/u.apk"; (cd "$W" && zip -q -r u.apk lib); finish "$W/u.apk" "$OUT/demo-$kind.apk"
done

# The one that starts as Unity's games do. The first of its libraries is only there so that it has one.
W=$OUT/demo-unity; rm -rf "$W"; mkdir -p "$W"/{classes,dex,made,lib/$ABI}
"$BT/aapt2" compile --dir demo/unity/res -o "$W/res.zip"
"$BT/aapt2" link -I "$JAR" --manifest demo/unity/AndroidManifest.xml --java "$W/made" -o "$W/u.apk" "$W/res.zip"
javac -Xlint:-options -source 17 -target 17 -cp "$JAR" -d "$W/classes" $(find demo/unity/java "$W/made" -name '*.java')
"$BT/d8" --release --min-api 29 --lib "$JAR" --output "$W/dex" $(find "$W/classes" -name '*.class')
"$STRIP" -o "$W/lib/$ABI/libphonegame.so" "$OUT/native/demo-gles/libphonegame.so"; for lib in nsdk word; do "$STRIP" -o "$W/lib/$ABI/lib$lib.so" "$OUT/native/demo-unity/lib$lib.so"; done
(cd "$W/dex" && zip -q ../u.apk classes.dex); (cd "$W" && zip -q -r u.apk lib); finish "$W/u.apk" "$OUT/demo-unity.apk"

# The same as a store hands it out: cut into a base without code for any processor, this one's, big data, and what is another phone's.
P=$(cd "$OUT" && pwd)/demo-parts; rm -rf "$P" "$P.apks"; mkdir -p "$P"/{apks,in/lib/$ABI,in/lib/mips,in/assets/bin/Data}
sed 's/android:versionCode/android:isSplitRequired="true" android:versionCode/' demo/unity/AndroidManifest.xml > "$P/base.xml"
"$BT/aapt2" link -I "$JAR" --manifest "$P/base.xml" -o "$P/u.apk" "$W/res.zip"; (cd "$W/dex" && zip -q "$P/u.apk" classes.dex); finish "$P/u.apk" "$P/apks/base.apk"
cp "$W/lib/$ABI"/*.so "$P/in/lib/$ABI/"; echo "not for this phone" > "$P/in/lib/mips/libphonegame.so"; printf 'from a part' > "$P/in/assets/bin/Data/level"
part() { # its name, what is in it
  echo "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\" package=\"com.flatplay.demo.unity\" android:versionCode=\"7\" split=\"$1\"><application android:hasCode=\"false\" /></manifest>" > "$P/part.xml"
  "$BT/aapt2" link -I "$JAR" --manifest "$P/part.xml" -o "$P/apks/split_$1.apk"; (cd "$P/in" && zip -q -r "$P/apks/split_$1.apk" "$2"); }
part "config.${ABI//-/_}" "lib/$ABI"; part config.mips lib/mips; part levels assets
(cd "$P/apks" && zip -q -0 "$P.apks" *.apk)

W=$OUT/app; rm -rf "$W"; mkdir -p "$W"/{classes,dex,made,assets,lib/$ABI}
"$BT/aapt2" compile --dir app/res -o "$W/res.zip"
java tools/PassingPackages.java "$JAR" "$W/made/PassingPackages.java"
"$BT/aapt2" link -I "$JAR" --manifest app/AndroidManifest.xml --java "$W/made" -o "$W/none.apk" "$W/res.zip"
javac -Xlint:-options -source 17 -target 17 -cp "$JAR" -d "$W/classes" $(find app/java "$W/made" -name '*.java')
java tools/NewerTypes.java "$(dirname "$JAR")/data/api-versions.xml" 29 "$JAR" "$W/classes" "$W/newer"
"$BT/d8" --release --min-api 29 --lib "$JAR" --output "$W/dex" $(find "$W/classes" "$W/newer" -name '*.class')
cp "$OUT/demo-vulkan.apk" "$W/assets/demo.apk"; for lib in libopenxr_loader.so libvrapi.so libabsent.so libhzos_absent.so $([ "${LAB:-1}" = 1 ] && echo libahead.so); do "$STRIP" -o "$W/lib/$ABI/$lib" "$OUT/native/$lib"; done
[ -z "${TRANSLATOR:-}" ] || cp "$TRANSLATOR"/*.so "$W/lib/$ABI/"
{ # What the app shows as its licences: its own, and those of the parts it is built with.
  echo "Pocket VR is free software under the GNU General Public License, version 3 or later. The text of the licence is below."
  echo "Source of this app: https://github.com/sulaimwn/pocket-vr/tree/${GITHUB_SHA:-$(git rev-parse HEAD 2>/dev/null || echo main)}"
  echo "Some of its files are from Venture (https://github.com/Villagers654/Venture), GPL-3.0-or-later, copyright the Venture contributors; docs/provenance.md names them."
  [ -z "${TRANSLATOR:-}" ] || echo "libventure_a32.so and libventure_a32_stub.so are built from Venture, GPL-3.0-or-later, copyright the Venture contributors, the Eden Emulator Project and merryhime, changed since 22 December 2026. Source: https://github.com/$(cut -d' ' -f1 "$TRANSLATOR/SOURCE.txt")/tree/$(cut -d' ' -f2 "$TRANSLATOR/SOURCE.txt")"
  echo; cat app/notices.txt
  [ -z "${TRANSLATOR:-}" ] || { for f in 0BSD BSD-3-Clause MIT Apache-2.0; do echo; cat "$TRANSLATOR/LICENSES/$f.txt"; done; }
  echo; cat LICENSE; } > "$W/assets/licences.txt"
MANIFEST=app/AndroidManifest.xml
if [ "${LAB:-1}" = 1 ]; then # what a store build leaves out (docs/how-it-works.md)
  sed 's#<uses-feature android:glEsVersion#<uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />\n    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" android:maxSdkVersion="29" />\n    <uses-permission android:name="android.permission.FOREGROUND_SERVICE_SPECIAL_USE" />\n    &#; s#|connectedDevice"#|connectedDevice|specialUse"#; s#<application #&android:requestLegacyExternalStorage="true" #; s#<activity android:name=".GameActivity"#<activity-alias android:name=".Orders" android:targetActivity=".MainActivity" android:exported="true" android:permission="android.permission.DUMP" />\n        &#' "$MANIFEST" > "$W/AndroidManifest.xml"; MANIFEST=$W/AndroidManifest.xml; fi
BUILD=${GITHUB_RUN_NUMBER:-1}
"$BT/aapt2" link -I "$JAR" --manifest "$MANIFEST" --replace-version --version-code "$BUILD" --version-name "0.1.$BUILD" -A "$W/assets" -o "$W/u.apk" "$W/res.zip"
(cd "$W/dex" && zip -q ../u.apk classes*.dex); (cd "$W" && zip -q -r u.apk lib); finish "$W/u.apk" "$OUT/pocket-vr.apk"
CERT=$("$BT/apksigner" verify --print-certs "$OUT/pocket-vr.apk" | sed -n 's/.*SHA-256 digest: //p' | head -1); echo "signed with $CERT"
[ -z "${CI:-}" ] || [ "$CERT" = "$(tr -d '[:space:]' < tools/key.sha256)" ] || { echo "error: not the usual signing key"; exit 1; }
ls -la "$OUT"/*.apk
