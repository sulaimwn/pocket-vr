// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/layers.h"
#include "phone/chain.h"

#include <iterator>
#include <mutex>
#include <set>
#include <utility>

namespace flat::phone {
namespace {
template <class... T> bool is_real(float first, T... rest) { return std::isfinite(first) && (std::isfinite(rest) && ...); }
bool is_real(const XrQuaternionf& q) { return is_real(q.x, q.y, q.z, q.w); }
bool is_real(const XrPosef& p) { return is_real(p.orientation) && is_real(p.position.x, p.position.y, p.position.z); }

Rect picture(const XrSwapchainSubImage& sub, const LayerImage& image, bool bottom_up) {
  const float x = float(sub.imageRect.offset.x) / image.width, y = float(sub.imageRect.offset.y) / image.height;
  const float w = float(sub.imageRect.extent.width) / image.width, h = float(sub.imageRect.extent.height) / image.height;
  return bottom_up ? Rect{x, y, x + w, y + h} : Rect{x, y + h, x + w, y};
}

// A rect that hangs over the image's edge is taken, as a Quest does: Unreal's
// Meta plugin rounds a pixel past it and OVRPlugin starts before it. The
// sampler repeats the edge there.
XrResult check(const XrSwapchainSubImage& sub, const LayerContext& context, LayerImage& image) {
  if (!context.image(sub.swapchain, image) || image.faces != 1) return XR_ERROR_LAYER_INVALID;
  if (!image.images) return XR_SUCCESS;  // it cannot be shown here, and is left out
  const auto& r = sub.imageRect;
  const std::int64_t width = image.width, height = image.height;
  if (r.extent.width <= 0 || r.extent.height <= 0 || r.offset.x >= width || r.offset.y >= height ||
      std::int64_t(r.offset.x) + r.extent.width <= 0 || std::int64_t(r.offset.y) + r.extent.height <= 0)
    return XR_ERROR_SWAPCHAIN_RECT_INVALID;
  return XR_SUCCESS;
}

// The left eye of what the game drew, if it can be shown. The right one is not: only its image has to exist.
XrResult left_eye(const XrCompositionLayerProjection& layer, const LayerContext& context, XrCompositionLayerProjectionView& view, LayerImage& image) {
  if ((context.exact ? layer.viewCount != 2 : !layer.viewCount) || !layer.views) return XR_ERROR_VALIDATION_FAILURE;
  LayerImage other;
  if (context.exact && (!context.image(layer.views[1].subImage.swapchain, other) || other.faces != 1)) return XR_ERROR_LAYER_INVALID;
  view = layer.views[0];
  // A game that is still choosing how large its pictures are sends them without a size (Unity, while it changes its smoothing).
  if (auto& r = view.subImage.imageRect; !context.exact && (r.extent.width <= 0 || r.extent.height <= 0) && context.image(view.subImage.swapchain, other))
    r = {{0, 0}, {std::int32_t(other.width), std::int32_t(other.height)}};
  if (const auto result = check(view.subImage, context, image); XR_FAILED(result)) return result;
  // Where it was drawn from does not matter for itself: it is only looked towards.
  if (!is_real(view.pose.orientation) || !is_real(view.fov.angleLeft, view.fov.angleRight, view.fov.angleUp, view.fov.angleDown)) return XR_ERROR_POSE_INVALID;
  return XR_SUCCESS;
}
// Whether a layer is laid under those before it: it only fills what they let through. Meta's Spatial SDK gives the room last, like this.
bool goes_below(const XrCompositionLayerBaseHeader* header) {
  for (auto* item = header ? static_cast<const XrBaseInStructure*>(header->next) : nullptr; leads_on(item); item = item->next)
    if (item->type == XR_TYPE_COMPOSITION_LAYER_ALPHA_BLEND_FB)
      return reinterpret_cast<const XrCompositionLayerAlphaBlendFB*>(item)->srcFactorColor == XR_BLEND_FACTOR_ONE_MINUS_DST_ALPHA_FB;
  return false;
}
}  // namespace

XrResult build_draws(const XrFrameEndInfo& info, const LayerContext& context, std::vector<Draw>& out) {
  if (info.layerCount && !info.layers) return XR_ERROR_VALIDATION_FAILURE;
  const Projection project(context.fov);
  // The picture is what the game drew: other layers are seen from where it drew it.
  XrPosef eye = kIdentity;
  bool placed = false;
  for (std::uint32_t i = 0; i < info.layerCount && !placed; ++i) {
    if (!info.layers[i] || info.layers[i]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) continue;
    const auto& layer = *reinterpret_cast<const XrCompositionLayerProjection*>(info.layers[i]);
    XrPosef space;
    XrCompositionLayerProjectionView view;
    LayerImage image;
    if (!context.space(layer.space, space) || XR_FAILED(left_eye(layer, context, view, image)) || !is_real(view.pose)) continue;
    eye = compose(space, view.pose);
    placed = true;
  }
  if (!placed) context.space(XR_NULL_HANDLE, eye);  // the head
  if (context.room_behind && context.room) context.room(XR_NULL_HANDLE, eye, out);

  const auto add = [&](const XrCompositionLayerBaseHeader* header) -> XrResult {
    if (!header) return XR_ERROR_LAYER_INVALID;
    if (header->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB) {
      if (context.room) context.room(reinterpret_cast<const XrCompositionLayerPassthroughFB*>(header)->layerHandle, eye, out);
      return XR_SUCCESS;
    }
    XrPosef space;
    if (!context.space(header->space, space)) {
      if (header->space == XR_NULL_HANDLE) return XR_ERROR_HANDLE_INVALID;
      return XR_SUCCESS;
    }
    Draw draw;
    draw.blend = header->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    draw.premultiplied = !(header->layerFlags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT);
    bool flip = false;  // the image's rows run the other way
    for (auto* item = static_cast<const XrBaseInStructure*>(header->next); leads_on(item); item = item->next)
      if (item->type == XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR) {
        const auto& color = *reinterpret_cast<const XrCompositionLayerColorScaleBiasKHR*>(item);
        draw.scale = color.colorScale;
        draw.bias = color.colorBias;
      } else if (item->type == XR_TYPE_COMPOSITION_LAYER_ALPHA_BLEND_FB && context.alpha_blend) {
        const auto& mix = *reinterpret_cast<const XrCompositionLayerAlphaBlendFB*>(item);
        // What is below covers all of the screen as soon as there is anything.
        const auto share = [&](XrBlendFactorFB factor) {
          switch (factor) {
            case XR_BLEND_FACTOR_ZERO_FB: return Share::none;
            case XR_BLEND_FACTOR_SRC_ALPHA_FB: return Share::opacity;
            case XR_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA_FB: return Share::rest;
            case XR_BLEND_FACTOR_DST_ALPHA_FB: return out.empty() ? Share::none : Share::all;
            case XR_BLEND_FACTOR_ONE_MINUS_DST_ALPHA_FB: return out.empty() ? Share::all : Share::none;
            default: return Share::all;
          }
        };
        draw.blend = draw.premultiplied = true;
        draw.picture = share(mix.srcFactorColor);
        draw.below = share(mix.dstFactorColor);
      } else if (item->type == XR_TYPE_COMPOSITION_LAYER_IMAGE_LAYOUT_FB && context.image_layout) {
        flip = reinterpret_cast<const XrCompositionLayerImageLayoutFB*>(item)->flags &
               XR_COMPOSITION_LAYER_IMAGE_LAYOUT_VERTICAL_FLIP_BIT_FB;
      }
    const bool bottom_up = context.bottom_up != flip;
    LayerImage image;
    const auto use = [&](const XrSwapchainSubImage& sub) {
      const auto result = check(sub, context, image);
      draw.images = image.images;
      draw.index = image.index;
      draw.layer = sub.imageArrayIndex;
      return result;
    };
    const auto in_eye = [&](const XrPosef& pose) { return compose(inverse(eye), compose(space, pose)); };
    switch (header->type) {
      case XR_TYPE_COMPOSITION_LAYER_PROJECTION: {
        XrCompositionLayerProjectionView view;
        if (const auto result = left_eye(*reinterpret_cast<const XrCompositionLayerProjection*>(header), context, view, image); XR_FAILED(result)) return result;
        use(view.subImage);
        // Each picture lies at its own directions; the eye does not move from it.
        const auto turn = in_eye({view.pose.orientation, {}}).orientation;
        const Projection f(view.fov);
        add_grid(1, 1, project, picture(view.subImage, image, bottom_up), [&](float s, float t) {
          return rotate(turn, {f.left + (f.right - f.left) * s, f.down + (f.up - f.down) * t, -1});
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_QUAD: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerQuad*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        if (!is_real(layer.pose) || !is_real(layer.size.width, layer.size.height)) return XR_ERROR_POSE_INVALID;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT) return XR_SUCCESS;
        const auto pose = in_eye(layer.pose);
        add_grid(1, 1, project, picture(layer.subImage, image, bottom_up), [&](float s, float t) {
          return pose.position + rotate(pose.orientation, {(s - 0.5f) * layer.size.width, (t - 0.5f) * layer.size.height, 0});
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerCylinderKHR*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        if (!is_real(layer.pose) || !is_real(layer.centralAngle, layer.aspectRatio)) return XR_ERROR_POSE_INVALID;
        // Below zero it is upside down: some games turned Android's surfaces over like that, as others give a panel a height below zero.
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT || layer.aspectRatio == 0) return XR_SUCCESS;
        const auto pose = in_eye(layer.pose);
        // Radius zero or infinite: a cylinder around the eye.
        const bool endless = layer.radius <= 0 || !std::isfinite(layer.radius);
        const float radius = endless ? 1 : layer.radius;
        const float height = radius * layer.centralAngle / layer.aspectRatio;
        add_grid(32, 1, project, picture(layer.subImage, image, bottom_up), [&](float s, float t) {
          const float angle = (s - 0.5f) * layer.centralAngle;
          const auto p = rotate(pose.orientation, {radius * std::sin(angle), (t - 0.5f) * height, -radius * std::cos(angle)});
          return endless ? p : pose.position + p;
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_EQUIRECT2_KHR: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerEquirect2KHR*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        // A video player's, before it knows its film.
        if (!is_real(layer.pose) || !is_real(layer.centralHorizontalAngle, layer.upperVerticalAngle, layer.lowerVerticalAngle)) return XR_ERROR_POSE_INVALID;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT) return XR_SUCCESS;
        const auto pose = in_eye(layer.pose);
        const bool endless = layer.radius <= 0 || !std::isfinite(layer.radius);
        const float radius = endless ? 1 : layer.radius;
        add_grid(48, 24, project, picture(layer.subImage, image, bottom_up), [&](float s, float t) {
          const float across = (s - 0.5f) * layer.centralHorizontalAngle;
          const float up = layer.lowerVerticalAngle + (layer.upperVerticalAngle - layer.lowerVerticalAngle) * t;
          const auto p = rotate(pose.orientation, {radius * std::cos(up) * std::sin(across), radius * std::sin(up),
                                                   -radius * std::cos(up) * std::cos(across)});
          return endless ? p : pose.position + p;
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_EQUIRECT_KHR: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerEquirectKHR*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        if (!is_real(layer.pose) || !is_real(layer.scale.x, layer.scale.y, layer.bias.x, layer.bias.y)) return XR_ERROR_POSE_INVALID;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT || layer.scale.x == 0 || layer.scale.y == 0) return XR_SUCCESS;
        const auto pose = in_eye(layer.pose);
        const bool endless = layer.radius <= 0 || !std::isfinite(layer.radius);
        const float radius = endless ? 1 : layer.radius;
        // The whole sphere's coordinates, from the image's first row, are scaled
        // and moved: only the part that falls on the image is drawn.
        const auto range = [](float scale, float bias) {
          const float a = -bias / scale, b = (1 - bias) / scale;
          return std::pair{std::clamp(std::min(a, b), 0.f, 1.f), std::clamp(std::max(a, b), 0.f, 1.f)};
        };
        const auto [s0, s1] = range(layer.scale.x, layer.bias.x);
        const auto [r0, r1] = range(layer.scale.y, layer.bias.y);
        if (s0 >= s1 || r0 >= r1) return XR_SUCCESS;
        const auto& rect = layer.subImage.imageRect;
        const auto u = [&](float s) {
          return (rect.offset.x + (s * layer.scale.x + layer.bias.x) * rect.extent.width) / image.width;
        };
        const auto v = [&](float r) {
          const float row = r * layer.scale.y + layer.bias.y;
          return (rect.offset.y + (flip ? 1 - row : row) * rect.extent.height) / image.height;
        };
        add_grid(48, 24, project, {u(s0), v(r0), u(s1), v(r1)}, [&](float s, float t) {
          const float row = r0 + (r1 - r0) * t;
          const float across = (s0 + (s1 - s0) * s - 0.5f) * 2 * kPi;
          const float up = ((context.bottom_up ? row : 1 - row) - 0.5f) * kPi;
          const auto p = rotate(pose.orientation, {radius * std::cos(up) * std::sin(across), radius * std::sin(up),
                                                   -radius * std::cos(up) * std::cos(across)});
          return endless ? p : pose.position + p;
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_CUBE_KHR: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerCubeKHR*>(header);
        if (!context.image(layer.swapchain, image) || image.faces != 6) return XR_ERROR_LAYER_INVALID;
        if (!is_real(layer.orientation)) return XR_ERROR_POSE_INVALID;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT) return XR_SUCCESS;
        const auto turn = in_eye({layer.orientation, {}}).orientation;
        // Each side as a picture of its own, without an end: it is only looked towards.
        for (int side = 0; side < 6; ++side) {
          auto one = draw;
          one.images = image.images;
          one.index = image.index;
          one.layer = std::uint32_t(side);
          add_grid(1, 1, project, {0, 0, 1, 1}, [&](float s, float t) {
            const float x = 2 * s - 1, y = 1 - 2 * t;  // t runs down
            const XrVector3f sides[]{{1, y, -x}, {-1, y, x}, {x, 1, -y}, {x, -1, y}, {x, y, 1}, {-x, y, -1}};
            return rotate(turn, sides[side]);
          }, one.triangles);
          if (!one.triangles.empty()) out.push_back(std::move(one));
        }
        return XR_SUCCESS;
      }
      default:
        return XR_ERROR_LAYER_INVALID;
    }
    if (!draw.triangles.empty() && draw.images) out.push_back(std::move(draw));
    return XR_SUCCESS;
  };
  // A layer that cannot be shown costs itself, not the frame. Meta's plug-in, which most of Unity's and Unreal's games have, never gets
  // over a frame that was refused: it shows no picture again. Khronos' exam wants to be told of each.
  for (std::uint32_t i = 0; i < info.layerCount; ++i) {
    std::vector<Draw> above;
    if (context.alpha_blend && goes_below(info.layers[i])) above.swap(out);  // as if it came first
    const auto result = add(info.layers[i]);
    out.insert(out.end(), std::make_move_iterator(above.begin()), std::make_move_iterator(above.end()));
    if (XR_SUCCEEDED(result)) continue;
    if (context.exact) return result;
    [[clang::no_destroy]] static std::set<std::pair<int, int>> told;  // each kind and reason once
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    const auto type = info.layers[i] ? int(info.layers[i]->type) : 0;
    if (told.emplace(type, int(result)).second) PHONE_WARN("a layer of type %d is left out: %d", type, int(result));
  }
  return XR_SUCCESS;
}
}  // namespace flat::phone
