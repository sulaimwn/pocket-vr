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
  bool alpha_blend = false;   // and XR_FB_composition_layer_alpha_blend
  std::function<bool(XrSwapchain, LayerImage&)> image;
  // A space's pose in the stage; false when it has none.
  std::function<bool(XrSpace, XrPosef&)> space;
  // The player's room, as a headset's cameras would show it to this eye, belongs between the layers before and after.
  std::function<void(XrPassthroughLayerFB, const XrPosef& eye, std::vector<Draw>& out)> room;
  bool room_behind = false;  // all of it, below every layer: `room` is called without a handle
  bool exact = false;        // Khronos' exam: one layer that cannot be shown refuses the frame
};
// XR_SUCCESS, or why the frame is refused. Layers the left eye does not see give nothing, nor do those that cannot be shown.
XrResult build_draws(const XrFrameEndInfo& info, const LayerContext& context, std::vector<Draw>& out);
}  // namespace flat::phone
