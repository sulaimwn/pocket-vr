// SPDX-License-Identifier: GPL-3.0-or-later
// OpenXR with every platform part the phone runtime serves, and its log.
#pragma once
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#define XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_TIMESPEC
#include <EGL/egl.h>
#include <android/log.h>
#include <jni.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cstdint>

// Not in Khronos' headers: games of early 2021 ask for the floor by this name.
#define XR_OCULUS_common_reference_spaces_SPEC_VERSION 1

#define PHONE_LOG(...) __android_log_print(ANDROID_LOG_INFO, "FlatPhone", __VA_ARGS__)
#define PHONE_WARN(...) __android_log_print(ANDROID_LOG_WARN, "FlatPhone", __VA_ARGS__)

namespace flat::phone {
// Whether something can lie there. Older plug-ins of Meta's leave the pointer to what follows unset: on a headset it happens to be zero, here it
// was 0x3c5. ARM leaves the topmost byte to whoever wants to mark a pointer.
inline bool leads_on(const void* next) {
  const auto at = std::uint64_t(reinterpret_cast<std::uintptr_t>(next));
  return at >= 0x10000 && at % alignof(void*) == 0 && !(at >> 48 & 0xff);
}
}  // namespace flat::phone
