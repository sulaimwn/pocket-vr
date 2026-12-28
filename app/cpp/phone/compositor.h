// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a frame's layers, as one eye sees them, onto the phone's screen with
// the game's own graphics API.
#pragma once
#include "phone/surface.h"
#include "phone/xr.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

struct ANativeWindow;
struct AImageReader;

namespace flat::phone {
// The surface the Java overlay shows. The generation changes with the window.
class Screen {
 public:
  struct Current {
    ANativeWindow* window = nullptr;  // referenced for the caller; release it
    std::uint64_t generation = 0;
  };
  void set(ANativeWindow* window);  // takes the reference; null when it goes away
  Current current() const;
  std::atomic<std::uint32_t> pictures{0};  // how many it has shown

 private:
  mutable std::mutex mutex_;
  ANativeWindow* window_ = nullptr;
  std::uint64_t generation_ = 0;
};
Screen& screen();

// The images of one XrSwapchain.
class Images {
 public:
  virtual ~Images() = default;
  virtual std::uint32_t count() const = 0;
  virtual XrResult enumerate(std::uint32_t capacity, XrSwapchainImageBaseHeader* images) const = 0;
  // Before the game's first image, in a call for which it leaves its queue alone.
  virtual bool prepare() { return true; }
  // The game finished with an image, on its own rendering thread.
  virtual void released(std::uint32_t /*index*/) {}
  // Whether the GPU may still draw on them after the game has given them back, with nobody but us to keep them until then.
  virtual bool lingers() const { return false; }
};
// What a picture, and what lies under it, is multiplied with when it is laid over: the picture's own opacity, or what that leaves.
enum class Share : std::uint8_t { none, all, opacity, rest };
struct Draw {
  std::shared_ptr<Images> images;
  std::uint32_t index = 0, layer = 0;
  std::vector<Vertex> triangles;
  bool blend = false, premultiplied = true;
  Share picture = Share::all, below = Share::rest;  // when it blends
  XrColor4f scale{1, 1, 1, 1}, bias{0, 0, 0, 0};
};

JNIEnv* java_env();  // of this thread (jni.cpp)
// An Android surface that shows nothing, for a game to go on with.
class BlindSurface {
 public:
  BlindSurface(std::uint32_t width, std::uint32_t height);
  ~BlindSurface();
  BlindSurface(const BlindSurface&) = delete;
  BlindSurface& operator=(const BlindSurface&) = delete;
  jobject surface = nullptr;  // null when there can be none

 private:
  AImageReader* reader_ = nullptr;
};

// A picture that comes as plain colours.
class Pixels {
 public:
  virtual ~Pixels() = default;
  // Writes the picture when there is a new one: four bytes a point, the first row on top.
  virtual bool read(void* rgba) = 0;
};
// What Android draws on a surface, videos too: for games on Vulkan, whose device was not made to
// read such pictures itself.
class SurfacePixels : public Pixels {
 public:
  virtual jobject surface() const = 0;
};
std::unique_ptr<SurfacePixels> make_surface_pixels(std::uint32_t width, std::uint32_t height);

class Compositor {
 public:
  virtual ~Compositor() = default;
  virtual std::span<const std::int64_t> formats() const = 0;
  // `count` images of any format the driver has, for games that choose both (vrapi.cpp); else three of ours, or one that stays.
  virtual XrResult create_images(const XrSwapchainCreateInfo& info, std::shared_ptr<Images>& out, std::uint32_t count = 0) = 0;
  // A texture the game made itself and keeps, flat or with the six sides of a cube. Its size and format may come later.
  virtual std::shared_ptr<Images> adopt(std::uint32_t /*texture*/, bool /*cube*/) { return nullptr; }
  // An Android surface as an image: a video or a page is drawn on it. Lives as long as its images. Null when there can be none.
  virtual jobject create_surface(std::uint32_t /*width*/, std::uint32_t /*height*/, std::shared_ptr<Images>& /*out*/) { return nullptr; }
  // An image of the runtime's own, read before each frame that shows it. Its first row is at v = 0. Null when there can be none.
  virtual std::shared_ptr<Images> create_picture(std::uint32_t width, std::uint32_t height, std::unique_ptr<Pixels> pixels) = 0;
  // Row zero of an image is its bottom (OpenGL ES) or its top (Vulkan).
  virtual bool bottom_up() const = 0;
  virtual void present(std::span<const Draw> draws) = 0;
};
// Each logs why and returns null when the binding cannot be used.
std::unique_ptr<Compositor> make_gles_compositor(const XrGraphicsBindingOpenGLESAndroidKHR& binding);
std::span<const std::int64_t> gles_formats();
// `left`: how the game leaves its images. OpenXR's leave them to be drawn on, the older system's to be sampled.
std::unique_ptr<Compositor> make_vulkan_compositor(const XrGraphicsBindingVulkanKHR& binding,
                                                   VkImageLayout left = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
// What the game's Vulkan instance and device need for the screen.
inline constexpr const char* kVulkanInstanceExtensions[]{"VK_KHR_surface", "VK_KHR_android_surface"};
inline constexpr const char* kVulkanDeviceExtensions[]{"VK_KHR_swapchain"};
}  // namespace flat::phone
