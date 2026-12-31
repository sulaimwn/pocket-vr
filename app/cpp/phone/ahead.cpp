// SPDX-License-Identifier: GPL-3.0-or-later
// libahead.so: Android's calls for files under their own names, which its linker puts before Android's own for all that a game loads after
// this (-z global). Each goes on to where paths.cpp says (lead_ahead). Nothing else may be shown here, and nothing here may use one of them.
// The tool that mods are made with, for which this is, looks a name up as if the library asked in which it finds `open`: that is this one then, so Android's linker
// goes through what this one needs, which is all that a game may use of Android (CMakeLists.txt).
#include <jni.h>

#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#if defined(__aarch64__)
#define GOES_ON(at) "  hint #34\n  adrp x16, flat_table + 8 * " TEXT(at) "\n  ldr x16, [x16, #:lo12:flat_table + 8 * " TEXT(at) "]\n  br x16\n"
#elif defined(__x86_64__)
#define GOES_ON(at) "  jmpq *flat_table + 8 * " TEXT(at) "(%rip)\n"
#else
#error "for 64-bit processors alone"
#endif
#define CALL(name, at) __asm__(".text\n.p2align 4\n.globl " #name "\n.type " #name ", %function\n" #name ":\n" GOES_ON(at) ".size " #name ", . - " #name "\n");
#define LED(name) CALL(name, __COUNTER__)
#define OWN(name) CALL(name, __COUNTER__)
#define AS(name, other) CALL(name, __COUNTER__)
#define LATE(name)
#include "phone/led_calls.inc"
#undef LED
#undef OWN
#undef AS

#define LED(name) #name,
#define OWN(name) #name,
#define AS(name, other) #name,
extern "C" {
constexpr const char* flat_names[]{
#include "phone/led_calls.inc"
    nullptr};
void* flat_table[sizeof(flat_names) / sizeof(*flat_names)];
__attribute__((visibility("default"))) const char* const* flat_ahead_names() { return flat_names; }
__attribute__((visibility("default"))) void** flat_ahead_calls() { return flat_table; }

// Many mods ask for this one, which Android shows to apps only since version 12.
JavaVM* flat_vm;
__attribute__((visibility("default"))) void flat_ahead_vm(JavaVM* vm) { flat_vm = vm; }
__attribute__((visibility("default"))) jint JNI_GetCreatedJavaVMs(JavaVM** out, jsize room, jsize* count) {
  if (out && room > 0 && flat_vm) *out = flat_vm;
  if (count) *count = flat_vm ? 1 : 0;
  return JNI_OK;
}
}
