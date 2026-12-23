// SPDX-License-Identifier: GPL-3.0-or-later
// A frame's composition layers as triangles on the phone's screen.
#pragma once
#include "phone/compositor.h"

#include <functional>

namespace flat::phone {
struct LayerImage {
  std::shared_ptr<Images> images;
  std::uint32_t index = 0, width = 0, height = 0, faces = 1;
};
struct LayerContext {
  XrFovf fov;  // the screen's
  bool bottom_up = false;
  bool image_layout = false;  // the game enabled XR_FB_composition_layer_image_layout
  std::function<bool(XrSwapchain, LayerImage&)> image;
  // A space's pose in the stage; false when it has none.
  std::function<bool(XrSpace, XrPosef&)> space;
  // The player's room, as its cameras would show it, is to be seen behind the layers.
  std::function<void(XrPassthroughLayerFB)> room;
};
// XR_SUCCESS, or why the frame is refused. Layers the left eye does not see give nothing.
XrResult build_draws(const XrFrameEndInfo& info, const LayerContext& context, std::vector<Draw>& out);
}  // namespace flat::phone
