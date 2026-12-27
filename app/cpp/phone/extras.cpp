// SPDX-License-Identifier: GPL-3.0-or-later
// Parts of a headset's system that some games do not start without, as far as a
// phone has them: a view of the room around the player (XR_FB_passthrough), which
// is a made-up one here (room.h), and counters of how hard the headset works, of
// which there are none.
#include "phone/room.h"
#include "phone/runtime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace flat::phone {
namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
#define API XRAPI_ATTR XrResult XRAPI_CALL

struct Room : Object {
  bool on = false;
  int turns = 0;  // how often it was switched on
};
// A table of colours, which a game may change while layers use it (XR_META_passthrough_color_lut).
struct ColourTable : Object {
  std::shared_ptr<const RoomTable> table;
};
struct RoomLayer : Object {
  std::weak_ptr<Room> room;
  bool on = false;
  XrPassthroughLayerPurposeFB purpose = XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
  float opacity = 1;
  RoomLook look;
  std::shared_ptr<ColourTable> table, other;
  int told = -1;  // the turn of its room in which the game heard that it is on the screen
};
// What a picture of the room is painted with. A lock of its own: it is painted while a frame is drawn.
struct SharedLook {
  std::mutex mutex;
  RoomLook look;
};
class RoomPicture final : public Pixels {
 public:
  explicit RoomPicture(std::shared_ptr<SharedLook> shared) : shared_(std::move(shared)) {}
  bool read(void* rgba) override {
    {
      std::lock_guard lock(shared_->mutex);
      if (painted_ && *painted_ == shared_->look) return false;
      painted_ = shared_->look;
    }
    paint_room(*painted_, static_cast<std::uint8_t*>(rgba));
    return true;
  }

 private:
  const std::shared_ptr<SharedLook> shared_;
  std::optional<RoomLook> painted_;
};
// A shape of a game's own (XR_FB_triangle_mesh).
struct Shape : Object {
  std::vector<XrVector3f> vertices;
  std::vector<std::uint32_t> indices;
  std::uint32_t used = 0, triangles = 0;  // of the vertices, and of three indices each
};
// One of them as a window to the room.
struct RoomShape : Object {
  std::weak_ptr<RoomLayer> layer;
  std::shared_ptr<Shape> shape;
  std::shared_ptr<Space> base;
  XrPosef pose = kIdentity;
  XrVector3f scale{1, 1, 1};
};
[[clang::no_destroy]] std::vector<std::weak_ptr<RoomShape>> g_windows;
std::weak_ptr<Room> g_room;  // the one made last

