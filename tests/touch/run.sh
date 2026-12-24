#!/bin/bash
# The touch controls, the button maker and their settings on this computer: the app's own classes on a stand-in for Android,
# and what they do to the real rig (TouchTest.java). From the repository's root: tests/touch/run.sh [folder for what is made]
# $RIG: the rig as a program, with its arguments behind "|", if this shell cannot build it (rig.cpp).
set -euo pipefail
out=${1:-out/touch}; here=tests/touch; app=app/java/com/flatplay/lab
rm -rf "$out"; mkdir -p "$out/android" "$out/classes"
if [ -z "${RIG:-}" ]; then
  ${CXX:-g++} -std=c++23 -O1 -I app/cpp -isystem "${OPENXR:-out/openxr/include}" $here/rig.cpp app/cpp/phone/rig.cpp app/cpp/phone/moves.cpp -o "$out/rig"
  RIG="$out/rig"
fi
awk -v out="$out/android/" '/^=== /{ if (f) close(f); f = out $2; d = f; sub(/[^\/]*$/, "", d); system("mkdir -p \"" d "\""); next } f { print > f }' $here/android.txt
javac -nowarn -Xlint:none -encoding UTF-8 -d "$out/classes" $(find "$out/android" -name '*.java') $here/*.java \
  $app/{Acts,Body,Doing,EditorActivity,Feel,Figure,Game,Layout,PadEditor,PhoneControls,PhoneSettings,Profile,Profiles,Tape,Ui}.java
java -Dfile.encoding=UTF-8 -Dstdout.encoding=UTF-8 -Drig="$RIG" -cp "$out/classes" com.flatplay.lab.TouchTest $app/PhoneRuntime.java
