// SPDX-License-Identifier: GPL-3.0-or-later
// PhoneRuntime.java's side of the phone runtime.
#include "phone/game_gles.h"
#include "phone/imports.h"
#include "phone/paths.h"
#include "phone/platform.h"
#include "phone/runtime.h"

#include <android/native_window_jni.h>
#include <media/NdkImageReader.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
using namespace flat::phone;
JavaVM* g_vm = nullptr;
jclass g_class = nullptr;
jmethodID g_vibrate_method = nullptr, g_refused_method = nullptr;

// A thread that was made known to Java here is forgotten when it ends.
struct Known {
  ~Known() { g_vm->DetachCurrentThread(); }
};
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

// On a thread of the game's, as above.
void java_refused(const char* request) {
  auto* env = java_env();
  if (!env || !g_refused_method || env->ExceptionCheck()) return;
  const auto text = env->NewStringUTF(request);
  if (text) env->CallStaticVoidMethod(g_class, g_refused_method, text);
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(text);
}
}  // namespace

namespace flat::phone {
JNIEnv* java_env() {
  JNIEnv* env = nullptr;
  if (!g_vm || g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_EDETACHED) return env;
  if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
  thread_local const Known known;
  return env;
}

// Everything drawn on it is taken and let go: whoever draws would wait for ever otherwise.
BlindSurface::BlindSurface(std::uint32_t width, std::uint32_t height) {
  auto* env = java_env();
  if (!env || AImageReader_newWithUsage(std::int32_t(width), std::int32_t(height), AIMAGE_FORMAT_PRIVATE,
                                        AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE, 4, &reader_) != AMEDIA_OK)
    return;
  AImageReader_ImageListener listener{nullptr, [](void*, AImageReader* reader) {
    AImage* image = nullptr;
    int fence = -1;
    if (AImageReader_acquireLatestImageAsync(reader, &image, &fence) != AMEDIA_OK) return;
    AImage_deleteAsync(image, fence);
  }};
  AImageReader_setImageListener(reader_, &listener);
  ANativeWindow* window = nullptr;  // the reader's own
  if (AImageReader_getWindow(reader_, &window) != AMEDIA_OK) return;
  const auto local = ANativeWindow_toSurface(env, window);
  surface = env->NewGlobalRef(local);
  env->DeleteLocalRef(local);
}
BlindSurface::~BlindSurface() {
  if (auto* env = surface ? java_env() : nullptr) env->DeleteGlobalRef(surface);
  if (reader_) AImageReader_delete(reader_);
}
}  // namespace flat::phone

#define NATIVE(type, name) \
  extern "C" __attribute__((visibility("default"))) JNIEXPORT type JNICALL Java_com_flatplay_lab_PhoneRuntime_##name

NATIVE(void, start)(JNIEnv* env, jclass type, jint width, jint height) {
  env->GetJavaVM(&g_vm);
  g_class = static_cast<jclass>(env->NewGlobalRef(type));
  g_vibrate_method = env->GetStaticMethodID(type, "vibrate", "(II)V");
  if (env->ExceptionCheck()) env->ExceptionClear();
  else set_vibrate(java_vibrate);
  g_refused_method = env->GetStaticMethodID(type, "refused", "(Ljava/lang/String;)V");
  if (env->ExceptionCheck()) env->ExceptionClear();
  else set_refused(java_refused);
  set_view_size(std::uint32_t(width), std::uint32_t(height));
  if (height > 0) rig().set_aspect(float(width) / float(height));
  PHONE_LOG("phone runtime ready, %dx%d for each eye", width, height);
}
NATIVE(void, loaded)(JNIEnv* env, jclass, jstring folder) {
  const char* text = env->GetStringUTFChars(folder, nullptr);
  if (text) adapt_game(text);
  env->ReleaseStringUTFChars(folder, text);
}
NATIVE(void, homes)(JNIEnv* env, jclass, jstring package, jstring outside, jstring data, jstring libraries, jboolean unreal) {
  const auto text = [env](jstring words) {
    const char* chars = words ? env->GetStringUTFChars(words, nullptr) : nullptr;
    std::string out = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(words, chars);
    return out;
  };
  set_save_folder(text(data) + "/files/meta_saves");
  set_homes({text(package), text(outside), text(data), text(libraries), bool(unreal)});
}
NATIVE(void, keep)(JNIEnv* env, jclass, jstring file) {
  const char* text = env->GetStringUTFChars(file, nullptr);
  if (text) keep_marks_in(text);
  env->ReleaseStringUTFChars(file, text);
}
NATIVE(jlong, platform)(JNIEnv*, jclass) { return reinterpret_cast<jlong>(&platform_function); }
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
NATIVE(void, begin)(JNIEnv*, jclass, jint move, jint hand) { rig().begin(Move(move), hand); }
NATIVE(jint, end)(JNIEnv*, jclass, jint move, jfloat x, jfloat y) { return rig().end(Move(move), x, y); }
NATIVE(void, drop)(JNIEnv*, jclass) { rig().drop(); }
NATIVE(void, turn)(JNIEnv*, jclass, jint hand, jfloat x, jfloat y, jfloat z) { rig().turn(hand, x, y, z); }
NATIVE(void, straighten)(JNIEnv*, jclass, jint hand) { rig().straighten(hand); }
NATIVE(jint, pad)(JNIEnv*, jclass) { return headset_pad(); }
NATIVE(void, tap)(JNIEnv*, jclass, jfloat x, jfloat y) { rig().tap(x, y); }
NATIVE(jint, playing)(JNIEnv*, jclass) { return playing(); }
NATIVE(jint, pictures)(JNIEnv*, jclass) { return jint(screen().pictures.load(std::memory_order_relaxed)); }
NATIVE(void, recenter)(JNIEnv*, jclass) { rig().recenter(); }
NATIVE(void, set)(JNIEnv*, jclass, jint setting, jfloat value) {
  rig().set(Setting(setting), value);
}
