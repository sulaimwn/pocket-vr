// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/layers.h"

#include "phone/math.h"

#include <array>

namespace flat::phone {
namespace {
struct Rect { float left, bottom, right, top; };  // texture coordinates; bottom is the picture's

Rect picture(const XrSwapchainSubImage& sub, const LayerImage& image, bool bottom_up) {
  const float x = float(sub.imageRect.offset.x) / image.width, y = float(sub.imageRect.offset.y) / image.height;
  const float w = float(sub.imageRect.extent.width) / image.width, h = float(sub.imageRect.extent.height) / image.height;
  return bottom_up ? Rect{x, y, x + w, y + h} : Rect{x, y + h, x + w, y};
}

struct Projection {
  float left, right, up, down;
  explicit Projection(const XrFovf& f)
      : left(std::tan(f.angleLeft)), right(std::tan(f.angleRight)), up(std::tan(f.angleUp)), down(std::tan(f.angleDown)) {}
  // Only left to right and bottom to top matter: every layer draws over the last.
  Vertex operator()(XrVector3f p, float u, float v) const {
    const float w = -p.z;
    return {(2 * p.x - (right + left) * w) / (right - left), (2 * p.y - (up + down) * w) / (up - down), 0, w, u, v};
  }
};

using Triangle = std::array<Vertex, 3>;
// Cuts away what lies behind the eye. w is the distance in front of it.
void add_triangle(const Triangle& t, std::vector<Vertex>& out) {
  constexpr float near = 0.01f;
  std::array<Vertex, 4> kept;
  int count = 0;
  for (int i = 0; i < 3; ++i) {
    const auto &a = t[i], &b = t[(i + 1) % 3];
    if (a.w >= near) kept[count++] = a;
    if ((a.w >= near) != (b.w >= near)) {
      const float s = (near - a.w) / (b.w - a.w);
      const auto mix = [&](float p, float q) { return p + (q - p) * s; };
      kept[count++] = {mix(a.x, b.x), mix(a.y, b.y), 0, near, mix(a.u, b.u), mix(a.v, b.v)};
    }
  }
  for (int i = 2; i < count; ++i) out.insert(out.end(), {kept[0], kept[i - 1], kept[i]});
}
// A grid over [0, 1]²: `at` gives its points before the eye.
template <class At>
void add_grid(int columns, int rows, const Projection& project, const Rect& r, At&& at, std::vector<Vertex>& out) {
  const auto vertex = [&](int i, int j) {
    const float s = float(i) / columns, t = float(j) / rows;
    return project(at(s, t), r.left + (r.right - r.left) * s, r.bottom + (r.top - r.bottom) * t);
  };
  for (int j = 0; j < rows; ++j)
    for (int i = 0; i < columns; ++i) {
      const auto a = vertex(i, j), b = vertex(i + 1, j), c = vertex(i + 1, j + 1), d = vertex(i, j + 1);
      add_triangle({a, b, c}, out);
      add_triangle({a, c, d}, out);
    }
}

// A rect that hangs over the image's edge is taken, as a Quest does: Unreal's
// Meta plugin rounds a pixel past it and OVRPlugin starts before it. The
// sampler repeats the edge there.
XrResult check(const XrSwapchainSubImage& sub, const LayerContext& context, LayerImage& image) {
  if (!context.image(sub.swapchain, image) || image.faces != 1) return XR_ERROR_LAYER_INVALID;
  const auto& r = sub.imageRect;
  const std::int64_t width = image.width, height = image.height;
  if (r.extent.width <= 0 || r.extent.height <= 0 || r.offset.x >= width || r.offset.y >= height ||
      std::int64_t(r.offset.x) + r.extent.width <= 0 || std::int64_t(r.offset.y) + r.extent.height <= 0)
    return XR_ERROR_SWAPCHAIN_RECT_INVALID;
  return XR_SUCCESS;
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
    if (!layer.viewCount || !layer.views || !context.space(layer.space, space)) continue;
    eye = compose(space, layer.views[0].pose);
    placed = true;
  }
  if (!placed) context.space(XR_NULL_HANDLE, eye);  // the head

  for (std::uint32_t i = 0; i < info.layerCount; ++i) {
    const auto* header = info.layers[i];
    if (!header) return XR_ERROR_LAYER_INVALID;
    XrPosef space;
    if (!context.space(header->space, space)) {
      if (header->space == XR_NULL_HANDLE) return XR_ERROR_HANDLE_INVALID;
      continue;
    }
    Draw draw;
    draw.blend = header->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    draw.premultiplied = !(header->layerFlags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT);
    bool flip = false;  // the image's rows run the other way
    for (auto* item = static_cast<const XrBaseInStructure*>(header->next); item; item = item->next)
      if (item->type == XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR) {
        const auto& color = *reinterpret_cast<const XrCompositionLayerColorScaleBiasKHR*>(item);
        draw.scale = color.colorScale;
        draw.bias = color.colorBias;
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
        const auto& layer = *reinterpret_cast<const XrCompositionLayerProjection*>(header);
        if (layer.viewCount != 2 || !layer.views) return XR_ERROR_VALIDATION_FAILURE;
        LayerImage other;
        // The right eye is not shown: only its image has to exist.
        if (!context.image(layer.views[1].subImage.swapchain, other) || other.faces != 1) return XR_ERROR_LAYER_INVALID;
        const auto& view = layer.views[0];
        if (const auto result = use(view.subImage); XR_FAILED(result)) return result;
        // Each picture lies at its own directions; the eye does not move from it.
        const auto turn = in_eye(view.pose).orientation;
        const Projection f(view.fov);
        add_grid(1, 1, project, picture(view.subImage, image, bottom_up), [&](float s, float t) {
          return rotate(turn, {f.left + (f.right - f.left) * s, f.down + (f.up - f.down) * t, -1});
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_QUAD: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerQuad*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT) continue;
        const auto pose = in_eye(layer.pose);
        add_grid(1, 1, project, picture(layer.subImage, image, bottom_up), [&](float s, float t) {
          return pose.position + rotate(pose.orientation, {(s - 0.5f) * layer.size.width, (t - 0.5f) * layer.size.height, 0});
        }, draw.triangles);
        break;
      }
      case XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR: {
        const auto& layer = *reinterpret_cast<const XrCompositionLayerCylinderKHR*>(header);
        if (const auto result = use(layer.subImage); XR_FAILED(result)) return result;
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT || layer.aspectRatio <= 0) continue;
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
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT) continue;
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
        if (layer.eyeVisibility == XR_EYE_VISIBILITY_RIGHT || layer.scale.x == 0 || layer.scale.y == 0) continue;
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
        if (s0 >= s1 || r0 >= r1) continue;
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
      default:
        return XR_ERROR_LAYER_INVALID;
    }
    if (!draw.triangles.empty()) out.push_back(std::move(draw));
  }
  return XR_SUCCESS;
}
}  // namespace flat::phone
