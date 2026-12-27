// SPDX-License-Identifier: GPL-3.0-or-later
// What a mod changes in native code (tests/mod): the library that a mod's maker has load Frida, and a function of the game's own.
#include <jni.h>

extern "C" JNIEXPORT __attribute__((noinline)) jint JNICALL Java_com_flatplay_demo_unity_Start_number(JNIEnv*, jclass) { return 7; }
