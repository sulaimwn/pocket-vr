// SPDX-License-Identifier: GPL-3.0-or-later
// The phone runtime's objects. One OpenXR instance and one session at a time,
// as games make them; every entry point holds the one lock, except where it
// waits for the next frame or draws.
#pragma once
#include "phone/chain.h"
#include "phone/compositor.h"
#include "phone/rig.h"
#include "phone/xr.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace flat::phone {
extern std::recursive_mutex g_lock;
Rig& rig();
std::int64_t now_ns();  // CLOCK_MONOTONIC, which XrTime is here

// The rig as every call about one display time sees it.
RigState rig_at(XrTime time);

struct Object {
  virtual ~Object() = default;
};
// Handles are never reused, so a stale one is refused.
std::uint64_t add_object(std::shared_ptr<Object> object);
std::shared_ptr<Object> find_object(std::uint64_t handle);
void remove_object(std::uint64_t handle);
template <class T, class Handle>
std::shared_ptr<T> get(Handle handle) {
  return std::dynamic_pointer_cast<T>(find_object((std::uint64_t)(handle)));
}
template <class Handle>
Handle to_handle(std::uint64_t value) {
  return (Handle)(value);
}

struct Instance : Object {
  std::uint64_t handle = 0;
  XrVersion api = 0;
  std::string engine;
  std::set<std::string, std::less<>> extensions;
  std::vector<std::string> paths;  // XrPath n is paths[n - 1]
  std::unordered_map<std::string, XrPath> path_ids;
  std::deque<XrEventDataBuffer> events;
  VkInstance vulkan_instance{};
  PFN_vkGetInstanceProcAddr vulkan_loader{};
  bool requirements_asked = false;
  bool exact = false;  // this is Khronos' exam: it is told of mistakes that a headset lets pass, and that would stop a game
  // Interaction profile to what the game suggested for it.
  std::map<XrPath, std::vector<XrActionSuggestedBinding>> suggested;

  XrPath path(std::string_view text);
  const std::string* text(XrPath path) const;
  template <class T>
  void event(const T& data) {
    XrEventDataBuffer buffer{XR_TYPE_EVENT_DATA_BUFFER};
    static_assert(sizeof(T) <= sizeof(buffer));
    std::memcpy(static_cast<void*>(&buffer), &data, sizeof(T));
    events.push_back(buffer);
  }
};
extern std::shared_ptr<Instance> g_instance;

struct Session;
struct Swapchain : Object {
  std::shared_ptr<Images> images;
  XrSwapchainCreateInfo info;
  std::deque<std::uint32_t> acquired;  // oldest first
  bool waited = false, used = false;
  std::uint32_t next = 0, released = 0;
  bool any_released = false;
  std::unique_ptr<BlindSurface> blind;  // in place of images
};

// Something with a place of its own: a piece of the made-up room, or what a game marked there (scene.cpp).
struct Entity;
const XrPosef& place_of(const Entity& entity);
bool stays(const Entity& entity);  // it is the room's own: several parts of a game share its one handle
struct Action;
struct Space : Object {
  std::weak_ptr<Session> session;
  XrPosef offset{};
  XrReferenceSpaceType reference = XR_REFERENCE_SPACE_TYPE_MAX_ENUM;  // unless an action's
  std::shared_ptr<Action> action;
  XrPath subaction = XR_NULL_PATH;
  std::shared_ptr<Entity> entity;
};
struct Located {
  XrPosef pose = {{0, 0, 0, 1}, {0, 0, 0}};
  XrVector3f linear{}, angular{};
  bool valid = false;
};
// A space in the stage at `time`.
Located locate(const Space& space, XrTime time);

// Frames come one refresh of the screen apart. Late ones start a new beat rather than chase the old one.
struct Beat {
  std::int64_t last = 0;
  std::int64_t next();  // when the next is due
  static std::int64_t period();
};
void sleep_until(std::int64_t time);

