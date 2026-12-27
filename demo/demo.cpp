// SPDX-License-Identifier: GPL-3.0-or-later
// A small OpenXR game that draws coloured squares at known places, so a
// screenshot shows whether the phone runtime (app/cpp/phone) puts the eye,
// the hands and the layers where they belong, and logs the input it gets.
//
// Straight ahead red, right green, left blue, behind yellow, above white, a
// grey floor; the left hand magenta, the right cyan, a white point where each
// aims, and on the right an orange panel with a white upper half. On the left
// the same panel upside down, as a game that stores its rows the other way
// submits it. The right eye, which a phone never shows, is all red, and its
// picture starts before its image does, as OVRPlugin's may. Above ahead is a surface of Android's,
// green over violet. After "setprop debug.flatdemo.show cube" there is only a sky: a cube with
// orange over a colour for each side. PHONE_GAME_VULKAN picks Vulkan; without it OpenGL ES, with
// one image array for both eyes.
#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <sys/auxv.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define XR_USE_PLATFORM_ANDROID
#ifdef PHONE_GAME_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#else
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#endif
#include <jni.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "phone/math.h"

namespace {
using namespace flat::phone;
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "FlatDemo", __VA_ARGS__)
#define CHECK(expr)                                  \
  do {                                               \
    if (!(expr)) {                                   \
      LOG("failed: %s (line %d)", #expr, __LINE__);  \
      return false;                                  \
    }                                                \
  } while (0)
#define XR(expr)                                               \
  do {                                                         \
    const XrResult result_ = (expr);                           \
    if (XR_FAILED(result_)) {                                  \
      LOG("failed: %s: %d (line %d)", #expr, result_, __LINE__); \
      return false;                                            \
    }                                                          \
  } while (0)

struct Color { float r, g, b; };
struct Square { float x0, y0, x1, y1; Color color; };  // clip coordinates, y up
constexpr int kSide = 100;  // and more: the sides of a cube, as layers to draw on

PFN_xrGetInstanceProcAddr g_get;
XrInstance g_instance = XR_NULL_HANDLE;
template <class T>
T proc(const char* name) {
  PFN_xrVoidFunction f = nullptr;
  g_get(g_instance, name, &f);
  if (!f) LOG("missing %s", name);
  return reinterpret_cast<T>(f);
}
#define FN(name) const auto name = proc<PFN_##name>(#name); CHECK(name)

#ifdef PHONE_GAME_VULKAN
constexpr const char* kGraphics = XR_KHR_VULKAN_ENABLE_EXTENSION_NAME;
struct Graphics {
  VkInstance instance{};
  VkPhysicalDevice physical{};
  VkDevice device{};
  VkQueue queue{};
  VkCommandPool pool{};
  VkCommandBuffer commands{};
  VkFence fence{};
  VkRenderPass pass{};
  XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
  using Image = XrSwapchainImageVulkanKHR;
  static constexpr XrStructureType kImage = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
  static constexpr std::int64_t kFormat = VK_FORMAT_R8G8B8A8_SRGB;
  static constexpr bool kArray = false;

  static std::vector<const char*> split(std::string& text) {
    std::vector<const char*> out;
    for (char* s = std::strtok(text.data(), " "); s; s = std::strtok(nullptr, " ")) out.push_back(s);
    return out;
  }
  bool open(XrSystemId system) {
    FN(xrGetVulkanGraphicsRequirementsKHR);
    FN(xrGetVulkanInstanceExtensionsKHR);
    FN(xrGetVulkanDeviceExtensionsKHR);
    FN(xrGetVulkanGraphicsDeviceKHR);
    XrGraphicsRequirementsVulkanKHR needs{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    XR(xrGetVulkanGraphicsRequirementsKHR(g_instance, system, &needs));
    std::uint32_t size = 0;
    XR(xrGetVulkanInstanceExtensionsKHR(g_instance, system, 0, &size, nullptr));
    std::string names(size, 0);
    XR(xrGetVulkanInstanceExtensionsKHR(g_instance, system, size, &size, names.data()));
    auto list = split(names);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    create.pApplicationInfo = &app;
    create.enabledExtensionCount = std::uint32_t(list.size());
    create.ppEnabledExtensionNames = list.data();
    CHECK(vkCreateInstance(&create, nullptr, &instance) == VK_SUCCESS);
    XR(xrGetVulkanGraphicsDeviceKHR(g_instance, system, instance, &physical));
    XR(xrGetVulkanDeviceExtensionsKHR(g_instance, system, 0, &size, nullptr));
    names.assign(size, 0);
    XR(xrGetVulkanDeviceExtensionsKHR(g_instance, system, size, &size, names.data()));
    list = split(names);
    std::uint32_t families = 0, family = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, nullptr);
    std::vector<VkQueueFamilyProperties> properties(families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, properties.data());
    while (family < families && !(properties[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    CHECK(family < families);
    const float priority = 1;
    VkDeviceQueueCreateInfo queues{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queues.queueFamilyIndex = family;
    queues.queueCount = 1;
    queues.pQueuePriorities = &priority;
    VkDeviceCreateInfo made{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    made.queueCreateInfoCount = 1;
    made.pQueueCreateInfos = &queues;
    made.enabledExtensionCount = std::uint32_t(list.size());
    made.ppEnabledExtensionNames = list.data();
    CHECK(vkCreateDevice(physical, &made, nullptr, &device) == VK_SUCCESS);
    vkGetDeviceQueue(device, family, 0, &queue);
    VkCommandPoolCreateInfo pools{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pools.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pools.queueFamilyIndex = family;
    CHECK(vkCreateCommandPool(device, &pools, nullptr, &pool) == VK_SUCCESS);
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = pool;
    allocate.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(device, &allocate, &commands) == VK_SUCCESS);
    VkFenceCreateInfo fences{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CHECK(vkCreateFence(device, &fences, nullptr, &fence) == VK_SUCCESS);
    VkAttachmentDescription attachment{};
    attachment.format = VK_FORMAT_R8G8B8A8_UNORM;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &reference;
    VkRenderPassCreateInfo passes{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    passes.attachmentCount = passes.subpassCount = 1;
    passes.pAttachments = &attachment;
    passes.pSubpasses = &subpass;
    CHECK(vkCreateRenderPass(device, &passes, nullptr, &pass) == VK_SUCCESS);
    binding.instance = instance;
    binding.physicalDevice = physical;
    binding.device = device;
    binding.queueFamilyIndex = family;
    return true;
  }
  static float encoded(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }
  bool draw(const Image& image, int layer, int width, int height, Color background, const std::vector<Square>& squares) {
    VkImageViewCreateInfo views{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    views.image = image.image;
    views.viewType = VK_IMAGE_VIEW_TYPE_2D;
    // As Unity does with a Quest's sRGB images: it then encodes the colours itself.
    views.format = VK_FORMAT_R8G8B8A8_UNORM;
    views.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, std::uint32_t(layer >= kSide ? layer - kSide : 0), 1};
    VkImageView view{};
    CHECK(vkCreateImageView(device, &views, nullptr, &view) == VK_SUCCESS);
    VkFramebufferCreateInfo buffers{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    buffers.renderPass = pass;
    buffers.attachmentCount = buffers.layers = 1;
    buffers.pAttachments = &view;
    buffers.width = std::uint32_t(width);
    buffers.height = std::uint32_t(height);
    VkFramebuffer framebuffer{};
    CHECK(vkCreateFramebuffer(device, &buffers, nullptr, &framebuffer) == VK_SUCCESS);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(commands, &begin);
    VkClearValue clear{{{encoded(background.r), encoded(background.g), encoded(background.b), 1}}};
    VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    render.renderPass = pass;
    render.framebuffer = framebuffer;
    render.renderArea.extent = {std::uint32_t(width), std::uint32_t(height)};
    render.clearValueCount = 1;
    render.pClearValues = &clear;
    vkCmdBeginRenderPass(commands, &render, VK_SUBPASS_CONTENTS_INLINE);
    for (const auto& s : squares) {
      const auto px = [&](float v) { return std::clamp(int((v + 1) / 2 * width), 0, width); };
      const auto py = [&](float v) { return std::clamp(int((1 - v) / 2 * height), 0, height); };  // row 0 on top
      const int x = px(s.x0), y = py(s.y1), w = px(s.x1) - x, h = py(s.y0) - y;
      if (w <= 0 || h <= 0) continue;
      const VkClearAttachment color{VK_IMAGE_ASPECT_COLOR_BIT, 0, {{{encoded(s.color.r), encoded(s.color.g), encoded(s.color.b), 1}}}};
      const VkClearRect rect{{{x, y}, {std::uint32_t(w), std::uint32_t(h)}}, 0, 1};
      vkCmdClearAttachments(commands, 1, &color, 1, &rect);
    }
    vkCmdEndRenderPass(commands);
    vkEndCommandBuffer(commands);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    CHECK(vkQueueSubmit(queue, 1, &submit, fence) == VK_SUCCESS);
    vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
    vkResetFences(device, 1, &fence);
    vkDestroyFramebuffer(device, framebuffer, nullptr);
    vkDestroyImageView(device, view, nullptr);
    return true;
  }
  void look(const Image&) {}
};
#else
constexpr const char* kGraphics = XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME;
struct Graphics {
  EGLDisplay display{};
  EGLConfig config{};
  EGLContext context{};
  EGLSurface surface{};
  GLuint framebuffer = 0;
  XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
  using Image = XrSwapchainImageOpenGLESKHR;
  static constexpr XrStructureType kImage = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
  static constexpr std::int64_t kFormat = 0x8C43;  // GL_SRGB8_ALPHA8
  static constexpr bool kArray = true;

  bool open(XrSystemId system) {
    FN(xrGetOpenGLESGraphicsRequirementsKHR);
    XrGraphicsRequirementsOpenGLESKHR needs{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    XR(xrGetOpenGLESGraphicsRequirementsKHR(g_instance, system, &needs));
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    CHECK(eglInitialize(display, nullptr, nullptr));
    const EGLint wanted[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                          EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLint count = 0;
    CHECK(eglChooseConfig(display, wanted, &config, 1, &count) && count);
    const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    const EGLint size[]{EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    surface = eglCreatePbufferSurface(display, config, size);
    CHECK(eglMakeCurrent(display, surface, surface, context));
    glGenFramebuffers(1, &framebuffer);
    binding.display = display;
    binding.config = config;
    binding.context = context;
    return true;
  }
  bool draw(const Image& image, int layer, int width, int height, Color background, const std::vector<Square>& squares) {
    CHECK(eglGetCurrentContext() == context);  // the runtime gives it back
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    if (layer < 0) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.image, 0);
    else if (layer >= kSide)
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GLenum(GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer - kSide), image.image, 0);
    else glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, image.image, 0, layer);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(background.r, background.g, background.b, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    for (const auto& s : squares) {
      const auto px = [&](float v) { return std::clamp(int((v + 1) / 2 * width), 0, width); };
      const auto py = [&](float v) { return std::clamp(int((v + 1) / 2 * height), 0, height); };  // row 0 below
      glScissor(px(s.x0), py(s.y0), px(s.x1) - px(s.x0), py(s.y1) - py(s.y0));
      glClearColor(s.color.r, s.color.g, s.color.b, 1);
      glClear(GL_COLOR_BUFFER_BIT);
    }
    CHECK(glGetError() == GL_NO_ERROR);
    return true;
  }
  bool looked = false;
  // Some emulators draw both eyes into the first one's picture: the tests have to know.
  void look(GLuint texture) {
    if (std::exchange(looked, true)) return;
    std::uint8_t c[4]{};
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, 0);
    glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    LOG("the left eye's own picture starts with %d %d %d", c[0], c[1], c[2]);
  }
  void look(const Image& image) { look(image.image); }
};
#endif

struct Chain {
  XrSwapchain handle = XR_NULL_HANDLE;
  std::vector<Graphics::Image> images;
  int width = 0, height = 0;
};

std::atomic_bool g_stop = false;
std::atomic<bool> g_window{false};  // Android has made one for the game's screen

// Some games write the place of their files on a headset by hand. It must lead to the folders Android gives them.
bool by_hand(ANativeActivity* activity, JavaVM* vm) {
  JNIEnv* env = nullptr;
  CHECK(vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK);
  const auto name = jstring(env->CallObjectMethod(activity->clazz, env->GetMethodID(env->GetObjectClass(activity->clazz), "getPackageName", "()Ljava/lang/String;")));
  const char* text = env->GetStringUTFChars(name, nullptr);
  const std::string package = text, outside = activity->externalDataPath, inside = activity->internalDataPath;
  env->ReleaseStringUTFChars(name, text);
  const std::pair<std::string, std::string> places[]{
      {"/sdcard/Android/obb/" + package + "/by-hand", outside.substr(0, outside.rfind('/')) + "/obb/by-hand"},
      {"/storage/emulated/0//Android/data/" + package + "/files/by-hand", outside + "/by-hand"},
      {"/data/data/" + package + "/files/by-hand", inside + "/by-hand"}};
  for (const auto& [written, found] : places) {
    std::FILE* out = std::fopen(written.c_str(), "w");
    CHECK(out);
    std::fputs("kept", out);
    std::fclose(out);
    struct stat about{};
    CHECK(!stat(written.c_str(), &about) && about.st_size == 4);
    CHECK(!access(found.c_str(), R_OK));
    CHECK(!unlink(written.c_str()));
    CHECK(access(found.c_str(), R_OK));
  }
  LOG("paths written by hand lead to the game's folders");
  return true;
}

// Where the processor checks signed addresses, a function of OpenSSL's that gets them wrong is not to be used (old_rules.h).
bool spares_openssl() {
#ifdef __aarch64__
  const char* says = getenv("OPENSSL_armcap");
  if (getauxval(AT_HWCAP) & (1UL << 30)) CHECK(says && !(std::strtoul(says, nullptr, 0) & 1));
#endif
  return true;
}

bool play(ANativeActivity* activity, JavaVM* vm) {
  spares_openssl();
  void* loader = dlopen("libopenxr_loader.so", RTLD_NOW);
  CHECK(loader);
  g_get = reinterpret_cast<PFN_xrGetInstanceProcAddr>(dlsym(loader, "xrGetInstanceProcAddr"));
  CHECK(g_get);
  {
    FN(xrInitializeLoaderKHR);
    XrLoaderInitInfoAndroidKHR init{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR, nullptr, vm, activity->clazz};
    XR(xrInitializeLoaderKHR(reinterpret_cast<XrLoaderInitInfoBaseHeaderKHR*>(&init)));
  }
  FN(xrCreateInstance);
  const char* extensions[]{XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, kGraphics, XR_FB_COMPOSITION_LAYER_IMAGE_LAYOUT_EXTENSION_NAME,
                           XR_KHR_ANDROID_SURFACE_SWAPCHAIN_EXTENSION_NAME, XR_KHR_COMPOSITION_LAYER_CUBE_EXTENSION_NAME};
  XrInstanceCreateInfoAndroidKHR android{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR, nullptr, vm, activity->clazz};
  XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO, &android};
  std::strcpy(create.applicationInfo.applicationName, "Phone game");
  create.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
  create.enabledExtensionCount = std::uint32_t(std::size(extensions));
  create.enabledExtensionNames = extensions;
  XR(xrCreateInstance(&create, &g_instance));

  FN(xrGetInstanceProperties); FN(xrGetSystem); FN(xrCreateSession); FN(xrStringToPath); FN(xrCreateActionSet);
  FN(xrCreateAction); FN(xrSuggestInteractionProfileBindings); FN(xrAttachSessionActionSets); FN(xrCreateActionSpace);
  FN(xrCreateReferenceSpace); FN(xrEnumerateViewConfigurationViews); FN(xrCreateSwapchain); FN(xrEnumerateSwapchainImages);
  FN(xrPollEvent); FN(xrBeginSession); FN(xrEndSession); FN(xrWaitFrame); FN(xrBeginFrame); FN(xrEndFrame);
  FN(xrLocateViews); FN(xrLocateSpace); FN(xrSyncActions); FN(xrGetActionStateFloat); FN(xrGetActionStateBoolean);
  FN(xrGetActionStateVector2f); FN(xrAcquireSwapchainImage); FN(xrWaitSwapchainImage); FN(xrReleaseSwapchainImage);
  FN(xrApplyHapticFeedback); FN(xrDestroySession); FN(xrDestroyInstance);
  XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
  XR(xrGetInstanceProperties(g_instance, &runtime));
  LOG("runtime: %s", runtime.runtimeName);
  by_hand(activity, vm);

  XrSystemGetInfo wanted{XR_TYPE_SYSTEM_GET_INFO, nullptr, XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
  XrSystemId system = 0;
  XR(xrGetSystem(g_instance, &wanted, &system));
  Graphics graphics;
  CHECK(graphics.open(system));
  XrSessionCreateInfo sessions{XR_TYPE_SESSION_CREATE_INFO, &graphics.binding, 0, system};
  XrSession session = XR_NULL_HANDLE;
  XR(xrCreateSession(g_instance, &sessions, &session));

  const auto path = [&](const std::string& text) {
    XrPath out = XR_NULL_PATH;
    xrStringToPath(g_instance, text.c_str(), &out);
    return out;
  };
  const XrPath hands[2]{path("/user/hand/left"), path("/user/hand/right")};
  XrActionSetCreateInfo set_info{XR_TYPE_ACTION_SET_CREATE_INFO};
  std::strcpy(set_info.actionSetName, "game");
  std::strcpy(set_info.localizedActionSetName, "Game");
  XrActionSet set = XR_NULL_HANDLE;
  XR(xrCreateActionSet(g_instance, &set_info, &set));
  const auto action = [&](const char* name, XrActionType type) {
    XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
    std::strcpy(info.actionName, name);
    std::strcpy(info.localizedActionName, name);
    info.actionType = type;
    info.countSubactionPaths = 2;
    info.subactionPaths = hands;
    XrAction out = XR_NULL_HANDLE;
    if (XR_FAILED(xrCreateAction(set, &info, &out))) LOG("failed: action %s", name);
    return out;
  };
  const XrAction grip = action("grip", XR_ACTION_TYPE_POSE_INPUT), aim = action("aim", XR_ACTION_TYPE_POSE_INPUT),
                 trigger = action("trigger", XR_ACTION_TYPE_FLOAT_INPUT), squeeze = action("squeeze", XR_ACTION_TYPE_FLOAT_INPUT),
                 stick = action("stick", XR_ACTION_TYPE_VECTOR2F_INPUT), first = action("first", XR_ACTION_TYPE_BOOLEAN_INPUT),
                 second = action("second", XR_ACTION_TYPE_BOOLEAN_INPUT), buzz = action("buzz", XR_ACTION_TYPE_VIBRATION_OUTPUT);
  std::vector<XrActionSuggestedBinding> bindings;
  for (const std::string hand : {"/user/hand/left", "/user/hand/right"}) {
    const bool left = hand.ends_with("left");
    const auto bind = [&](XrAction a, const char* input) { bindings.push_back({a, path(hand + input)}); };
    bind(grip, "/input/grip/pose");
    bind(aim, "/input/aim/pose");
    bind(trigger, "/input/trigger/value");
    bind(squeeze, "/input/squeeze/value");
    bind(stick, "/input/thumbstick");
    bind(first, left ? "/input/x/click" : "/input/a/click");
    bind(second, left ? "/input/y/click" : "/input/b/click");
    bind(buzz, "/output/haptic");
  }
  XrInteractionProfileSuggestedBinding suggest{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
  suggest.countSuggestedBindings = std::uint32_t(bindings.size());
  suggest.suggestedBindings = bindings.data();
  // Games for several headsets try another maker's controllers first, and Quest's when they are refused.
  suggest.interactionProfile = path("/interaction_profiles/pico/neo3_controller");
  CHECK(xrSuggestInteractionProfileBindings(g_instance, &suggest) == XR_ERROR_PATH_UNSUPPORTED);
  suggest.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
  XR(xrSuggestInteractionProfileBindings(g_instance, &suggest));
  XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &set};
  XR(xrAttachSessionActionSets(session, &attach));
  XrSpace poses[2][2]{};  // hand, grip or aim
  for (int h = 0; h < 2; ++h)
    for (int k = 0; k < 2; ++k) {
      XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO, nullptr, k ? aim : grip, hands[h], kIdentity};
      XR(xrCreateActionSpace(session, &info, &poses[h][k]));
    }
  XrReferenceSpaceCreateInfo reference{XR_TYPE_REFERENCE_SPACE_CREATE_INFO, nullptr, XR_REFERENCE_SPACE_TYPE_STAGE, kIdentity};
  XrSpace stage = XR_NULL_HANDLE;
  XR(xrCreateReferenceSpace(session, &reference, &stage));

  std::uint32_t count = 0;
  XrViewConfigurationView sizes[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
  XR(xrEnumerateViewConfigurationViews(g_instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &count, sizes));
  LOG("eye image %ux%u", sizes[0].recommendedImageRectWidth, sizes[0].recommendedImageRectHeight);
  const auto make = [&](Chain& chain, int width, int height, int layers, int faces = 1, int samples = 1) {
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    info.format = Graphics::kFormat;
    info.sampleCount = std::uint32_t(samples);
    info.mipCount = 1;
    info.faceCount = std::uint32_t(faces);
    info.width = std::uint32_t(chain.width = width);
    info.height = std::uint32_t(chain.height = height);
    info.arraySize = std::uint32_t(layers);
    XR(xrCreateSwapchain(session, &info, &chain.handle));
    std::uint32_t images = 0;
    XR(xrEnumerateSwapchainImages(chain.handle, 0, &images, nullptr));
    chain.images.assign(images, {Graphics::kImage});
    XR(xrEnumerateSwapchainImages(chain.handle, images, &images,
                                  reinterpret_cast<XrSwapchainImageBaseHeader*>(chain.images.data())));
    return true;
  };
  const int width = int(sizes[0].recommendedImageRectWidth), height = int(sizes[0].recommendedImageRectHeight);
  Chain eyes[2], panel, sky, never;
  CHECK(make(eyes[0], width, height, Graphics::kArray ? 2 : 1));
  if (!Graphics::kArray) CHECK(make(eyes[1], width, height, 1));
  CHECK(make(panel, 128, 64, 1));
  CHECK(make(never, 64, 64, 1, 1, Graphics::kArray ? 4 : 1));  // an old plug-in asks for smooth ones, and goes on as if it got them
  char show[PROP_VALUE_MAX]{};
  __system_property_get("debug.flatdemo.show", show);
  const bool cube = !std::strcmp(show, "cube");
  if (cube) CHECK(make(sky, 64, 64, 1, 6));
  XrSwapchain page = XR_NULL_HANDLE;
  {
    FN(xrCreateSwapchainAndroidSurfaceKHR);
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    info.width = info.height = 64;
    jobject surface = nullptr;
    XR(xrCreateSwapchainAndroidSurfaceKHR(session, &info, &page, &surface));
    JNIEnv* env = nullptr;
    vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    auto* window = ANativeWindow_fromSurface(env, surface);
    CHECK(window);
    ANativeWindow_setBuffersGeometry(window, 64, 64, WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(window, &buffer, nullptr) == 0) {
      for (int y = 0; y < buffer.height; ++y)
        for (int x = 0; x < buffer.width; ++x)
          static_cast<std::uint32_t*>(buffer.bits)[y * buffer.stride + x] = y < buffer.height / 2 ? 0xff64c800 : 0xffc80096;  // ABGR
      ANativeWindow_unlockAndPost(window);
    } else {
      LOG("Android's surface cannot be drawn on");
    }
    ANativeWindow_release(window);
  }
  const auto acquire = [&](Chain& chain, std::uint32_t& index) {
    XR(xrAcquireSwapchainImage(chain.handle, nullptr, &index));
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, nullptr, XR_INFINITE_DURATION};
    XR(xrWaitSwapchainImage(chain.handle, &wait));
    return true;
  };

  bool running = false;
  float last[2][5]{};
  for (int frame = 0; !g_stop;) {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(g_instance, &event) == XR_SUCCESS) {
      if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
        const auto state = reinterpret_cast<const XrEventDataSessionStateChanged&>(event).state;
        LOG("state %d", state);
        if (state == XR_SESSION_STATE_READY) {
          if (!g_window) LOG("failed: the session is ready before there is a window");  // Meta's samples end there
          XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO};
          XR(xrBeginSession(session, &begin));
          running = true;
        } else if (state == XR_SESSION_STATE_STOPPING) {
          XR(xrEndSession(session));
          running = false;
        }
      }
      event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
    if (!running) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      continue;
    }
    XrFrameState state{XR_TYPE_FRAME_STATE};
    XR(xrWaitFrame(session, nullptr, &state));
    XR(xrBeginFrame(session, nullptr));
    const XrActiveActionSet active{set, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &active};
    XR(xrSyncActions(session, &sync));
    XrView views[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    XrViewState view_state{XR_TYPE_VIEW_STATE};
    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO, nullptr, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                            state.predictedDisplayTime, stage};
    XR(xrLocateViews(session, &locate, &view_state, 2, &count, views));

    struct Marker { XrVector3f at; float size; Color color; };
    std::vector<Marker> markers;
    for (int x = -4; x <= 4; ++x)
      for (int z = -6; z <= 4; ++z) markers.push_back({{float(x), 0, float(z)}, 0.03f, {0.2f, 0.2f, 0.2f}});
    markers.push_back({{0, 1.6f, -3}, 0.15f, {1, 0, 0}});
    markers.push_back({{3, 1.6f, 0}, 0.15f, {0, 1, 0}});
    markers.push_back({{-3, 1.6f, 0}, 0.15f, {0, 0, 1}});
    markers.push_back({{0, 1.6f, 3}, 0.15f, {1, 1, 0}});
    markers.push_back({{0, 3, -3}, 0.15f, {1, 1, 1}});
    for (int h = 0; h < 2; ++h) {
      XrSpaceVelocity velocity{XR_TYPE_SPACE_VELOCITY};
      XrSpaceLocation held{XR_TYPE_SPACE_LOCATION, &velocity}, points{XR_TYPE_SPACE_LOCATION};
      XR(xrLocateSpace(poses[h][0], stage, state.predictedDisplayTime, &held));
      XR(xrLocateSpace(poses[h][1], stage, state.predictedDisplayTime, &points));
      float now[5]{};
      const auto info = [&](XrAction a) { return XrActionStateGetInfo{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, a, hands[h]}; };
      XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
      auto get = info(trigger);
      XR(xrGetActionStateFloat(session, &get, &value));
      now[0] = value.currentState;
      get = info(squeeze);
      XR(xrGetActionStateFloat(session, &get, &value));
      now[1] = value.currentState;
      XrActionStateVector2f tilt{XR_TYPE_ACTION_STATE_VECTOR2F};
      get = info(stick);
      XR(xrGetActionStateVector2f(session, &get, &tilt));
      now[2] = tilt.currentState.x;
      now[3] = tilt.currentState.y;
      for (const auto& [a, bit] : {std::pair{first, 1}, std::pair{second, 2}}) {
        XrActionStateBoolean pressed{XR_TYPE_ACTION_STATE_BOOLEAN};
        get = info(a);
        XR(xrGetActionStateBoolean(session, &get, &pressed));
        if (pressed.currentState) now[4] += float(bit);
      }
      if (std::memcmp(now, last[h], sizeof(now))) {
        LOG("%s: trigger %.2f grip %.2f stick %.2f %.2f buttons %.0f, hand at %.2f %.2f %.2f", h ? "right" : "left", now[0],
            now[1], now[2], now[3], now[4], held.pose.position.x, held.pose.position.y, held.pose.position.z);
        if (now[0] > last[h][0]) {
          XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION, nullptr, 20'000'000, 0, 0.5f};
          XrHapticActionInfo haptic{XR_TYPE_HAPTIC_ACTION_INFO, nullptr, buzz, hands[h]};
          XR(xrApplyHapticFeedback(session, &haptic, reinterpret_cast<XrHapticBaseHeader*>(&vibration)));
        }
        std::memcpy(last[h], now, sizeof(now));
      }
      if (!held.locationFlags) continue;
      const Color color = h ? Color{0, 1, 1} : Color{1, 0, 1};
      markers.push_back({held.pose.position, 0.03f + 0.03f * now[0], color});
      markers.push_back({points.pose.position + rotate(points.pose.orientation, {0, 0, -2}), 0.02f, {1, 1, 1}});
    }

    XrCompositionLayerProjectionView shown[2];
    if (state.shouldRender) {
      std::uint32_t index[2]{};
      CHECK(acquire(eyes[0], index[0]));
      if (!Graphics::kArray) CHECK(acquire(eyes[1], index[1]));
      for (int e = 0; e < 2; ++e) {
        std::vector<Square> squares;
        if (e == 0)
          for (const auto& marker : markers) {
            const auto to_eye = inverse(views[e].pose);
            const auto p = to_eye.position + rotate(to_eye.orientation, marker.at);
            if (p.z > -0.05f) continue;
            const auto& f = views[e].fov;
            const float l = std::tan(f.angleLeft), r = std::tan(f.angleRight), u = std::tan(f.angleUp), d = std::tan(f.angleDown);
            const float x = (2 * p.x / -p.z - l - r) / (r - l), y = (2 * p.y / -p.z - u - d) / (u - d);
            const float half = marker.size / -p.z;
            squares.push_back({x - 2 * half / (r - l), y - 2 * half / (u - d), x + 2 * half / (r - l), y + 2 * half / (u - d),
                               marker.color});
          }
        auto& chain = Graphics::kArray ? eyes[0] : eyes[e];
        const Color background = e ? Color{1, 0, 0} : Color{0.02f, 0.03f, 0.06f};
        CHECK(graphics.draw(chain.images[index[Graphics::kArray ? 0 : e]], Graphics::kArray ? e : -1, width, height, background, squares));
        shown[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        shown[e].pose = views[e].pose;
        shown[e].fov = views[e].fov;
        shown[e].subImage = {chain.handle, {{e ? -32 : 0, 0}, {width + (e ? 0 : 1), height}}, std::uint32_t(Graphics::kArray ? e : 0)};
      }
      if (Graphics::kArray) graphics.look(eyes[0].images[index[0]]);
      XR(xrReleaseSwapchainImage(eyes[0].handle, nullptr));
      if (!Graphics::kArray) XR(xrReleaseSwapchainImage(eyes[1].handle, nullptr));
      std::uint32_t at = 0;
      CHECK(acquire(panel, at));
      CHECK(graphics.draw(panel.images[at], -1, panel.width, panel.height, {1, 0.3f, 0}, {{-1, 0, 1, 1, {1, 1, 1}}}));
      XR(xrReleaseSwapchainImage(panel.handle, nullptr));
      if (cube) {
        CHECK(acquire(sky, at));
        // The first row of a cube's side is its top one.
        const float below = Graphics::kArray ? -1 : 0;
        const Color sides[]{{0, 1, 0}, {0, 0, 1}, {1, 1, 1}, {0.2f, 0.2f, 0.2f}, {1, 1, 0}, {1, 0, 0}};
        for (int side = 0; side < 6; ++side)
          CHECK(graphics.draw(sky.images[at], kSide + side, sky.width, sky.height, sides[side],
                              {{-1, below, 1, below + 1, {1, 0.3f, 0}}, {-0.8f, -1, -0.5f, 1, {0, 1, 1}}}));
        XR(xrReleaseSwapchainImage(sky.handle, nullptr));
      }
    }
    XrCompositionLayerProjection world{XR_TYPE_COMPOSITION_LAYER_PROJECTION, nullptr, 0, stage, 2, shown};
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad.space = stage;
    quad.subImage = {panel.handle, {{0, 0}, {panel.width, panel.height}}, 0};
    quad.pose = {{0, 0, 0, 1}, {0.9f, 2, -3}};
    quad.size = {0.6f, 0.3f};
    XrCompositionLayerImageLayoutFB layout{XR_TYPE_COMPOSITION_LAYER_IMAGE_LAYOUT_FB, nullptr,
                                           XR_COMPOSITION_LAYER_IMAGE_LAYOUT_VERTICAL_FLIP_BIT_FB};
    auto turned = quad;
    turned.next = &layout;
    turned.pose.position.x = -0.9f;
    // As CitraVR does on a Quest: in OpenGL's order such a picture is upside down.
    const XrCompositionLayerImageLayoutFB over{XR_TYPE_COMPOSITION_LAYER_IMAGE_LAYOUT_FB, nullptr, XR_COMPOSITION_LAYER_IMAGE_LAYOUT_VERTICAL_FLIP_BIT_FB};
    auto android = quad;
    if (Graphics::kArray) android.next = &over;
    android.subImage = {page, {{0, 0}, {64, 64}}, 0};
    android.pose.position = {0, 2.6f, -3};
    const XrCompositionLayerBaseHeader* layers[]{reinterpret_cast<XrCompositionLayerBaseHeader*>(&world),
                                                 reinterpret_cast<XrCompositionLayerBaseHeader*>(&quad),
                                                 reinterpret_cast<XrCompositionLayerBaseHeader*>(&turned),
                                                 reinterpret_cast<XrCompositionLayerBaseHeader*>(&android)};
    // What games send while they are not sure of themselves: a panel whose picture was never drawn, one of no size at no place, and none at all.
    // Each costs itself. A frame refused for one is the last that Meta's plug-in shows.
    auto unborn = quad, nowhere = quad;
    unborn.subImage.swapchain = never.handle;
    nowhere.size.width = nowhere.pose.position.x = std::nanf("");
    std::vector<const XrCompositionLayerBaseHeader*> all(layers, layers + 4);
    for (const auto* one : {&unborn, &nowhere}) all.push_back(reinterpret_cast<const XrCompositionLayerBaseHeader*>(one));
    all.push_back(nullptr);
    // More panels than the headset says it takes, all of them behind the picture's own.
    auto behind = quad;
    behind.subImage.imageRect = {{0, 0}, {64, 16}};
    for (int i = 0; i < 20; ++i) all.insert(all.begin() + 1, reinterpret_cast<const XrCompositionLayerBaseHeader*>(&behind));
    if (frame < 20)  // and at first the picture has no size yet
      for (auto& view : shown) view.subImage.imageRect = {};
    XrCompositionLayerCubeKHR around{XR_TYPE_COMPOSITION_LAYER_CUBE_KHR, nullptr, 0, stage, XR_EYE_VISIBILITY_BOTH, sky.handle, 0, {0, 0, 0, 1}};
    if (cube) all = {reinterpret_cast<XrCompositionLayerBaseHeader*>(&around)};
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO, nullptr, state.predictedDisplayTime, XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
                       state.shouldRender ? std::uint32_t(all.size()) : 0, all.data()};
    XR(xrEndFrame(session, &end));
    if (++frame % 120 == 0) LOG("frame %d", frame);
  }
  xrDestroySession(session);
  xrDestroyInstance(g_instance);
  return true;
}
}  // namespace

extern "C" JNIEXPORT void ANativeActivity_onCreate(ANativeActivity* activity, void*, size_t) {
  g_stop = false;  // Android may have made its screen anew
  auto* worker = new std::thread([activity, vm = activity->vm] {
    JNIEnv* env = nullptr;
    vm->AttachCurrentThread(&env, nullptr);
    LOG("game %s", play(activity, vm) ? "ended" : "failed");
    vm->DetachCurrentThread();
  });
  activity->instance = worker;
  activity->callbacks->onNativeWindowCreated = [](ANativeActivity*, ANativeWindow*) { g_window = true; };
  activity->callbacks->onNativeWindowDestroyed = [](ANativeActivity*, ANativeWindow*) { g_window = false; };
  activity->callbacks->onDestroy = [](ANativeActivity* a) {
    g_stop = true;
    auto* thread = static_cast<std::thread*>(a->instance);
    thread->join();
    delete thread;
  };
}
