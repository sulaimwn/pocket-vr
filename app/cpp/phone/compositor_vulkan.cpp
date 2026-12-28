// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/compositor.h"
#include "phone/chain.h"

#include <android/native_window.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <optional>
#include <utility>

namespace flat::phone {
namespace {
constexpr std::uint32_t kVertexCode[] = {
#include "layer.vert.inc"
};
constexpr std::uint32_t kFragmentCode[] = {
#include "layer.frag.inc"
};
constexpr std::int64_t kFormats[]{
    VK_FORMAT_R8G8B8A8_SRGB,     VK_FORMAT_B8G8R8A8_SRGB,        VK_FORMAT_R8G8B8A8_UNORM,
    VK_FORMAT_B8G8R8A8_UNORM,    VK_FORMAT_R16G16B16A16_SFLOAT,  VK_FORMAT_A2B10G10R10_UNORM_PACK32,
    VK_FORMAT_B10G11R11_UFLOAT_PACK32, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM,
    VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_R5G6B5_UNORM_PACK16,
    // For space warp, which is taken and not looked at. Unity asks for the second when a game wants the first, and ends its session without.
    VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16_SFLOAT};
constexpr std::uint32_t kMaxDraws = 96;  // a cube takes six
constexpr VkDeviceSize kVertexBytes = 512 << 10;

bool depth_format(std::int64_t format) {
  return format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D32_SFLOAT || format == VK_FORMAT_D16_UNORM ||
         format == VK_FORMAT_D32_SFLOAT_S8_UINT;
}
bool linear_format(std::int64_t format) {
  return format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_B8G8R8A8_SRGB ||
         format == VK_FORMAT_R16G16B16A16_SFLOAT || format == VK_FORMAT_B10G11R11_UFLOAT_PACK32;
}

struct Constants {
  XrColor4f scale, bias;
  std::uint32_t encode, opaque, premultiplied;
};

struct Device {
  VkInstance instance{};
  VkPhysicalDevice physical{};
  VkDevice device{};
  VkQueue queue{};
  std::uint32_t family = 0;
  VkImageLayout left = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;  // how the game leaves its pictures

  std::uint32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags wanted) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i)
      if ((bits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) return i;
    return UINT32_MAX;
  }
};

