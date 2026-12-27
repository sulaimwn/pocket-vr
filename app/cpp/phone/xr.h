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

// Not in Khronos' headers: games of early 2021 ask for the floor by this name.
#define XR_OCULUS_common_reference_spaces_SPEC_VERSION 1

#define PHONE_LOG(...) __android_log_print(ANDROID_LOG_INFO, "FlatPhone", __VA_ARGS__)
#define PHONE_WARN(...) __android_log_print(ANDROID_LOG_WARN, "FlatPhone", __VA_ARGS__)
