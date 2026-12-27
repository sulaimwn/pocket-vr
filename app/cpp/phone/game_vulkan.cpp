// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/game_vulkan.h"

#if defined(__LP64__) && FLAT_LAB
#include <dlfcn.h>
#include <sys/system_properties.h>
#include <vulkan/vulkan.h>

#include <cstring>
#include <mutex>
#include <set>
#include <string>

#include "phone/imports.h"
#include "phone/xr.h"

namespace flat::phone {
namespace {
bool wanted() {
  static const bool on = [] {
    char value[PROP_VALUE_MAX]{};
    return __system_property_get("debug.flatplay.vk", value) > 0 && *value == '1';
  }();
  return on;
}
void tell(const std::string& what) {  // each thing once
  static std::mutex mutex;
  static std::set<std::string> told;
  std::lock_guard lock(mutex);
  if (told.size() < 200 && told.insert(what).second) PHONE_LOG("Vulkan: %s", what.c_str());
}
std::string listed(const char* const* names, std::uint32_t count) {
  std::string out;
  for (std::uint32_t i = 0; i < count; ++i) out += (i ? " " : "") + std::string(names[i]);
  return out;
}
void dress(VkPhysicalDeviceProperties& device) {
  tell(std::string(device.deviceName) + ", type " + std::to_string(device.deviceType));
  if (device.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) device.deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
}

VKAPI_ATTR void VKAPI_CALL properties(VkPhysicalDevice device, VkPhysicalDeviceProperties* out) {
  vkGetPhysicalDeviceProperties(device, out);
  if (out) dress(*out);
}
VKAPI_ATTR void VKAPI_CALL properties2(VkPhysicalDevice device, VkPhysicalDeviceProperties2* out) {
  vkGetPhysicalDeviceProperties2(device, out);
  if (out) dress(out->properties);
}
VKAPI_ATTR VkResult VKAPI_CALL create_instance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks* memory, VkInstance* out) {
  const auto result = vkCreateInstance(info, memory, out);
  const auto version = info->pApplicationInfo ? info->pApplicationInfo->apiVersion : 0;
  tell("an instance of " + std::to_string(VK_API_VERSION_MAJOR(version)) + "." + std::to_string(VK_API_VERSION_MINOR(version)) + " with " +
       listed(info->ppEnabledExtensionNames, info->enabledExtensionCount) + ": " + std::to_string(result));
  return result;
}
VKAPI_ATTR VkResult VKAPI_CALL create_device(VkPhysicalDevice device, const VkDeviceCreateInfo* info, const VkAllocationCallbacks* memory, VkDevice* out) {
  const auto result = vkCreateDevice(device, info, memory, out);
  tell("a device with " + listed(info->ppEnabledExtensionNames, info->enabledExtensionCount) + ": " + std::to_string(result));
  return result;
}
PFN_vkVoidFunction VKAPI_CALL get_proc(VkInstance instance, const char* name) {
  const auto real = vkGetInstanceProcAddr(instance, name);
  if (!real && instance && name) tell(std::string("there is no ") + name);
  if (real)
    if (void* const own = chosen_vulkan(name)) return reinterpret_cast<PFN_vkVoidFunction>(own);
  return real;
}
void* symbol(void* library, const char* name) {
  if (void* const own = chosen_vulkan(name)) return own;
  [[clang::musttail]] return dlsym(library, name);
}
struct Own {
  const char* name;
  void *from, *to;
};
#define OWN(name, own) {#name, reinterpret_cast<void*>(&name), reinterpret_cast<void*>(&own)}
const Own kOwn[]{OWN(vkGetInstanceProcAddr, get_proc), OWN(vkGetPhysicalDeviceProperties, properties), OWN(vkGetPhysicalDeviceProperties2, properties2),
                 OWN(vkCreateInstance, create_instance), OWN(vkCreateDevice, create_device),
                 {"vkGetPhysicalDeviceProperties2KHR", nullptr, reinterpret_cast<void*>(&properties2)}};
}  // namespace

void* chosen_vulkan(const char* name) {
  if (!wanted() || !name || std::strncmp(name, "vk", 2)) return nullptr;
  for (const auto& one : kOwn)
    if (!std::strcmp(one.name, name)) return one.to;
  return nullptr;
}
void adapt_vulkan(const GameLibrary& library) {
  if (!wanted()) return;
  for (const auto& one : kOwn)
    if (one.from) library.replace(one.name, one.from, one.to);
  library.replace("dlsym", reinterpret_cast<void*>(&dlsym), reinterpret_cast<void*>(&symbol));
}
}  // namespace flat::phone
#else
namespace flat::phone {
void adapt_vulkan(const GameLibrary&) {}
void* chosen_vulkan(const char*) { return nullptr; }
}  // namespace flat::phone
#endif