struct Session : Object, std::enable_shared_from_this<Session> {
  std::uint64_t handle = 0;
  std::shared_ptr<Instance> instance;
  std::unique_ptr<Compositor> compositor;
  std::mutex present;  // one frame is drawn at a time
  // What the game gave back, and when. Unity does that as the player leaves, with its last frame still being drawn; a headset has them
  // a little longer, too.
  std::vector<std::pair<std::int64_t, std::shared_ptr<Images>>> leaving;
  void leave(std::shared_ptr<Images> images);
  // Spaces that the game has done away with, by their handles. Unity may make its floor anew in every frame, and shows the picture that its
  // other thread draws in the one before.
  struct Gone { std::int64_t since; XrSpace handle; std::shared_ptr<Space> space; };
  std::vector<Gone> gone;
  XrSessionState state = XR_SESSION_STATE_IDLE;
  bool running = false, exiting = false;
  std::int64_t waits = 0;  // since when the game asks for events and has none but that it is idle
  // Frame order and pace.
  bool frame_waited = false, frame_begun = false;
  std::string last_drop;  // why the last frame was not shown, logged when it changes
  std::vector<std::shared_ptr<struct RoomView>> rooms;  // the pictures the made-up room is cut from (extras.cpp)
  unsigned extra_waits = 0;  // frames waited for while an earlier one had not begun
  Beat beat;
  std::condition_variable_any begun;
  // Input (actions.cpp).
  bool attached = false;
  std::set<std::uint64_t> attached_sets;
  std::array<XrPath, 2> profile{};  // for the left and right hand
  bool bare = false;                // they were chosen for bare hands

  void change(XrSessionState to);
  // Follows the activity: ready when shown, stopping when it is not.
  void update();
};
extern std::shared_ptr<Session> g_session;

// The activity shows the game (JNI).
void set_visible(bool visible);
void screen_comes();  // one of the game's is made or comes back, and may hold up Android's main thread before its window is there
bool screen_is_coming();
bool visible();
void vrapi_visible(bool visible);  // the same to a game of the older system (vrapi.cpp)
// What a remote does that such a game may take for the headset's own touchpad: 1 pressed, 2 its Back key, 4 to 32 a
// finger sliding left, right, up or down.
int headset_pad();
int playing();  // the number of the game's VR session, which begins with 1; 0 while there is none
void set_playing(bool on);
// The size of the eye images recommended to the game.
void set_view_size(std::uint32_t width, std::uint32_t height);
std::pair<std::uint32_t, std::uint32_t> view_size();
void set_vibrate(void (*vibrate)(int milliseconds, int strength));  // strength 1 to 255; 0 ms stops
void vibrate(int milliseconds, int strength);
// A game shakes these hands. In games that move by the hands this is a hand on a wall or the floor.
void shake(std::span<const int> hands, std::int64_t nanoseconds, float amplitude);

inline constexpr float kEyeDistance = 0.063f;

// Where an action space's hand is (actions.cpp).
Located locate_action(const Space& space, XrTime time);
bool bare_hands();  // the player has put the controllers away (hand_tracking.cpp)
PFN_xrVoidFunction find_hand_function(std::string_view name);
// The made-up room, where the game shows the player's own (extras.cpp).
void add_room(Session& session, XrPassthroughLayerFB layer, const XrPosef& eye, XrTime time, std::vector<Draw>& out);
PFN_xrVoidFunction find_extra_function(std::string_view name);
PFN_xrVoidFunction find_scene_function(std::string_view name);
void keep_marks_in(const char* file);  // where what a game marks in the room outlasts it
// A game saw what the headset can do, without the room when `short_one`. Meta's own samples end where something is
// missing: one that does gets the room the next time (PhoneSettings.java).
void looks_at_list(bool short_one);
XRAPI_ATTR XrResult XRAPI_CALL get_proc(XrInstance instance, const char* name, PFN_xrVoidFunction* function);
PFN_xrVoidFunction find_action_function(std::string_view name);

inline XrResult copy_text(std::string_view text, std::uint32_t capacity, std::uint32_t* count, char* out) {
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = std::uint32_t(text.size() + 1);
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
  std::memcpy(out, text.data(), text.size());
  out[text.size()] = 0;
  return XR_SUCCESS;
}
template <class T, class Range>
XrResult copy_list(const Range& list, std::uint32_t capacity, std::uint32_t* count, T* out) {
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = std::uint32_t(std::size(list));
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
  std::copy(std::begin(list), std::end(list), out);
  return XR_SUCCESS;
}
template <class T>
const T* chained(const void* next, XrStructureType type) {
  for (auto* item = static_cast<const XrBaseInStructure*>(next); leads_on(item); item = item->next)
    if (item->type == type) return reinterpret_cast<const T*>(item);
  return nullptr;
}
template <class T>
T* chained_out(void* next, XrStructureType type) {
  for (auto* item = static_cast<XrBaseOutStructure*>(next); leads_on(item); item = item->next)
    if (item->type == type) return reinterpret_cast<T*>(item);
  return nullptr;
}
}  // namespace flat::phone
