// SPDX-License-Identifier: GPL-3.0-or-later
// PhoneRuntime.java's side of the phone runtime.
#include "phone/game_gles.h"
#include "phone/runtime.h"

#include <android/native_window_jni.h>

#include <cmath>
#include <string>

namespace {
using namespace flat::phone;
JavaVM* g_vm = nullptr;
jclass g_class = nullptr;
jmethodID g_vibrate_method = nullptr;

void java_vibrate(int milliseconds, int strength) {
  JNIEnv* env = nullptr;
  bool attached = false;
  if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) {
    if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
    attached = true;
  }
  if (!env) return;
  // Called between the game's own JNI calls: leave an exception of its alone.
  if (!env->ExceptionCheck()) {
    env->CallStaticVoidMethod(g_class, g_vibrate_method, jint(milliseconds), jint(strength));
    if (env->ExceptionCheck()) env->ExceptionClear();
  }
  if (attached) g_vm->DetachCurrentThread();
}

}  // namespace

#define NATIVE(type, name) \
  extern "C" __attribute__((visibility("default"))) JNIEXPORT type JNICALL Java_com_flatplay_lab_PhoneRuntime_##name

NATIVE(void, start)(JNIEnv* env, jclass type, jint width, jint height) {
  env->GetJavaVM(&g_vm);
  g_class = static_cast<jclass>(env->NewGlobalRef(type));
  g_vibrate_method = env->GetStaticMethodID(type, "vibrate", "(II)V");
  if (env->ExceptionCheck()) env->ExceptionClear();
  else set_vibrate(java_vibrate);
  set_view_size(std::uint32_t(width), std::uint32_t(height));
  if (height > 0) rig().set_aspect(float(width) / float(height));
  PHONE_LOG("phone runtime ready, %dx%d for each eye", width, height);
}
NATIVE(void, loaded)(JNIEnv* env, jclass, jstring folder) {
  const char* text = env->GetStringUTFChars(folder, nullptr);
  if (text) adapt_game_gles(text);
  env->ReleaseStringUTFChars(folder, text);
}
NATIVE(void, surface)(JNIEnv* env, jclass, jobject surface, jint width, jint height) {
  if (width > 0 && height > 0) rig().set_aspect(float(width) / float(height));
  screen().set(surface ? ANativeWindow_fromSurface(env, surface) : nullptr);
}
NATIVE(void, visible)(JNIEnv*, jclass, jboolean visible) { set_visible(visible); }
NATIVE(void, look)(JNIEnv*, jclass, jfloat yaw, jfloat pitch) { rig().look(yaw, pitch); }
NATIVE(void, button)(JNIEnv*, jclass, jint source, jint button, jfloat value) {
  rig().button(Source(source), Button(button), value);
}
NATIVE(void, stick)(JNIEnv*, jclass, jint source, jint hand, jfloat x, jfloat y) {
  rig().stick(Source(source), hand, x, y);
}
NATIVE(void, hold)(JNIEnv*, jclass, jint hand, jfloat x, jfloat y) { rig().hold(hand, x, y); }
NATIVE(void, release)(JNIEnv*, jclass, jint hand) { rig().release(hand); }
NATIVE(void, reach)(JNIEnv*, jclass, jint hand, jfloat x, jfloat y) { rig().reach(hand, x, y); }
NATIVE(void, poke)(JNIEnv*, jclass, jfloat x, jfloat y) { rig().poke(x, y); }
NATIVE(void, pull)(JNIEnv*, jclass, jint hand, jfloat across, jfloat up) { rig().pull(hand, across, up); }
NATIVE(void, let)(JNIEnv*, jclass, jint hand) { rig().let(hand); }
NATIVE(void, tap)(JNIEnv*, jclass, jfloat x, jfloat y) { rig().tap(x, y); }
NATIVE(jint, playing)(JNIEnv*, jclass) { return playing(); }
NATIVE(jint, pictures)(JNIEnv*, jclass) { return jint(screen().pictures.load(std::memory_order_relaxed)); }
NATIVE(void, recenter)(JNIEnv*, jclass) { rig().recenter(); }
NATIVE(void, set)(JNIEnv*, jclass, jint setting, jfloat value) {
  rig().set(Setting(setting), value);
}
