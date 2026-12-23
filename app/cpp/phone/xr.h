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

#define PHONE_LOG(...) __android_log_print(ANDROID_LOG_INFO, "FlatPhone", __VA_ARGS__)
#define PHONE_WARN(...) __android_log_print(ANDROID_LOG_WARN, "FlatPhone", __VA_ARGS__)