template <class T, class Handle>
XrResult create(XrSession session, Handle* out, std::shared_ptr<T>& made) {
  if (!get<Session>(session)) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  made = std::make_shared<T>();
  *out = to_handle<Handle>(add_object(made));
  return XR_SUCCESS;
}
template <class T, class Handle>
XrResult destroy(Handle handle) {
  Lock lock(g_lock);
  if (!get<T>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
template <class T, class Handle>
XrResult turn(Handle handle, bool on) {
  Lock lock(g_lock);
  const auto object = get<T>(handle);
  if (!object) return XR_ERROR_HANDLE_INVALID;
  object->on = on;
  return XR_SUCCESS;
}

API create_room(XrSession session, const XrPassthroughCreateInfoFB* info, XrPassthroughFB* out) {
  Lock lock(g_lock);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  std::shared_ptr<Room> room;
  const auto result = create(session, out, room);
  if (room) room->on = info->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
  if (room) g_room = room;
  return result;
}
API destroy_room(XrPassthroughFB handle) { return destroy<Room>(handle); }
API start_room(XrPassthroughFB handle) {
  Lock lock(g_lock);
  if (const auto room = get<Room>(handle); room && !room->on) ++room->turns;
  return turn<Room>(handle, true);
}
API pause_room(XrPassthroughFB handle) { return turn<Room>(handle, false); }
API create_layer(XrSession session, const XrPassthroughLayerCreateInfoFB* info, XrPassthroughLayerFB* out) {
  Lock lock(g_lock);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  // Meta's plugins 1.76 to 1.82 (Unity games of 2022 and 2023) do not say which room.
  const auto room = info->passthrough == XR_NULL_HANDLE ? g_room.lock() : get<Room>(info->passthrough);
  if (!room) return XR_ERROR_HANDLE_INVALID;
  std::shared_ptr<RoomLayer> layer;
  const auto result = create(session, out, layer);
  if (layer) {
    layer->room = room;
    layer->purpose = info->purpose;
    layer->on = info->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
  }
  return result;
}
API destroy_layer(XrPassthroughLayerFB handle) { return destroy<RoomLayer>(handle); }
API pause_layer(XrPassthroughLayerFB handle) {
  Lock lock(g_lock);
  if (const auto layer = get<RoomLayer>(handle)) layer->told = -1;
  return turn<RoomLayer>(handle, false);
}
API resume_layer(XrPassthroughLayerFB handle) { return turn<RoomLayer>(handle, true); }
API style_layer(XrPassthroughLayerFB handle, const XrPassthroughStyleFB* style) {
  Lock lock(g_lock);
  const auto layer = get<RoomLayer>(handle);
  if (!layer) return XR_ERROR_HANDLE_INVALID;
  if (!style) return XR_ERROR_VALIDATION_FAILURE;
  layer->opacity = std::clamp(style->textureOpacityFactor, 0.f, 1.f);
  RoomLook look;
  if (const auto* one = chained<XrPassthroughBrightnessContrastSaturationFB>(style->next, XR_TYPE_PASSTHROUGH_BRIGHTNESS_CONTRAST_SATURATION_FB)) {
    look.brightness = one->brightness;
    look.contrast = one->contrast;
    look.saturation = one->saturation;
  }
  if (const auto* one = chained<XrPassthroughColorMapMonoToMonoFB>(style->next, XR_TYPE_PASSTHROUGH_COLOR_MAP_MONO_TO_MONO_FB)) {
    look.maps_light = true;
    std::ranges::copy(one->textureColorMap, look.light.begin());
  }
  if (const auto* one = chained<XrPassthroughColorMapMonoToRgbaFB>(style->next, XR_TYPE_PASSTHROUGH_COLOR_MAP_MONO_TO_RGBA_FB)) {
    look.maps_colour = true;
    std::ranges::copy(one->textureColorMap, look.colour.begin());
  }
  layer->table = layer->other = nullptr;
  if (const auto* one = chained<XrPassthroughColorMapLutMETA>(style->next, XR_TYPE_PASSTHROUGH_COLOR_MAP_LUT_META)) {
    layer->table = get<ColourTable>(one->colorLut);
    look.share = one->weight;
  }
  if (const auto* one = chained<XrPassthroughColorMapInterpolatedLutMETA>(style->next, XR_TYPE_PASSTHROUGH_COLOR_MAP_INTERPOLATED_LUT_META)) {
    layer->other = get<ColourTable>(one->sourceColorLut);
    layer->table = get<ColourTable>(one->targetColorLut);
    look.share = one->weight;
  }
  layer->look = look;
  return XR_SUCCESS;
}
// Null when the bytes are not as many as such a table has.
std::shared_ptr<const RoomTable> read_table(std::uint32_t size, std::uint32_t channels, const XrPassthroughColorLutDataMETA& data) {
  if (!data.buffer || data.bufferSize != size * size * size * channels) return nullptr;
  auto table = std::make_shared<RoomTable>();
  table->size = size;
  table->channels = channels;
  table->colours.assign(data.buffer, data.buffer + data.bufferSize);
  return table;
}
API create_table(XrPassthroughFB room, const XrPassthroughColorLutCreateInfoMETA* info, XrPassthroughColorLutMETA* out) {
  Lock lock(g_lock);
  if (!get<Room>(room)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out || info->resolution < 2 || info->resolution > 64 || (info->resolution & (info->resolution - 1)) ||
      (info->channels != XR_PASSTHROUGH_COLOR_LUT_CHANNELS_RGB_META && info->channels != XR_PASSTHROUGH_COLOR_LUT_CHANNELS_RGBA_META))
    return XR_ERROR_VALIDATION_FAILURE;
  auto made = std::make_shared<ColourTable>();
  made->table = read_table(info->resolution, info->channels == XR_PASSTHROUGH_COLOR_LUT_CHANNELS_RGBA_META ? 4 : 3, info->data);
  if (!made->table) return XR_ERROR_PASSTHROUGH_COLOR_LUT_BUFFER_SIZE_MISMATCH_META;
  *out = to_handle<XrPassthroughColorLutMETA>(add_object(made));
  return XR_SUCCESS;
}
API destroy_table(XrPassthroughColorLutMETA handle) { return destroy<ColourTable>(handle); }
API update_table(XrPassthroughColorLutMETA handle, const XrPassthroughColorLutUpdateInfoMETA* info) {
  Lock lock(g_lock);
  const auto held = get<ColourTable>(handle);
  if (!held) return XR_ERROR_HANDLE_INVALID;
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  auto table = read_table(held->table->size, held->table->channels, info->data);
  if (!table) return XR_ERROR_PASSTHROUGH_COLOR_LUT_BUFFER_SIZE_MISMATCH_META;
  held->table = std::move(table);
  return XR_SUCCESS;
}
API create_shape(XrSession session, const XrGeometryInstanceCreateInfoFB* info, XrGeometryInstanceFB* out) {
  Lock lock(g_lock);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  const auto layer = get<RoomLayer>(info->layer);
  const auto mesh = get<Shape>(info->mesh);
  const auto base = get<Space>(info->baseSpace);
  if (!layer || !mesh || !base) return XR_ERROR_HANDLE_INVALID;
  std::shared_ptr<RoomShape> window;
  const auto result = create(session, out, window);
  if (!window) return result;
  window->layer = layer;
  window->shape = mesh;
  window->base = base;
  window->pose = info->pose;
  window->scale = info->scale;
  std::erase_if(g_windows, [](const auto& w) { return w.expired(); });
  g_windows.push_back(window);
  return result;
}
API destroy_shape(XrGeometryInstanceFB handle) { return destroy<RoomShape>(handle); }
API move_shape(XrGeometryInstanceFB handle, const XrGeometryInstanceTransformFB* to) {
  Lock lock(g_lock);
  const auto window = get<RoomShape>(handle);
  if (!window) return XR_ERROR_HANDLE_INVALID;
  if (!to) return XR_ERROR_VALIDATION_FAILURE;
  const auto base = get<Space>(to->baseSpace);
  if (!base) return XR_ERROR_HANDLE_INVALID;
  window->base = base;
  window->pose = to->pose;
  window->scale = to->scale;
  return XR_SUCCESS;
}

API create_mesh(XrSession session, const XrTriangleMeshCreateInfoFB* info, XrTriangleMeshFB* out) {
  Lock lock(g_lock);
  const bool changes = info && info->flags & XR_TRIANGLE_MESH_MUTABLE_BIT_FB;
  if (!info || !info->vertexCount || !info->triangleCount || info->vertexCount > 1'000'000 || info->triangleCount > 1'000'000 ||
      (!changes && (!info->vertexBuffer || !info->indexBuffer)))
    return XR_ERROR_VALIDATION_FAILURE;
  std::shared_ptr<Shape> shape;
  const auto result = create(session, out, shape);
  if (!shape) return result;
  shape->vertices.resize(info->vertexCount);
  shape->indices.resize(std::size_t(info->triangleCount) * 3);
  if (info->vertexBuffer) std::copy_n(info->vertexBuffer, shape->vertices.size(), shape->vertices.begin());
  if (info->indexBuffer) std::copy_n(info->indexBuffer, shape->indices.size(), shape->indices.begin());
  if (info->vertexBuffer && info->indexBuffer) shape->used = info->vertexCount, shape->triangles = info->triangleCount;
  return result;
}
API destroy_mesh(XrTriangleMeshFB handle) { return destroy<Shape>(handle); }
API mesh_vertices(XrTriangleMeshFB handle, XrVector3f** out) {
  Lock lock(g_lock);
  const auto shape = get<Shape>(handle);
  if (!shape) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  *out = shape->vertices.data();
  return XR_SUCCESS;
}
API mesh_indices(XrTriangleMeshFB handle, std::uint32_t** out) {
  Lock lock(g_lock);
  const auto shape = get<Shape>(handle);
  if (!shape) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  *out = shape->indices.data();
  return XR_SUCCESS;
}
API begin_mesh(XrTriangleMeshFB handle) {
  Lock lock(g_lock);
  return get<Shape>(handle) ? XR_SUCCESS : XR_ERROR_HANDLE_INVALID;
}
API end_mesh(XrTriangleMeshFB handle, std::uint32_t vertices, std::uint32_t triangles) {
  Lock lock(g_lock);
  const auto shape = get<Shape>(handle);
  if (!shape) return XR_ERROR_HANDLE_INVALID;
  if (vertices > shape->vertices.size() || std::size_t(triangles) * 3 > shape->indices.size()) return XR_ERROR_VALIDATION_FAILURE;
  shape->used = vertices;
  shape->triangles = triangles;
  return XR_SUCCESS;
}
API begin_vertices(XrTriangleMeshFB handle, std::uint32_t* count) {
  Lock lock(g_lock);
  const auto shape = get<Shape>(handle);
  if (!shape) return XR_ERROR_HANDLE_INVALID;
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = shape->used;
  return XR_SUCCESS;
}
API end_vertices(XrTriangleMeshFB handle) { return begin_mesh(handle); }

// The windows of a layer, as triangles before the eye: those that may be on the screen, and at most one more than these.
constexpr std::size_t kMostWindows = 1000, kMostCorners = 9000;  // of a layer's; the compositor takes twice as many in one frame
std::vector<XrVector3f> windows_of(const std::shared_ptr<RoomLayer>& layer, const XrPosef& eye, XrTime time, const XrFovf& fov) {
  std::vector<XrVector3f> out;
  const auto before = inverse(eye);
  const float left = std::tan(fov.angleLeft), right = std::tan(fov.angleRight), up = std::tan(fov.angleUp), down = std::tan(fov.angleDown);
  const auto unseen = [&](const std::array<XrVector3f, 3>& t) {
    const auto all = [&](auto&& beyond) { return beyond(t[0]) && beyond(t[1]) && beyond(t[2]); };
    return all([](const auto& p) { return p.z >= 0; }) || all([&](const auto& p) { return p.x < -p.z * left; }) ||
           all([&](const auto& p) { return p.x > -p.z * right; }) || all([&](const auto& p) { return p.y > -p.z * up; }) ||
           all([&](const auto& p) { return p.y < -p.z * down; });
  };
  for (const auto& weak : g_windows) {
    const auto window = weak.lock();
    if (!window || window->layer.lock() != layer) continue;
    const auto base = locate(*window->base, time);
    if (!base.valid) continue;
    const auto at = compose(before, compose(base.pose, window->pose));
    const auto& shape = *window->shape;
    for (std::size_t i = 0; i < std::size_t(shape.triangles) * 3 && out.size() <= 3 * kMostWindows; i += 3) {
      const auto *index = &shape.indices[i];
      if (std::max({index[0], index[1], index[2]}) >= shape.used) continue;
      std::array<XrVector3f, 3> corners;
      for (std::size_t k = 0; k < 3; ++k) {
        const auto& v = shape.vertices[index[k]];
        corners[k] = compose(at, {{0, 0, 0, 1}, {v.x * window->scale.x, v.y * window->scale.y, v.z * window->scale.z}}).position;
      }
      if (!unseen(corners)) out.insert(out.end(), corners.begin(), corners.end());
    }
  }
  return out;
}

// Whether a game that can do both begins in the player's room or in its own world.
API preferences(XrSession session, XrPassthroughPreferencesMETA* out) {
  Lock lock(g_lock);
  if (!get<Session>(session)) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  out->flags = rig().get(Setting::sees_room) > 2.5f ? XR_PASSTHROUGH_PREFERENCE_DEFAULT_TO_ACTIVE_BIT_META : 0;
  return XR_SUCCESS;
}

bool g_counting = false;
API counters(XrInstance instance, std::uint32_t, std::uint32_t* count, XrPath*) {
  Lock lock(g_lock);
  if (!get<Instance>(instance)) return XR_ERROR_HANDLE_INVALID;
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = 0;
  return XR_SUCCESS;
}
API set_counting(XrSession session, const XrPerformanceMetricsStateMETA* state) {
  Lock lock(g_lock);
  if (!get<Session>(session)) return XR_ERROR_HANDLE_INVALID;
  if (!state) return XR_ERROR_VALIDATION_FAILURE;
  g_counting = state->enabled;
  return XR_SUCCESS;
}
API get_counting(XrSession session, XrPerformanceMetricsStateMETA* state) {
  Lock lock(g_lock);
  if (!get<Session>(session)) return XR_ERROR_HANDLE_INVALID;
  if (!state) return XR_ERROR_VALIDATION_FAILURE;
  state->enabled = g_counting;
  return XR_SUCCESS;
}
API counter(XrSession, XrPath, XrPerformanceMetricsCounterMETA*) { return XR_ERROR_PATH_UNSUPPORTED; }

struct Function { std::string_view name; PFN_xrVoidFunction function; };
template <class T>
PFN_xrVoidFunction plain(T function) { return reinterpret_cast<PFN_xrVoidFunction>(function); }
const Function kFunctions[]{
    {"xrCreatePassthroughFB", plain(create_room)},
    {"xrDestroyPassthroughFB", plain(destroy_room)},
    {"xrPassthroughStartFB", plain(start_room)},
    {"xrPassthroughPauseFB", plain(pause_room)},
    {"xrCreatePassthroughLayerFB", plain(create_layer)},
    {"xrDestroyPassthroughLayerFB", plain(destroy_layer)},
    {"xrPassthroughLayerPauseFB", plain(pause_layer)},
    {"xrPassthroughLayerResumeFB", plain(resume_layer)},
    {"xrPassthroughLayerSetStyleFB", plain(style_layer)},
    {"xrCreatePassthroughColorLutMETA", plain(create_table)},
    {"xrDestroyPassthroughColorLutMETA", plain(destroy_table)},
    {"xrUpdatePassthroughColorLutMETA", plain(update_table)},
    {"xrCreateGeometryInstanceFB", plain(create_shape)},
    {"xrDestroyGeometryInstanceFB", plain(destroy_shape)},
    {"xrGeometryInstanceSetTransformFB", plain(move_shape)},
    {"xrCreateTriangleMeshFB", plain(create_mesh)},
    {"xrDestroyTriangleMeshFB", plain(destroy_mesh)},
    {"xrTriangleMeshGetVertexBufferFB", plain(mesh_vertices)},
    {"xrTriangleMeshGetIndexBufferFB", plain(mesh_indices)},
    {"xrTriangleMeshBeginUpdateFB", plain(begin_mesh)},
    {"xrTriangleMeshEndUpdateFB", plain(end_mesh)},
    {"xrTriangleMeshBeginVertexBufferUpdateFB", plain(begin_vertices)},
    {"xrTriangleMeshEndVertexBufferUpdateFB", plain(end_vertices)},
    {"xrGetPassthroughPreferencesMETA", plain(preferences)},
    {"xrEnumeratePerformanceMetricsCounterPathsMETA", plain(counters)},
    {"xrSetPerformanceMetricsStateMETA", plain(set_counting)},
    {"xrGetPerformanceMetricsStateMETA", plain(get_counting)},
    {"xrQueryPerformanceMetricsCounterMETA", plain(counter)},
};
}  // namespace

// The room as one of the game's layers shows it: each has colours of its own.
struct RoomView {
  std::weak_ptr<void> layer;
  std::shared_ptr<SharedLook> look = std::make_shared<SharedLook>();
  std::shared_ptr<Images> images;
};

void add_room(Session& session, XrPassthroughLayerFB handle, const XrPosef& eye, XrTime time, std::vector<Draw>& out) {
  [[clang::no_destroy]] static const auto everything = std::make_shared<RoomLayer>();
  const auto layer = handle == XR_NULL_HANDLE ? everything : get<RoomLayer>(handle);
  const auto room = layer ? layer->room.lock() : nullptr;
  if (!layer || (layer != everything && (!room || !layer->on || !room->on)) || !session.compositor) return;
  // Games wait with their own backdrop until the room is seen.
  if (room && std::exchange(layer->told, room->turns) != room->turns && session.instance->extensions.contains("XR_META_passthrough_layer_resumed_event")) {
    XrEventDataPassthroughLayerResumedMETA event{XR_TYPE_EVENT_DATA_PASSTHROUGH_LAYER_RESUMED_META};
    event.layer = handle;
    session.instance->event(event);
  }
  if (layer->opacity <= 0) return;
  auto& views = session.rooms;
  auto view = std::ranges::find_if(views, [&](const auto& v) { return v->layer.lock() == layer; });
  if (view == views.end()) view = std::ranges::find_if(views, [](const auto& v) { return v->layer.expired(); });
  if (view == views.end()) {
    auto made = std::make_shared<RoomView>();
    made->images = session.compositor->create_picture(kRoomPicture, kRoomPicture, std::make_unique<RoomPicture>(made->look));
    if (!made->images) return;
    view = views.insert(views.end(), std::move(made));
  }
  (*view)->layer = layer;
  layer->look.table = layer->table ? layer->table->table : nullptr;
  layer->look.other = layer->other ? layer->other->table : nullptr;
  {
    auto& shared = *(*view)->look;
    std::lock_guard lock(shared.mutex);
    if (shared.look != layer->look) shared.look = layer->look;
  }
  Draw draw;
  draw.images = (*view)->images;
  const auto fov = rig().fov();
  const auto sides = room_sides(eye);
  bool whole = layer->purpose == XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
  if (!whole) {  // only what the game's own windows show of it
    auto windows = windows_of(layer, eye, time, fov);
    // Of a surface with very many pieces, all of the room does as well where the game's own picture comes over it.
    whole = windows.size() > 3 * kMostWindows && out.empty();
    if (!whole) draw.triangles = on_screen(seen_through(sides, windows), fov);
    if (draw.triangles.size() > kMostCorners) {
      if (out.empty()) whole = true;
      else draw.triangles.resize(kMostCorners);
    }
  }
  if (whole) draw.triangles = on_screen(sides, fov);
  if (draw.triangles.empty()) return;
  draw.blend = true;
  const float seen = layer->opacity;
  // Its pieces lie over each other. With nothing below them they are made darker, not transparent.
  draw.scale = {seen, seen, seen, out.empty() ? 1 : seen};
  out.push_back(std::move(draw));
}

PFN_xrVoidFunction find_extra_function(std::string_view name) {
  for (const auto& entry : kFunctions)
    if (entry.name == name) return entry.function;
  return nullptr;
}
}  // namespace flat::phone
