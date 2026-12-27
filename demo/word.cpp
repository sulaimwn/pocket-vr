// SPDX-License-Identifier: GPL-3.0-or-later
// What a mod changes in native code (tests/mod): the library that a mod's maker has load Frida, and a function of the game's own.
#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>

#include <cstring>

// adrenotools, which games with an emulator in them have, reads the machine code of Android's dlopen while Android loads it, and follows the
// call that it finds there: so nothing of this app's may be in front of that (ahead.cpp).
__attribute__((constructor)) static void looks_at_dlopen() {
  Dl_info about{};
  const char* const from = dladdr(reinterpret_cast<void*>(&dlopen), &about) && about.dli_fname ? about.dli_fname : "nowhere";
  __android_log_print(ANDROID_LOG_INFO, "FlatDemo", "%s, from %s", std::strstr(from, "/libdl.so") ? "dlopen is Android's own" : "FAILED dlopen is not Android's own", from);
}

extern "C" JNIEXPORT __attribute__((noinline)) jint JNICALL Java_com_flatplay_demo_unity_Start_number(JNIEnv*, jclass) { return 7; }