class VulkanImages final : public Images {
 public:
  VulkanImages(std::shared_ptr<Device> device, const XrSwapchainCreateInfo& info)
      : device_(std::move(device)), layers_(info.arraySize * info.faceCount), encode_(linear_format(info.format)),
        depth_(depth_format(info.format)),
        stencil_(info.format == VK_FORMAT_D24_UNORM_S8_UINT || info.format == VK_FORMAT_D32_SFLOAT_S8_UINT) {}
  // The compositor keeps the images of a frame until the GPU has drawn it.
  ~VulkanImages() override {
    if (fence_) vkWaitForFences(device_->device, 1, &fence_, VK_TRUE, UINT64_MAX);
    vkDestroyFence(device_->device, fence_, nullptr);
    vkDestroyCommandPool(device_->device, pool_, nullptr);
    for (auto view : views_) vkDestroyImageView(device_->device, view, nullptr);
    for (auto image : images_) vkDestroyImage(device_->device, image, nullptr);
    for (auto memory : memory_) vkFreeMemory(device_->device, memory, nullptr);
    if (drawn_) vkDestroyBuffer(device_->device, drawn_, nullptr);
    if (drawn_memory_) vkFreeMemory(device_->device, drawn_memory_, nullptr);
  }
  // An Android surface or a picture of our own, copied into three images in turn: a frame that the
  // GPU still draws keeps its own.
  bool take(std::unique_ptr<Pixels> pixels, std::uint32_t width, std::uint32_t height) {
    pixels_ = std::move(pixels);
    extent_ = {width, height, 1};
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size = bytes() * images_.size();
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(device_->device, &buffer, nullptr, &drawn_) != VK_SUCCESS) return false;
    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(device_->device, drawn_, &needs);
    VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    memory.allocationSize = needs.size;
    memory.memoryTypeIndex = device_->memory_type(needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    void* mapped = nullptr;
    if (memory.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(device_->device, &memory, nullptr, &drawn_memory_) != VK_SUCCESS ||
        vkBindBufferMemory(device_->device, drawn_, drawn_memory_, 0) != VK_SUCCESS ||
        vkMapMemory(device_->device, drawn_memory_, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
      return false;
    mapped_ = static_cast<std::byte*>(mapped);
    return true;
  }
  bool copied() const { return pixels_ != nullptr; }
  bool lingers() const override { return true; }
  // Before a frame that shows it is drawn.
  void refresh(VkCommandBuffer commands) {
    const auto next = shown_ ? (*shown_ + 1) % count() : 0;
    if (!pixels_->read(mapped_ + next * bytes())) return;
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = images_[next];
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy region{};
    region.bufferOffset = next * bytes();
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = extent_;
    vkCmdCopyBufferToImage(commands, drawn_, images_[next], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    shown_ = next;
  }
  bool create(const XrSwapchainCreateInfo& info, std::uint32_t count) {
    VkImageCreateInfo create{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    create.imageType = VK_IMAGE_TYPE_2D;
    create.format = VkFormat(info.format);
    create.extent = {info.width, info.height, 1};
    create.mipLevels = info.mipCount;
    create.arrayLayers = info.arraySize * info.faceCount;
    if (info.faceCount == 6) create.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    create.samples = VK_SAMPLE_COUNT_1_BIT;
    create.tiling = VK_IMAGE_TILING_OPTIMAL;
    // The layouts the game gets its images in need these, whatever it asked for.
    create.usage = VK_IMAGE_USAGE_SAMPLED_BIT |
                   (depth_ ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    const auto use = [&](XrSwapchainUsageFlags xr, VkImageUsageFlags vk) {
      if (info.usageFlags & xr) create.usage |= vk;
    };
    use(XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    use(XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
    use(XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT, VK_IMAGE_USAGE_STORAGE_BIT);
    use(XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    use(XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    use(XR_SWAPCHAIN_USAGE_INPUT_ATTACHMENT_BIT_KHR, VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT);
    // Unity views its sRGB images as UNORM without asking for it, as a Quest
    // allows. Naming the two formats keeps the driver's compression.
    std::array<VkFormat, 2> twins{VkFormat(info.format), VK_FORMAT_UNDEFINED};
    if (info.format == VK_FORMAT_R8G8B8A8_SRGB) twins[1] = VK_FORMAT_R8G8B8A8_UNORM;
    if (info.format == VK_FORMAT_B8G8R8A8_SRGB) twins[1] = VK_FORMAT_B8G8R8A8_UNORM;
    VkImageFormatListCreateInfo formats{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
    formats.viewFormatCount = std::uint32_t(twins.size());
    formats.pViewFormats = twins.data();
    if (info.usageFlags & XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT) {
      create.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    } else if (twins[1] != VK_FORMAT_UNDEFINED) {
      create.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
      create.pNext = &formats;
    }
    create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!count) count = info.createFlags & XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT ? 1 : 3;
    for (std::uint32_t i = 0; i < count; ++i) {
      VkImage image{};
      auto made = vkCreateImage(device_->device, &create, nullptr, &image);
      if (made != VK_SUCCESS && (create.usage & VK_IMAGE_USAGE_STORAGE_BIT)) {  // not every driver has shaders write to every kind of picture
        PHONE_WARN("no picture of format %d that shaders write to: one that they do not", int(create.format));
        create.usage &= ~VkImageUsageFlags(VK_IMAGE_USAGE_STORAGE_BIT);
        made = vkCreateImage(device_->device, &create, nullptr, &image);
      }
      if (made != VK_SUCCESS) return false;
      images_.push_back(image);
      VkMemoryRequirements needs{};
      vkGetImageMemoryRequirements(device_->device, image, &needs);
      VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      allocate.allocationSize = needs.size;
      allocate.memoryTypeIndex = device_->memory_type(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
      VkDeviceMemory memory{};
      if (allocate.memoryTypeIndex == UINT32_MAX ||
          vkAllocateMemory(device_->device, &allocate, nullptr, &memory) != VK_SUCCESS)
        return false;
      memory_.push_back(memory);
      if (vkBindImageMemory(device_->device, image, memory, 0) != VK_SUCCESS) return false;
      if (depth_) continue;  // never drawn from
      for (std::uint32_t layer = 0; layer < layers_; ++layer) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = create.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, 1};
        VkImageView made{};
        if (vkCreateImageView(device_->device, &view, nullptr, &made) != VK_SUCCESS) return false;
        views_.push_back(made);
      }
    }
    return true;
  }
  // The game's images start in the layout it returns them in (XR_KHR_vulkan_enable).
  bool prepare() override {
    const auto d = device_->device;
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex = device_->family;
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateCommandPool(d, &pool, nullptr, &pool_) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = pool_;
    allocate.commandBufferCount = 1;
    VkCommandBuffer commands{};
    if (vkAllocateCommandBuffers(d, &allocate, &commands) != VK_SUCCESS) return false;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(commands, &begin);
    std::vector<VkImageMemoryBarrier> barriers;
    for (const auto image : images_) {
      VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
      barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
      barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      barrier.newLayout = depth_ ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : device_->left;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.image = image;
      const VkImageAspectFlags aspect = !depth_    ? VK_IMAGE_ASPECT_COLOR_BIT
                                        : stencil_ ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT
                                                   : VK_IMAGE_ASPECT_DEPTH_BIT;
      barrier.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
      barriers.push_back(barrier);
    }
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, std::uint32_t(barriers.size()), barriers.data());
    vkEndCommandBuffer(commands);
    if (vkCreateFence(d, &fence, nullptr, &fence_) != VK_SUCCESS) return false;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    if (vkQueueSubmit(device_->queue, 1, &submit, fence_) == VK_SUCCESS) return true;
    vkDestroyFence(d, fence_, nullptr);  // it would never signal
    fence_ = VK_NULL_HANDLE;
    return false;
  }
  std::uint32_t count() const override { return std::uint32_t(images_.size()); }
  XrResult enumerate(std::uint32_t capacity, XrSwapchainImageBaseHeader* images) const override {
    auto* out = reinterpret_cast<XrSwapchainImageVulkanKHR*>(images);
    for (std::uint32_t i = 0; i < std::min(capacity, count()); ++i) {
      out[i].image = images_[i];
      if (out[i].type != XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR) continue;  // then nothing else in it can be trusted, either
      // There is no map to draw the edge more coarsely by. What a game leaves here for one may hold anything.
      for (auto* more = static_cast<XrBaseOutStructure*>(out[i].next); leads_on(more); more = more->next)
        if (more->type == XR_TYPE_SWAPCHAIN_IMAGE_FOVEATION_VULKAN_FB) {
          auto* map = reinterpret_cast<XrSwapchainImageFoveationVulkanFB*>(more);
          map->image = VK_NULL_HANDLE, map->width = map->height = 0;
        }
    }
    return XR_SUCCESS;
  }
  VkImage image(std::uint32_t index) const { return images_[index]; }
  VkImageView view(std::uint32_t index, std::uint32_t layer) const {
    if (pixels_) {
      if (!shown_) return VK_NULL_HANDLE;
      index = *shown_;
    }
    const auto at = std::size_t(index) * layers_ + layer;
    return at < views_.size() ? views_[at] : VK_NULL_HANDLE;
  }
  bool encode() const { return encode_; }

 private:
  VkDeviceSize bytes() const { return VkDeviceSize(extent_.width) * extent_.height * 4; }

  std::shared_ptr<Device> device_;
  std::uint32_t layers_;
  bool encode_, depth_, stencil_;
  std::unique_ptr<Pixels> pixels_;
  VkExtent3D extent_{};
  VkBuffer drawn_{};
  VkDeviceMemory drawn_memory_{};
  std::byte* mapped_ = nullptr;
  std::optional<std::uint32_t> shown_;
  VkCommandPool pool_{};
  VkFence fence_{};
  std::vector<VkImage> images_;
  std::vector<VkDeviceMemory> memory_;
  std::vector<VkImageView> views_;
};

class VulkanCompositor final : public Compositor {
 public:
  explicit VulkanCompositor(std::shared_ptr<Device> device) : device_(std::move(device)) {}
  ~VulkanCompositor() override {
    const auto d = device_->device;
    vkQueueWaitIdle(device_->queue);
    drop_window();
    for (auto& frame : frames_) {
      if (frame.fence) vkDestroyFence(d, frame.fence, nullptr);
      if (frame.acquired) vkDestroySemaphore(d, frame.acquired, nullptr);
      if (frame.descriptors) vkDestroyDescriptorPool(d, frame.descriptors, nullptr);
      if (frame.pool) vkDestroyCommandPool(d, frame.pool, nullptr);
      if (frame.buffer) vkDestroyBuffer(d, frame.buffer, nullptr);
      if (frame.memory) vkFreeMemory(d, frame.memory, nullptr);
    }
    if (layout_) vkDestroyPipelineLayout(d, layout_, nullptr);
    if (set_layout_) vkDestroyDescriptorSetLayout(d, set_layout_, nullptr);
    if (sampler_) vkDestroySampler(d, sampler_, nullptr);
    for (auto shader : shaders_)
      if (shader) vkDestroyShaderModule(d, shader, nullptr);
  }
  bool init() {
    const auto d = device_->device;
    for (const auto format : kFormats) {
      VkFormatProperties properties{};
      vkGetPhysicalDeviceFormatProperties(device_->physical, VkFormat(format), &properties);
      const auto needed = depth_format(format) ? VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
                                               : VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
      if (properties.optimalTilingFeatures & needed) formats_.push_back(format);
    }
    if (!vkGetDeviceProcAddr(d, "vkCreateSwapchainKHR")) {
      PHONE_WARN("the game's Vulkan device was made without VK_KHR_swapchain; nothing can be shown");
      return true;  // the game still runs
    }
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(d, &sampler, nullptr, &sampler_) != VK_SUCCESS) return false;
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                         &sampler_};
    VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set.bindingCount = 1;
    set.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(d, &set, nullptr, &set_layout_) != VK_SUCCESS) return false;
    const VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Constants)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(d, &layout, nullptr, &layout_) != VK_SUCCESS) return false;
    const std::span<const std::uint32_t> code[]{kVertexCode, kFragmentCode};
    for (int i = 0; i < 2; ++i) {
      VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
      shader.codeSize = code[i].size_bytes();
      shader.pCode = code[i].data();
      if (vkCreateShaderModule(d, &shader, nullptr, &shaders_[i]) != VK_SUCCESS) return false;
    }
    for (auto& frame : frames_)
      if (!make(frame)) return false;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(device_->physical, &properties);
    PHONE_LOG("Vulkan output: %s", properties.deviceName);
    usable_ = true;
    return true;
  }
  std::span<const std::int64_t> formats() const override { return formats_; }
  bool bottom_up() const override { return false; }
  XrResult create_images(const XrSwapchainCreateInfo& info, std::shared_ptr<Images>& out, std::uint32_t count) override {
    if (!count && std::ranges::find(formats_, info.format) == formats_.end()) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    // A cube's sides are drawn as six pictures (layers.cpp).
    const bool cube = info.faceCount == 6 && info.arraySize == 1 && info.width == info.height;
    if ((info.faceCount != 1 && !cube) || info.sampleCount != 1 ||
        (info.createFlags & XR_SWAPCHAIN_CREATE_PROTECTED_CONTENT_BIT))
      return XR_ERROR_FEATURE_UNSUPPORTED;
    auto images = std::make_shared<VulkanImages>(device_, info);
    if (!images->create(info, count)) {
      PHONE_WARN("swapchain images failed: %ux%u, format %lld", info.width, info.height, static_cast<long long>(info.format));
      return XR_ERROR_RUNTIME_FAILURE;
    }
    out = std::move(images);
    return XR_SUCCESS;
  }

  jobject create_surface(std::uint32_t width, std::uint32_t height, std::shared_ptr<Images>& out) override {
    auto pixels = make_surface_pixels(width, height);
    if (!pixels) return nullptr;
    const auto surface = pixels->surface();
    out = create_picture(width, height, std::move(pixels));
    return out ? surface : nullptr;
  }

  std::shared_ptr<Images> create_picture(std::uint32_t width, std::uint32_t height, std::unique_ptr<Pixels> pixels) override {
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.width = width;
    info.height = height;
    info.sampleCount = info.faceCount = info.arraySize = info.mipCount = 1;
    auto images = std::make_shared<VulkanImages>(device_, info);
    if (!images->create(info, 3) || !images->take(std::move(pixels), width, height)) return nullptr;
    return images;
  }

  void present(std::span<const Draw> draws) override {
    if (!usable_) return;
    const auto now = screen().current();
    if (now.generation != generation_) {
      generation_ = now.generation;
      drop_window();
      if (now.window) open_window(now.window);
    }
    if (now.window) ANativeWindow_release(now.window);
    if (!surface_ || (!swapchain_ && !make_swapchain())) {
      if (!std::exchange(blind_, true)) PHONE_WARN("no screen to show the frame on: window %d, surface %d", now.window != nullptr, surface_ != VK_NULL_HANDLE);
      return;
    }
    const auto d = device_->device;
    auto& frame = frames_[next_];
    vkWaitForFences(d, 1, &frame.fence, VK_TRUE, UINT64_MAX);
    frame.images.clear();
    std::uint32_t index = 0;
    // A full queue drops this frame: xrWaitFrame paces the game, not the screen.
    auto result = vkAcquireNextImageKHR(d, swapchain_, 20'000'000, frame.acquired, VK_NULL_HANDLE, &index);
    if (result == VK_TIMEOUT || result == VK_NOT_READY) {
      if (++missed_ == 30) PHONE_WARN("the screen takes no frames");
      return;
    }
    missed_ = 0;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) return lose_swapchain(result);
    vkResetFences(d, 1, &frame.fence);
    record(frame, index, draws);
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &frame.acquired;
    submit.pWaitDstStageMask = &stage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &frame.commands;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &targets_[index].drawn;
    result = vkQueueSubmit(device_->queue, 1, &submit, frame.fence);
    if (result != VK_SUCCESS) {
      PHONE_WARN("submitting the frame failed: %d", result);
      usable_ = false;
      return;
    }
    VkPresentInfoKHR show{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    show.waitSemaphoreCount = 1;
    show.pWaitSemaphores = &targets_[index].drawn;
    show.swapchainCount = 1;
    show.pSwapchains = &swapchain_;
    show.pImageIndices = &index;
    result = vkQueuePresentKHR(device_->queue, &show);
    next_ = (next_ + 1) % frames_.size();
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) lose_swapchain(result);
    else screen().pictures.fetch_add(1, std::memory_order_relaxed);
  }

 private:
  struct Frame {
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkFence fence{};
    VkSemaphore acquired{};
    VkDescriptorPool descriptors{};
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    Vertex* mapped = nullptr;
    std::vector<std::shared_ptr<Images>> images;  // until the GPU is done
  };
  struct Target {
    VkImageView view{};
    VkFramebuffer framebuffer{};
    VkSemaphore drawn{};
  };

  bool make(Frame& frame) {
    const auto d = device_->device;
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = device_->family;
    if (vkCreateCommandPool(d, &pool, nullptr, &frame.pool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    commands.commandPool = frame.pool;
    commands.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(d, &commands, &frame.commands) != VK_SUCCESS) return false;
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkCreateFence(d, &fence, nullptr, &frame.fence) != VK_SUCCESS ||
        vkCreateSemaphore(d, &semaphore, nullptr, &frame.acquired) != VK_SUCCESS)
      return false;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxDraws};
    VkDescriptorPoolCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    descriptors.maxSets = kMaxDraws;
    descriptors.poolSizeCount = 1;
    descriptors.pPoolSizes = &size;
    if (vkCreateDescriptorPool(d, &descriptors, nullptr, &frame.descriptors) != VK_SUCCESS) return false;
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size = kVertexBytes;
    buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (vkCreateBuffer(d, &buffer, nullptr, &frame.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(d, frame.buffer, &needs);
    VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    memory.allocationSize = needs.size;
    memory.memoryTypeIndex = device_->memory_type(
        needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    void* mapped = nullptr;
    if (memory.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(d, &memory, nullptr, &frame.memory) != VK_SUCCESS ||
        vkBindBufferMemory(d, frame.buffer, frame.memory, 0) != VK_SUCCESS ||
        vkMapMemory(d, frame.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
      return false;
    frame.mapped = static_cast<Vertex*>(mapped);
    return true;
  }

  void open_window(ANativeWindow* window) {
    const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
        vkGetInstanceProcAddr(device_->instance, "vkCreateAndroidSurfaceKHR"));
    if (!create) {
      PHONE_WARN("the game's Vulkan instance was made without VK_KHR_android_surface; nothing can be shown");
      usable_ = false;
      return;
    }
    VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    info.window = window;
    if (const auto result = create(device_->instance, &info, nullptr, &surface_); result != VK_SUCCESS) {
      PHONE_WARN("vkCreateAndroidSurfaceKHR failed: %d", result);
      surface_ = VK_NULL_HANDLE;
    }
  }
  void drop_window() {
    if (!surface_) return;
    drop_swapchain();
    vkDestroySurfaceKHR(device_->instance, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
  }
  void lose_swapchain(VkResult why) {
    if (why == VK_ERROR_DEVICE_LOST) {
      PHONE_WARN("the game's Vulkan device was lost");
      usable_ = false;
      return;
    }
    // Out of date after a resize; a lost surface waits for the next window.
    drop_swapchain();
    if (why == VK_ERROR_SURFACE_LOST_KHR) drop_window();
  }
  void drop_swapchain() {
    if (!swapchain_) return;
    const auto d = device_->device;
    vkQueueWaitIdle(device_->queue);
    for (auto& target : targets_) {
      vkDestroyFramebuffer(d, target.framebuffer, nullptr);
      vkDestroyImageView(d, target.view, nullptr);
      vkDestroySemaphore(d, target.drawn, nullptr);
    }
    targets_.clear();
    for (auto& pipeline : pipelines_) {
      vkDestroyPipeline(d, pipeline, nullptr);
      pipeline = VK_NULL_HANDLE;
    }
    vkDestroyRenderPass(d, pass_, nullptr);
    pass_ = VK_NULL_HANDLE;
    vkDestroySwapchainKHR(d, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    // An acquired image's semaphore may still be signaled: start with fresh ones.
    for (auto& frame : frames_) {
      vkDestroySemaphore(d, frame.acquired, nullptr);
      VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      vkCreateSemaphore(d, &semaphore, nullptr, &frame.acquired);
    }
  }

  bool make_swapchain() {
    const auto d = device_->device;
    const auto p = device_->physical;
    VkBool32 supported = VK_FALSE;
    const auto support = vkGetPhysicalDeviceSurfaceSupportKHR(p, device_->family, surface_, &supported);
    VkSurfaceCapabilitiesKHR surface{};
    const auto able = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(p, surface_, &surface);
    if (!supported || able != VK_SUCCESS || !surface.currentExtent.width || !surface.currentExtent.height) {
      if (!std::exchange(told_, true))
        PHONE_WARN("the game's Vulkan queue family %u cannot show on the screen yet: %d, %d, supported %u, %ux%u",
                   device_->family, support, able, supported, surface.currentExtent.width, surface.currentExtent.height);
      return false;
    }
    std::uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(p, surface_, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(p, surface_, &count, formats.data());
    if (formats.empty()) return false;
    auto format = formats.front();
    for (const auto& f : formats)
      if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) {
        format = f;
        break;
      }
    vkGetPhysicalDeviceSurfacePresentModesKHR(p, surface_, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(p, surface_, &count, modes.data());
    VkSwapchainCreateInfoKHR create{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    create.surface = surface_;
    create.minImageCount = std::max(3u, surface.minImageCount);
    if (surface.maxImageCount) create.minImageCount = std::min(create.minImageCount, surface.maxImageCount);
    create.imageFormat = format.format;
    create.imageColorSpace = format.colorSpace;
    create.imageExtent = extent_ = surface.currentExtent;
    create.imageArrayLayers = 1;
    create.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // The system turns the picture where the panel is mounted another way.
    create.preTransform = surface.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                              ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                              : surface.currentTransform;
    create.compositeAlpha = surface.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    create.presentMode = std::ranges::find(modes, VK_PRESENT_MODE_MAILBOX_KHR) != modes.end()
                             ? VK_PRESENT_MODE_MAILBOX_KHR
                             : VK_PRESENT_MODE_FIFO_KHR;
    create.clipped = VK_TRUE;
    if (const auto result = vkCreateSwapchainKHR(d, &create, nullptr, &swapchain_); result != VK_SUCCESS) {
      PHONE_WARN("vkCreateSwapchainKHR failed: %d", result);
      swapchain_ = VK_NULL_HANDLE;
      return false;
    }

    VkAttachmentDescription attachment{};
    attachment.format = format.format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    const VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &reference;
    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.srcStageMask = dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    pass.attachmentCount = pass.subpassCount = pass.dependencyCount = 1;
    pass.pAttachments = &attachment;
    pass.pSubpasses = &subpass;
    pass.pDependencies = &dependency;
    bool ok = vkCreateRenderPass(d, &pass, nullptr, &pass_) == VK_SUCCESS;

    vkGetSwapchainImagesKHR(d, swapchain_, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(d, swapchain_, &count, images.data());
    targets_.assign(count, {});
    for (std::uint32_t i = 0; ok && i < count; ++i) {
      VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      view.image = images[i];
      view.viewType = VK_IMAGE_VIEW_TYPE_2D;
      view.format = format.format;
      view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      ok = vkCreateImageView(d, &view, nullptr, &targets_[i].view) == VK_SUCCESS;
      if (!ok) break;
      VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
      framebuffer.renderPass = pass_;
      framebuffer.attachmentCount = framebuffer.layers = 1;
      framebuffer.pAttachments = &targets_[i].view;
      framebuffer.width = extent_.width;
      framebuffer.height = extent_.height;
      VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      ok = vkCreateFramebuffer(d, &framebuffer, nullptr, &targets_[i].framebuffer) == VK_SUCCESS &&
           vkCreateSemaphore(d, &semaphore, nullptr, &targets_[i].drawn) == VK_SUCCESS;
    }
    ok = ok && pipeline({}) && pipeline({.blend = true});  // the usual ones; others when they are first needed
    if (!ok) {
      PHONE_WARN("could not prepare the screen's Vulkan targets");
      drop_swapchain();
      usable_ = false;
      return false;
    }
    PHONE_LOG("Showing the game on the screen, %ux%u", extent_.width, extent_.height);
    return true;
  }

  VkPipeline pipeline(const Draw& draw) {
    auto& out = pipelines_[draw.blend ? 1 + 4 * std::size_t(draw.picture) + std::size_t(draw.below) : 0];
    if (!out && !make_pipeline(out, draw)) out = VK_NULL_HANDLE;
    return out;
  }
  bool make_pipeline(VkPipeline& out, const Draw& draw) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; ++i) {
      stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
      stages[i].module = shaders_[i];
      stages[i].pName = "main";
    }
    const VkVertexInputBindingDescription buffer{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[]{{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                                                         {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)}};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &buffer;
    input.vertexAttributeDescriptionCount = 2;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    const VkViewport viewport{0, 0, float(extent_.width), float(extent_.height), 0, 1};
    const VkRect2D scissor{{0, 0}, extent_};
    VkPipelineViewportStateCreateInfo view{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    view.viewportCount = view.scissorCount = 1;
    view.pViewports = &viewport;
    view.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState color{};
    constexpr VkBlendFactor shares[]{VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
    color.blendEnable = draw.blend;
    color.srcColorBlendFactor = color.srcAlphaBlendFactor = shares[std::size_t(draw.picture)];
    color.dstColorBlendFactor = color.dstAlphaBlendFactor = shares[std::size_t(draw.below)];
    color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blending.attachmentCount = 1;
    blending.pAttachments = &color;
    VkGraphicsPipelineCreateInfo create{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    create.stageCount = 2;
    create.pStages = stages;
    create.pVertexInputState = &input;
    create.pInputAssemblyState = &assembly;
    create.pViewportState = &view;
    create.pRasterizationState = &raster;
    create.pMultisampleState = &samples;
    create.pColorBlendState = &blending;
    create.layout = layout_;
    create.renderPass = pass_;
    return vkCreateGraphicsPipelines(device_->device, VK_NULL_HANDLE, 1, &create, nullptr, &out) == VK_SUCCESS;
  }

  void record(Frame& frame, std::uint32_t index, std::span<const Draw> draws) {
    const auto d = device_->device;
    vkResetDescriptorPool(d, frame.descriptors, 0);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(frame.commands, &begin);
    std::vector<VkImageMemoryBarrier> barriers;
    std::vector<VkImage> seen;
    for (const auto& draw : draws) {
      auto& images = static_cast<VulkanImages&>(*draw.images);
      const auto image = images.image(draw.index);
      frame.images.push_back(draw.images);
      if (std::ranges::find(seen, image) != seen.end()) continue;
      seen.push_back(image);
      if (images.copied()) {
        images.refresh(frame.commands);
        continue;
      }
      VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
      barrier.oldLayout = device_->left;
      barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
      barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.image = image;
      barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
      barriers.push_back(barrier);
    }
    if (!barriers.empty())
      vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                           nullptr, 0, nullptr, std::uint32_t(barriers.size()), barriers.data());
    const VkClearValue clear{{{0, 0, 0, 1}}};
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = pass_;
    pass.framebuffer = targets_[index].framebuffer;
    pass.renderArea.extent = extent_;
    pass.clearValueCount = 1;
    pass.pClearValues = &clear;
    vkCmdBeginRenderPass(frame.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    const VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.buffer, &zero);
    std::uint32_t used = 0, drawn = 0;
    for (const auto& draw : draws) {
      const auto& images = static_cast<const VulkanImages&>(*draw.images);
      const auto view = images.view(draw.index, draw.layer);
      const auto count = std::uint32_t(draw.triangles.size());
      const auto how = pipeline(draw);
      if (!view || !how || drawn == kMaxDraws || (used + count) * sizeof(Vertex) > kVertexBytes) continue;
      VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
      allocate.descriptorPool = frame.descriptors;
      allocate.descriptorSetCount = 1;
      allocate.pSetLayouts = &set_layout_;
      VkDescriptorSet set{};
      if (vkAllocateDescriptorSets(d, &allocate, &set) != VK_SUCCESS) continue;
      const VkDescriptorImageInfo source{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      write.dstSet = set;
      write.descriptorCount = 1;
      write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      write.pImageInfo = &source;
      vkUpdateDescriptorSets(d, 1, &write, 0, nullptr);
      std::memcpy(frame.mapped + used, draw.triangles.data(), count * sizeof(Vertex));
      const Constants constants{draw.scale, draw.bias, images.encode(), !draw.blend, draw.premultiplied};
      vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, how);
      vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
      vkCmdPushConstants(frame.commands, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(constants), &constants);
      vkCmdDraw(frame.commands, count, 1, used, 0);
      used += count;
      ++drawn;
    }
    vkCmdEndRenderPass(frame.commands);
    // The game gets its images back as it released them.
    for (auto& barrier : barriers) {
      std::swap(barrier.oldLayout, barrier.newLayout);
      barrier.srcAccessMask = 0;
      barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    }
    if (!barriers.empty())
      vkCmdPipelineBarrier(frame.commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                           nullptr, 0, nullptr, std::uint32_t(barriers.size()), barriers.data());
    vkEndCommandBuffer(frame.commands);
  }

  std::shared_ptr<Device> device_;
  bool blind_ = false;
  int missed_ = 0;
  std::vector<std::int64_t> formats_;
  VkSampler sampler_{};
  VkDescriptorSetLayout set_layout_{};
  VkPipelineLayout layout_{};
  std::array<VkShaderModule, 2> shaders_{};
  std::array<Frame, 2> frames_;
  std::size_t next_ = 0;
  VkSurfaceKHR surface_{};
  VkSwapchainKHR swapchain_{};
  VkExtent2D extent_{};
  VkRenderPass pass_{};
  std::array<VkPipeline, 17> pipelines_{};  // one that covers what is below, and one for each way to mix with it
  std::vector<Target> targets_;
  std::uint64_t generation_ = 0;
  bool usable_ = false, told_ = false;
};
}  // namespace

std::unique_ptr<Compositor> make_vulkan_compositor(const XrGraphicsBindingVulkanKHR& binding, VkImageLayout left) {
  auto device = std::make_shared<Device>();
  device->instance = binding.instance;
  device->physical = binding.physicalDevice;
  device->device = binding.device;
  device->family = binding.queueFamilyIndex;
  device->left = left;
  vkGetDeviceQueue(binding.device, binding.queueFamilyIndex, binding.queueIndex, &device->queue);
  auto out = std::make_unique<VulkanCompositor>(std::move(device));
  if (!out->init()) {
    PHONE_WARN("could not prepare Vulkan output");
    return nullptr;
  }
  return out;
}
}  // namespace flat::phone
