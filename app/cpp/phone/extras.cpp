// SPDX-License-Identifier: GPL-3.0-or-later
// Parts of a headset's system that some games do not start without, as far as a
// phone has them: a view of the room around the player (XR_FB_passthrough), which
// is a plain grey here, and counters of how hard the headset works, of which there
// are none.
#include "phone/runtime.h"

namespace flat::phone {
namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
#define API XRAPI_ATTR XrResult XRAPI_CALL

struct Room : Object {
  bool on = false;
};
struct RoomLayer : Object {
  std::weak_ptr<Room> room;
  bool on = false;
};
struct RoomShape : Object {};  // a hole in the game's world that shows the room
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
API start_room(XrPassthroughFB handle) { return turn<Room>(handle, true); }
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
    layer->on = info->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
  }
  return result;
}
API destroy_layer(XrPassthroughLayerFB handle) { return destroy<RoomLayer>(handle); }
API pause_layer(XrPassthroughLayerFB handle) { return turn<RoomLayer>(handle, false); }
API resume_layer(XrPassthroughLayerFB handle) { return turn<RoomLayer>(handle, true); }
API style_layer(XrPassthroughLayerFB handle, const XrPassthroughStyleFB* style) {
  Lock lock(g_lock);
  return !get<RoomLayer>(handle) ? XR_ERROR_HANDLE_INVALID : style ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}
API create_shape(XrSession session, const XrGeometryInstanceCreateInfoFB* info, XrGeometryInstanceFB* out) {
  Lock lock(g_lock);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  std::shared_ptr<RoomShape> shape;
  return create(session, out, shape);
}
API destroy_shape(XrGeometryInstanceFB handle) { return destroy<RoomShape>(handle); }
API move_shape(XrGeometryInstanceFB handle, const XrGeometryInstanceTransformFB* to) {
  Lock lock(g_lock);
  return !get<RoomShape>(handle) ? XR_ERROR_HANDLE_INVALID : to ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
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
    {"xrCreateGeometryInstanceFB", plain(create_shape)},
    {"xrDestroyGeometryInstanceFB", plain(destroy_shape)},
    {"xrGeometryInstanceSetTransformFB", plain(move_shape)},
    {"xrEnumeratePerformanceMetricsCounterPathsMETA", plain(counters)},
    {"xrSetPerformanceMetricsStateMETA", plain(set_counting)},
    {"xrGetPerformanceMetricsStateMETA", plain(get_counting)},
    {"xrQueryPerformanceMetricsCounterMETA", plain(counter)},
};
}  // namespace

bool shows_room(XrPassthroughLayerFB handle) {
  const auto layer = get<RoomLayer>(handle);
  const auto room = layer ? layer->room.lock() : nullptr;
  return room && layer->on && room->on;
}

PFN_xrVoidFunction find_extra_function(std::string_view name) {
  for (const auto& entry : kFunctions)
    if (entry.name == name) return entry.function;
  return nullptr;
}
}  // namespace flat::phone
