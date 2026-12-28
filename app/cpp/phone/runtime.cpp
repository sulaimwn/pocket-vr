// SPDX-License-Identifier: GPL-3.0-or-later
// An OpenXR runtime for a phone's own screen: it runs beside the game, shows the
// left eye full screen and takes its headset and controllers from the touch
// controls (rig.h). It is its own loader: the library is the libopenxr_loader.so
// a game opens (exports.cpp).
#include "phone/runtime.h"

#include <dlfcn.h>
#include <sys/system_properties.h>

#include "phone/game_gles.h"
#include "phone/imports.h"
#include "phone/layers.h"
#include "phone/math.h"

#include <atomic>
#include <openxr/openxr_reflection.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <thread>

namespace flat::phone {
// Never destroyed: a game's threads may still be in a call when its process exits.
[[clang::no_destroy]] std::recursive_mutex g_lock;
[[clang::no_destroy]] std::shared_ptr<Instance> g_instance;
[[clang::no_destroy]] std::shared_ptr<Session> g_session;
std::atomic<int> g_playing{};
int g_sessions{};
namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
constexpr XrSystemId kSystem = 1;
constexpr XrVersion kApi = XR_MAKE_VERSION(1, 1, 0);
constexpr std::uint32_t kMaxImage = 8192, kMaxLayers = 16;
constexpr std::uint32_t kEndless = 256;  // layers: more than any game means

struct Extension { const char* name; std::uint32_t version; };
constexpr Extension kExtensions[]{
#define PHONE_EXTENSION(name, version) {#name, version},
#include "phone/extensions.inc"
#undef PHONE_EXTENSION
};
#define PHONE_EXTENSION(name, version) static_assert(name##_SPEC_VERSION == version);
#include "phone/extensions.inc"
#undef PHONE_EXTENSION

[[clang::no_destroy]] std::map<std::uint64_t, std::shared_ptr<Object>> g_objects;
std::uint64_t g_next_handle = 1;
bool g_visible = false;
bool g_comes = true;  // one of the game's screens does, and its window may not be there yet
std::uint32_t g_view_width = 1280, g_view_height = 720;
void (*g_vibrate)(int, int) = nullptr;
struct Sample { XrTime time; RigState state; };
[[clang::no_destroy]] std::deque<Sample> g_samples;

bool visible_state(XrSessionState s) { return s == XR_SESSION_STATE_VISIBLE || s == XR_SESSION_STATE_FOCUSED; }
}  // namespace

Rig& rig() {
  [[clang::no_destroy]] static Rig value;
  return value;
}
std::int64_t now_ns() {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return std::int64_t(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
}
RigState rig_at(XrTime time) {
  // Every call about one frame's time gets one answer, whenever it comes.
  Lock lock(g_lock);
  for (const auto& sample : g_samples)
    if (sample.time == time) return sample.state;
  const auto state = rig().advance(now_ns());
  g_samples.push_back({time, state});
  if (g_samples.size() > 8) g_samples.pop_front();
  return state;
}

std::uint64_t add_object(std::shared_ptr<Object> object) {
  const auto handle = g_next_handle++;
  g_objects.emplace(handle, std::move(object));
  return handle;
}
std::shared_ptr<Object> find_object(std::uint64_t handle) {
  const auto it = g_objects.find(handle);
  return it == g_objects.end() ? nullptr : it->second;
}
void remove_object(std::uint64_t handle) { g_objects.erase(handle); }

XrPath Instance::path(std::string_view name) {
  std::string key(name);
  if (auto it = path_ids.find(key); it != path_ids.end()) return it->second;
  paths.push_back(key);
  return path_ids.emplace(std::move(key), XrPath(paths.size())).first->second;
}
const std::string* Instance::text(XrPath path) const {
  return path && path <= paths.size() ? &paths[path - 1] : nullptr;
}

void Session::change(XrSessionState to) {
  state = to;
  XrEventDataSessionStateChanged event{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
  event.session = to_handle<XrSession>(handle);
  event.state = to;
  event.time = now_ns();
  instance->event(event);
  PHONE_LOG("session state %d", int(to));
}
void Session::update() {
  // A game that keeps Android's main thread to itself until its session is ready would wait for its window for ever. How long it took for its
  // files before it asked does not count, and neither does a screen that the player has left.
  if (g_comes && state == XR_SESSION_STATE_IDLE && waits && now_ns() - waits > 1'500'000'000) {
    PHONE_LOG("the session is ready although the game has no window yet");
    g_visible = true;
    g_comes = false;
  }
  if (exiting) {
    if (state == XR_SESSION_STATE_FOCUSED) change(XR_SESSION_STATE_VISIBLE);
    if (state == XR_SESSION_STATE_VISIBLE) change(XR_SESSION_STATE_SYNCHRONIZED);
    if (state == XR_SESSION_STATE_SYNCHRONIZED) change(XR_SESSION_STATE_STOPPING);
    if (state == XR_SESSION_STATE_IDLE || (state == XR_SESSION_STATE_READY && !running)) change(XR_SESSION_STATE_EXITING);
    return;
  }
  if (g_visible) {
    if (state == XR_SESSION_STATE_IDLE) {
      change(XR_SESSION_STATE_READY);
    } else if (running && state == XR_SESSION_STATE_SYNCHRONIZED) {
      change(XR_SESSION_STATE_VISIBLE);
      change(XR_SESSION_STATE_FOCUSED);
    }
  } else if (running) {
    if (state == XR_SESSION_STATE_FOCUSED) change(XR_SESSION_STATE_VISIBLE);
    if (state == XR_SESSION_STATE_VISIBLE) change(XR_SESSION_STATE_SYNCHRONIZED);
    if (state == XR_SESSION_STATE_SYNCHRONIZED) change(XR_SESSION_STATE_STOPPING);
  }
}
bool visible() { return g_visible; }
bool screen_is_coming() { return g_comes; }
int playing() { return g_playing; }
void Session::leave(std::shared_ptr<Images> images) {
  const auto now = now_ns();
  std::erase_if(leaving, [&](const auto& one) { return now - one.first > 1'000'000'000; });
  if (images && images->lingers()) leaving.emplace_back(now, std::move(images));
}
void set_playing(bool on) { g_playing = on ? ++g_sessions : 0; }
std::int64_t Beat::period() { return std::int64_t(1e9 / rig().get(Setting::refresh_rate)); }
std::int64_t Beat::next() {
  const auto now = now_ns();
  auto at = last + period();
  if (at < now || at > now + 2 * period()) at = now;
  return last = at;
}
void sleep_until(std::int64_t time) {
  const timespec until{time_t(time / 1'000'000'000), long(time % 1'000'000'000)};
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr) == EINTR) {}
}
void set_visible(bool visible) {
  Lock lock(g_lock);
  g_visible = visible;
  g_comes = false;
  if (!visible) rig().release_all();
  if (g_session) g_session->update();
  vrapi_visible(visible);
}
void screen_comes() {
  Lock lock(g_lock);
  g_comes = true;
  if (g_session) g_session->waits = 0;
}
void set_view_size(std::uint32_t width, std::uint32_t height) {
  Lock lock(g_lock);
  g_view_width = std::clamp(width, 64u, 4096u) & ~7u;
  g_view_height = std::clamp(height, 64u, 4096u) & ~7u;
}
std::pair<std::uint32_t, std::uint32_t> view_size() { return {g_view_width, g_view_height}; }
void set_vibrate(void (*vibrate)(int, int)) { g_vibrate = vibrate; }
void vibrate(int milliseconds, int strength) {
  if (g_vibrate) g_vibrate(milliseconds, strength);
}

Located locate(const Space& space, XrTime time) {
  if (space.action) {
    auto at = locate_action(space, time);
    if (at.valid) at.pose = compose(at.pose, space.offset);
    return at;
  }
  Located out;
  out.valid = true;
  if (space.entity) {
    out.pose = place_of(*space.entity);
    return out;
  }
  const auto state = rig_at(time);
  switch (space.reference) {
    case XR_REFERENCE_SPACE_TYPE_VIEW:
      out.pose = state.head;
      out.linear = state.linear;
      out.angular = state.angular;
      break;
    // The eyes when the player stands still in the middle of the room.
    case XR_REFERENCE_SPACE_TYPE_LOCAL: out.pose.position.y = 1.6f; break;
    default: break;  // the stage, the local floor and makers' own floor spaces
  }
  out.pose = compose(out.pose, space.offset);
  return out;
}

namespace {
#define API XRAPI_ATTR XrResult XRAPI_CALL

// --- Instance --------------------------------------------------------------------
// A game that can do without the player's room is told no more of it than its manifest says it can use, but may name it (PPSSPP does).
bool sees_cameras() { return rig().get(Setting::sees_room) > 0.5f; }
bool sees_things() { return rig().get(Setting::sees_room) > 1.5f; }
bool may_mark() { return sees_things() || rig().get(Setting::marks) > 0.5f; }
// What an engine works for in every picture and nobody looks at here: for space warp it draws all once more, in movements, and with the depth a
// headset would correct a picture after the head has moved on. Both want formats that not every graphics processor has: without them Unity's own
// plug-in ends the game, and Godot's crashes. These two do well when a headset has neither. Meta's plug-in does not: it counts on space warp and
// draws into a picture of no size, so its games are told of both, and so is whoever names one of them.
bool is_wasted(std::string_view name) {
  if (name != "XR_FB_space_warp" && name != "XR_KHR_composition_layer_depth") return false;
  static bool careful = false;  // once their library is there
  careful |= std::ranges::any_of(std::array{"libUnityOpenXR.so", "libgodot_android.so"}, [](const char* library) { return dlopen(library, RTLD_NOW | RTLD_NOLOAD) != nullptr; });
  return careful;
}
bool is_told(std::string_view name) {
  if (is_wasted(name)) return false;
  if (name == "XR_FB_passthrough" || name == "XR_FB_triangle_mesh" || name.starts_with("XR_META_passthrough")) return sees_cameras();
  if (name == "XR_META_boundary_visibility" || name.starts_with("XR_FB_scene") || name == "XR_FB_spatial_entity_container" || name == "XR_META_spatial_entity_mesh") return sees_things();
  if (name.starts_with("XR_FB_spatial_entity") || name.starts_with("XR_META_spatial_entity")) return may_mark();
  return true;
}
// Many native games name what a Quest has without asking first, and give up when one is refused.
// Few of them then use all of it.
bool is_quests(std::string_view name) {
  constexpr std::string_view quests[]{"XR_FB_", "XR_FBX", "XR_META", "XR_OCULUS_", "XR_EXT_", "XR_EXTX", "XR_LOGITECH_", "XR_MSFT_hand_interaction", "XR_KHR_visibility_mask"};
  return std::ranges::any_of(quests, [&](std::string_view start) { return name.starts_with(start); });
}
// Khronos' loader, where a game has it inside, asks for the list once for itself, right after it came here, and refuses a game what is
// not on that one: so it is as long as create_instance is patient. The game gets the true one later.
thread_local bool g_loader_asks = false;

API enumerate_extensions(const char* layer, std::uint32_t capacity, std::uint32_t* count, XrExtensionProperties* out) {
  if (layer && *layer) return XR_ERROR_API_LAYER_NOT_PRESENT;
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  std::vector<Extension> all(std::begin(kExtensions), std::end(kExtensions));
  if (g_loader_asks) {
#define ONE(its, number) if (is_quests(#its) && std::ranges::none_of(kExtensions, [](const Extension& e) { return !std::strcmp(e.name, #its); })) all.push_back({#its, number});
    XR_LIST_EXTENSIONS(ONE)
#undef ONE
  } else std::erase_if(all, [](const Extension& e) { return !is_told(e.name); });
  *count = std::uint32_t(all.size());
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
  if (!g_instance && !g_loader_asks) looks_at_list(all.size() < std::size(kExtensions));
  for (std::size_t i = 0; i < all.size(); ++i) {
    if (out[i].type != XR_TYPE_EXTENSION_PROPERTIES) return XR_ERROR_VALIDATION_FAILURE;
    std::snprintf(out[i].extensionName, sizeof(out[i].extensionName), "%s", all[i].name);
    out[i].extensionVersion = all[i].version;
  }
  g_loader_asks = false;
  return XR_SUCCESS;
}
API enumerate_layers(std::uint32_t, std::uint32_t* count, XrApiLayerProperties*) {
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = 0;
  return XR_SUCCESS;
}
API create_instance(const XrInstanceCreateInfo* info, XrInstance* out) {
  if (!info || !out || info->type != XR_TYPE_INSTANCE_CREATE_INFO) return XR_ERROR_VALIDATION_FAILURE;
  const auto api = info->applicationInfo.apiVersion;
  if (XR_VERSION_MAJOR(api) != 1 || XR_VERSION_MINOR(api) > XR_VERSION_MINOR(kApi)) return XR_ERROR_API_VERSION_UNSUPPORTED;
  adapt_game();
  g_loader_asks = false;
  Lock lock(g_lock);
  if (g_instance) return XR_ERROR_LIMIT_REACHED;
  auto instance = std::make_shared<Instance>();
  instance->api = api;
  instance->engine = info->applicationInfo.engineName;
  instance->exact = std::string_view(info->applicationInfo.applicationName).starts_with("conformance test");
  for (std::uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
    const std::string_view name = info->enabledExtensionNames[i];
    if (std::ranges::none_of(kExtensions, [&](const Extension& e) { return name == e.name; })) {
      PHONE_WARN("the game needs %s, which a phone does not have", info->enabledExtensionNames[i]);
      if (!is_quests(name)) return XR_ERROR_EXTENSION_NOT_PRESENT;
    }
    instance->extensions.emplace(name);
  }
  looks_at_list(false);  // and found what it needs
  instance->handle = add_object(instance);
  g_instance = instance;
  g_samples.clear();
  *out = to_handle<XrInstance>(instance->handle);
  PHONE_LOG("instance for %s (%s), OpenXR %d.%d", info->applicationInfo.applicationName, info->applicationInfo.engineName,
            int(XR_VERSION_MAJOR(api)), int(XR_VERSION_MINOR(api)));
  return XR_SUCCESS;
}
API destroy_session(XrSession handle);
API destroy_instance(XrInstance handle) {
  Lock lock(g_lock);
  auto instance = get<Instance>(handle);
  if (!instance) return XR_ERROR_HANDLE_INVALID;
  if (g_session) destroy_session(to_handle<XrSession>(g_session->handle));
  g_objects.clear();
  g_instance.reset();
  return XR_SUCCESS;
}
API instance_properties(XrInstance handle, XrInstanceProperties* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  out->runtimeVersion = XR_MAKE_VERSION(1, 0, 0);
  // Games look for a maker's name in here to pick their set-up, and some stop
  // without one (QuakeQuest). Ours says what this is and whose games it is for.
  std::snprintf(out->runtimeName, sizeof(out->runtimeName), "Pocket VR, for Meta Quest and Oculus games");
  return XR_SUCCESS;
}
API poll_event(XrInstance handle, XrEventDataBuffer* out) {
  Lock lock(g_lock);
  auto instance = get<Instance>(handle);
  if (!instance) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (g_session && !g_session->waits && g_session->state == XR_SESSION_STATE_IDLE) g_session->waits = now_ns();
  if (g_session) g_session->update();
  if (instance->events.empty()) return XR_EVENT_UNAVAILABLE;
  *out = instance->events.front();
  instance->events.pop_front();
  return XR_SUCCESS;
}
API result_to_string(XrInstance, XrResult value, char out[XR_MAX_RESULT_STRING_SIZE]) {
  switch (value) {
#define CASE(name, number) case name: std::snprintf(out, XR_MAX_RESULT_STRING_SIZE, "%s", #name); return XR_SUCCESS;
    XR_LIST_ENUM_XrResult(CASE)
    default: break;
#undef CASE
  }
  std::snprintf(out, XR_MAX_RESULT_STRING_SIZE, "XR_UNKNOWN_%s_%d", value < 0 ? "FAILURE" : "SUCCESS", int(value));
  return XR_SUCCESS;
}
API structure_type_to_string(XrInstance, XrStructureType value, char out[XR_MAX_STRUCTURE_NAME_SIZE]) {
  switch (value) {
#define CASE(name, number) case name: std::snprintf(out, XR_MAX_STRUCTURE_NAME_SIZE, "%s", #name); return XR_SUCCESS;
    XR_LIST_ENUM_XrStructureType(CASE)
    default: break;
#undef CASE
  }
  std::snprintf(out, XR_MAX_STRUCTURE_NAME_SIZE, "XR_UNKNOWN_STRUCTURE_TYPE_%d", int(value));
  return XR_SUCCESS;
}
API string_to_path(XrInstance handle, const char* text, XrPath* out) {
  Lock lock(g_lock);
  auto instance = get<Instance>(handle);
  if (!instance) return XR_ERROR_HANDLE_INVALID;
  if (!text || !out) return XR_ERROR_VALIDATION_FAILURE;
  const std::string_view name = text;
  if (name.size() < 2 || name.size() >= XR_MAX_PATH_LENGTH || name.front() != '/' || name.back() == '/' ||
      name.find("//") != name.npos ||
      name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_./") != name.npos)
    return XR_ERROR_PATH_FORMAT_INVALID;
  *out = instance->path(name);
  return XR_SUCCESS;
}
API path_to_string(XrInstance handle, XrPath path, std::uint32_t capacity, std::uint32_t* count, char* out) {
  Lock lock(g_lock);
  auto instance = get<Instance>(handle);
  if (!instance) return XR_ERROR_HANDLE_INVALID;
  const auto* text = instance->text(path);
  return text ? copy_text(*text, capacity, count, out) : XR_ERROR_PATH_INVALID;
}

// --- System ----------------------------------------------------------------------
API get_system(XrInstance handle, const XrSystemGetInfo* info, XrSystemId* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  if (info->formFactor != XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY) return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
  *out = kSystem;
  return XR_SUCCESS;
}
#define CHECK_SYSTEM(handle, system)                          \
  Lock lock(g_lock);                                          \
  auto instance = get<Instance>(handle);                      \
  if (!instance) return XR_ERROR_HANDLE_INVALID;              \
  if ((system) != kSystem) return XR_ERROR_SYSTEM_INVALID
struct Headset { const char* name; std::uint8_t id[XR_UUID_SIZE]; };
const Headset& the_headset() {
  // In the order of Setting::headset's numbers. The second part is Meta's own number for each kind (XR_META_headset_id).
  static constexpr Headset all[]{
      {"Oculus Quest", {0x4c, 0xa2, 0xf7, 0x94, 0xaf, 0x6a, 0x46, 0x9d, 0xbb, 0xe5, 0x1f, 0x7f, 0xce, 0xef, 0x7b, 0xad}},
      {"Oculus Quest2", {0x30, 0x64, 0xf2, 0x39, 0x15, 0xed, 0x47, 0x22, 0xa6, 0x59, 0x5e, 0xa1, 0xec, 0xd8, 0x99, 0xc2}},
      {"Meta Quest 3", {0x08, 0x27, 0x46, 0xba, 0xa0, 0x71, 0x4c, 0xf7, 0x8f, 0x87, 0xba, 0xde, 0x5c, 0xce, 0x43, 0xce}},
      {"Meta Quest 3S", {0x95, 0x10, 0x49, 0x2b, 0x0d, 0x42, 0x48, 0x72, 0xbc, 0xf4, 0xfb, 0x1a, 0x8d, 0xef, 0x6f, 0x0e}},
      {"Meta Quest Pro", {0xb5, 0x84, 0x43, 0xc9, 0xdf, 0x86, 0x40, 0xcd, 0x89, 0x18, 0x2a, 0x27, 0x8e, 0x18, 0xab, 0x71}}};
  return all[std::clamp(int(rig().get(Setting::headset)), 1, int(std::size(all))) - 1];
}
// Whether it is one that a game hands over with XrSystemProperties, by its name.
bool is_about_the_system(XrStructureType type) {
  constexpr auto by_name = [](std::string_view name) { return name.starts_with("XR_TYPE_SYSTEM_") && name.find("_PROPERTIES") != name.npos && name != "XR_TYPE_SYSTEM_PROPERTIES"; };
  switch (type) {
#define CASE(name, number) case name: return by_name(#name);
    XR_LIST_ENUM_XrStructureType(CASE)
#undef CASE
    default: return false;
  }
}
API system_properties(XrInstance handle, XrSystemId system, XrSystemProperties* out) {
  CHECK_SYSTEM(handle, system);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  // What is not filled in below says no, whatever the game left in it: these structures begin with their yes or no.
  for (auto* item = static_cast<XrBaseOutStructure*>(out->next); leads_on(item); item = item->next)
    if (is_about_the_system(item->type)) std::memset(static_cast<void*>(item + 1), 0, sizeof(void*));
  out->systemId = kSystem;
  out->vendorId = 0x2833;  // of a Quest: some games choose the controllers they draw by it
  // Games and engines choose their quality by it. It is the one the game was made for (GameContext.java), as a real one says.
  const auto& headset = the_headset();
  std::snprintf(out->systemName, sizeof(out->systemName), "%s", headset.name);
  if (auto* id = chained_out<XrSystemHeadsetIdPropertiesMETA>(out->next, XR_TYPE_SYSTEM_HEADSET_ID_PROPERTIES_META); id && instance->extensions.contains("XR_META_headset_id")) std::memcpy(id->id.data, headset.id, sizeof(headset.id));
  if (auto* colors = chained_out<XrSystemColorSpacePropertiesFB>(out->next, XR_TYPE_SYSTEM_COLOR_SPACE_PROPERTIES_FB)) colors->colorSpace = XR_COLOR_SPACE_REC709_FB;
  out->graphicsProperties = {kMaxImage, kMaxImage, kMaxLayers};
  out->trackingProperties = {XR_TRUE, XR_TRUE};
  if (auto* hands = chained_out<XrSystemHandTrackingPropertiesEXT>(out->next, XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT))
    hands->supportsHandTracking = XR_TRUE;
  if (auto* player = chained_out<XrSystemUserPresencePropertiesEXT>(out->next, XR_TYPE_SYSTEM_USER_PRESENCE_PROPERTIES_EXT))
    player->supportsUserPresence = XR_TRUE;
  if (auto* warp = chained_out<XrSystemSpaceWarpPropertiesFB>(out->next, XR_TYPE_SYSTEM_SPACE_WARP_PROPERTIES_FB))
    warp->recommendedMotionVectorImageRectWidth = warp->recommendedMotionVectorImageRectHeight = 64;  // nobody looks at it
  const bool room = sees_cameras();
  if (auto* cameras = chained_out<XrSystemPassthroughPropertiesFB>(out->next, XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB))
    cameras->supportsPassthrough = room;
  if (auto* cameras = chained_out<XrSystemPassthroughProperties2FB>(out->next, XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES2_FB))
    cameras->capabilities = room ? XR_PASSTHROUGH_CAPABILITY_BIT_FB | XR_PASSTHROUGH_CAPABILITY_COLOR_BIT_FB : 0;
  if (auto* things = chained_out<XrSystemSpatialEntityPropertiesFB>(out->next, XR_TYPE_SYSTEM_SPATIAL_ENTITY_PROPERTIES_FB))
    things->supportsSpatialEntity = may_mark();
  if (auto* things = chained_out<XrSystemSpaceDiscoveryPropertiesMETA>(out->next, XR_TYPE_SYSTEM_SPACE_DISCOVERY_PROPERTIES_META))
    things->supportsSpaceDiscovery = may_mark();
  if (auto* tables = chained_out<XrSystemPassthroughColorLutPropertiesMETA>(out->next, XR_TYPE_SYSTEM_PASSTHROUGH_COLOR_LUT_PROPERTIES_META))
    tables->maxColorLutResolution = room ? 64 : 0;
  if (auto* boundary = chained_out<XrSystemBoundaryVisibilityPropertiesMETA>(out->next, XR_TYPE_SYSTEM_BOUNDARY_VISIBILITY_PROPERTIES_META))
    boundary->supportsBoundaryVisibility = sees_things();
  if (auto* things = chained_out<XrSystemSpacePersistencePropertiesMETA>(out->next, XR_TYPE_SYSTEM_SPACE_PERSISTENCE_PROPERTIES_META))
    things->supportsSpacePersistence = may_mark();
  return XR_SUCCESS;
}
#define CHECK_VIEWS(type) \
  if ((type) != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED
API view_configurations(XrInstance handle, XrSystemId system, std::uint32_t capacity, std::uint32_t* count,
                        XrViewConfigurationType* out) {
  CHECK_SYSTEM(handle, system);
  return copy_list(std::array{XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO}, capacity, count, out);
}
API view_configuration_properties(XrInstance handle, XrSystemId system, XrViewConfigurationType type,
                                  XrViewConfigurationProperties* out) {
  CHECK_SYSTEM(handle, system);
  CHECK_VIEWS(type);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  out->viewConfigurationType = type;
  out->fovMutable = XR_TRUE;
  return XR_SUCCESS;
}
API view_configuration_views(XrInstance handle, XrSystemId system, XrViewConfigurationType type, std::uint32_t capacity,
                             std::uint32_t* count, XrViewConfigurationView* out) {
  CHECK_SYSTEM(handle, system);
  CHECK_VIEWS(type);
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  *count = 2;
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < 2) return XR_ERROR_SIZE_INSUFFICIENT;
  for (int i = 0; i < 2; ++i) {
    out[i].recommendedImageRectWidth = g_view_width;
    out[i].recommendedImageRectHeight = g_view_height;
    out[i].maxImageRectWidth = out[i].maxImageRectHeight = 4096;
    out[i].recommendedSwapchainSampleCount = out[i].maxSwapchainSampleCount = 1;
  }
  return XR_SUCCESS;
}
// A game may leave it to the headset to show the player's room where its own picture is not opaque.
// One that mixes its layers itself may not (XR_FB_composition_layer_alpha_blend).
bool lets_the_room_in(const Instance& instance) {
  return sees_cameras() && !instance.extensions.contains("XR_FB_composition_layer_alpha_blend");
}
API blend_modes(XrInstance handle, XrSystemId system, XrViewConfigurationType type, std::uint32_t capacity,
                std::uint32_t* count, XrEnvironmentBlendMode* out) {
  CHECK_SYSTEM(handle, system);
  CHECK_VIEWS(type);
  std::vector<XrEnvironmentBlendMode> modes{XR_ENVIRONMENT_BLEND_MODE_OPAQUE};
  if (lets_the_room_in(*instance)) modes.push_back(XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND);
  return copy_list(modes, capacity, count, out);
}

// --- Graphics --------------------------------------------------------------------
API gles_requirements(XrInstance handle, XrSystemId system, XrGraphicsRequirementsOpenGLESKHR* out) {
  CHECK_SYSTEM(handle, system);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  out->minApiVersionSupported = XR_MAKE_VERSION(3, 0, 0);
  out->maxApiVersionSupported = XR_MAKE_VERSION(3, 2, 0);
  instance->requirements_asked = true;
  return XR_SUCCESS;
}
API vulkan_requirements(XrInstance handle, XrSystemId system, XrGraphicsRequirementsVulkanKHR* out) {
  CHECK_SYSTEM(handle, system);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  out->minApiVersionSupported = XR_MAKE_VERSION(1, 0, 0);
  out->maxApiVersionSupported = XR_MAKE_VERSION(1, 3, 0);
  instance->requirements_asked = true;
  return XR_SUCCESS;
}
template <std::size_t N>
std::string joined(const char* const (&names)[N]) {
  std::string out;
  for (const auto* name : names) out += (out.empty() ? "" : " ") + std::string(name);
  return out;
}
API vulkan_instance_extensions(XrInstance handle, XrSystemId system, std::uint32_t capacity, std::uint32_t* count, char* out) {
  CHECK_SYSTEM(handle, system);
  return copy_text(joined(kVulkanInstanceExtensions), capacity, count, out);
}
API vulkan_device_extensions(XrInstance handle, XrSystemId system, std::uint32_t capacity, std::uint32_t* count, char* out) {
  CHECK_SYSTEM(handle, system);
  return copy_text(joined(kVulkanDeviceExtensions), capacity, count, out);
}
XrResult first_device(VkInstance vulkan, PFN_vkGetInstanceProcAddr loader, VkPhysicalDevice* out) {
  if (!vulkan || !out) return XR_ERROR_VALIDATION_FAILURE;
  if (!loader) loader = vkGetInstanceProcAddr;
  const auto enumerate =
      reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(loader(vulkan, "vkEnumeratePhysicalDevices"));
  std::uint32_t count = 1;
  if (!enumerate) return XR_ERROR_RUNTIME_FAILURE;
  const auto result = enumerate(vulkan, &count, out);
  return (result == VK_SUCCESS || result == VK_INCOMPLETE) && count ? XR_SUCCESS : XR_ERROR_RUNTIME_FAILURE;
}
API vulkan_device(XrInstance handle, XrSystemId system, VkInstance vulkan, VkPhysicalDevice* out) {
  CHECK_SYSTEM(handle, system);
  return first_device(vulkan, nullptr, out);
}
API vulkan_device2(XrInstance handle, const XrVulkanGraphicsDeviceGetInfoKHR* info, VkPhysicalDevice* out) {
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_SYSTEM(handle, info->systemId);
  return first_device(info->vulkanInstance, instance->vulkan_loader, out);
}
// The names the game asked for and the runtime's, once each.
template <std::size_t N>
std::vector<const char*> merged(const char* const* names, std::uint32_t count, const char* const (&ours)[N]) {
  std::vector<const char*> out(names, names + count);
  for (const auto* name : ours)
    if (std::ranges::none_of(out, [&](const char* have) { return !std::strcmp(have, name); })) out.push_back(name);
  return out;
}
API create_vulkan_instance(XrInstance handle, const XrVulkanInstanceCreateInfoKHR* info, VkInstance* out, VkResult* result) {
  if (!info || !info->vulkanCreateInfo || !info->pfnGetInstanceProcAddr || !out || !result) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_SYSTEM(handle, info->systemId);
  auto create = *info->vulkanCreateInfo;
  const auto names = merged(create.ppEnabledExtensionNames, create.enabledExtensionCount, kVulkanInstanceExtensions);
  create.enabledExtensionCount = std::uint32_t(names.size());
  create.ppEnabledExtensionNames = names.data();
  const auto make = reinterpret_cast<PFN_vkCreateInstance>(info->pfnGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
  if (!make) return XR_ERROR_RUNTIME_FAILURE;
  *result = make(&create, info->vulkanAllocator, out);
  instance->vulkan_instance = *result == VK_SUCCESS ? *out : VK_NULL_HANDLE;
  instance->vulkan_loader = info->pfnGetInstanceProcAddr;
  return XR_SUCCESS;
}
API create_vulkan_device(XrInstance handle, const XrVulkanDeviceCreateInfoKHR* info, VkDevice* out, VkResult* result) {
  if (!info || !info->vulkanCreateInfo || !info->pfnGetInstanceProcAddr || !out || !result) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_SYSTEM(handle, info->systemId);
  auto create = *info->vulkanCreateInfo;
  const auto names = merged(create.ppEnabledExtensionNames, create.enabledExtensionCount, kVulkanDeviceExtensions);
  create.enabledExtensionCount = std::uint32_t(names.size());
  create.ppEnabledExtensionNames = names.data();
  const auto make = reinterpret_cast<PFN_vkCreateDevice>(
      info->pfnGetInstanceProcAddr(instance->vulkan_instance, "vkCreateDevice"));
  if (!make) return XR_ERROR_RUNTIME_FAILURE;
  *result = make(info->vulkanPhysicalDevice, &create, info->vulkanAllocator, out);
  return XR_SUCCESS;
}

// --- Session ---------------------------------------------------------------------
#define CHECK_SESSION(handle)                 \
  Lock lock(g_lock);                          \
  auto session = get<Session>(handle);        \
  if (!session) return XR_ERROR_HANDLE_INVALID
// Meta's plugin of early 2021 makes its session before it knows the game's OpenGL ES context. That is
// the one it then makes images with.
bool drawn_later(const Instance& instance, const XrGraphicsBindingOpenGLESAndroidKHR& binding) {
  return binding.display == EGL_NO_DISPLAY && binding.context == EGL_NO_CONTEXT && instance.engine == "Oculus VR Plugin";
}
bool can_draw(Session& session) {
  if (session.compositor) return true;
  XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
  binding.display = eglGetCurrentDisplay();
  binding.context = eglGetCurrentContext();
  if (binding.context != EGL_NO_CONTEXT) session.compositor = make_gles_compositor(binding);
  return session.compositor != nullptr;
}
API create_session(XrInstance handle, const XrSessionCreateInfo* info, XrSession* out) {
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_SYSTEM(handle, info->systemId);
  if (g_session) return XR_ERROR_LIMIT_REACHED;
  if (instance->exact && !instance->requirements_asked) return XR_ERROR_GRAPHICS_REQUIREMENTS_CALL_MISSING;
  auto session = std::make_shared<Session>();
  const auto* gles = chained<XrGraphicsBindingOpenGLESAndroidKHR>(info->next, XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR);
  const bool later = gles && drawn_later(*instance, *gles);
  if (gles && !later && gles->context == EGL_NO_CONTEXT) return XR_ERROR_GRAPHICS_DEVICE_INVALID;  // no picture of its could be seen
  if (gles && !later) session->compositor = make_gles_compositor(*gles);
  else if (const auto* vulkan = chained<XrGraphicsBindingVulkanKHR>(info->next, XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR))
    session->compositor = make_vulkan_compositor(*vulkan);
  if (!session->compositor && !later) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
  if (later) PHONE_LOG("the session gets the game's OpenGL ES context later");
  session->instance = instance;
  session->handle = add_object(session);
  g_session = session;
  set_playing(true);
  *out = to_handle<XrSession>(session->handle);
  session->change(XR_SESSION_STATE_IDLE);
  session->update();
  return XR_SUCCESS;
}
API destroy_session(XrSession handle) {
  CHECK_SESSION(handle);
  std::erase_if(g_objects, [&](const auto& entry) {
    if (const auto swapchain = std::dynamic_pointer_cast<Swapchain>(entry.second)) {
      session->leave(swapchain->images);
      return true;
    }
    const auto space = std::dynamic_pointer_cast<Space>(entry.second);
    return space != nullptr;
  });
  remove_object(session->handle);
  session->running = false;
  std::erase_if(session->instance->events, [&](const XrEventDataBuffer& event) {
    if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
      return reinterpret_cast<const XrEventDataSessionStateChanged&>(event).session == handle;
    return event.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED || event.type == XR_TYPE_EVENT_DATA_USER_PRESENCE_CHANGED_EXT;
  });
  g_session.reset();
  set_playing(false);
  session->begun.notify_all();
  // The last frame may still be drawing on another thread.
  lock.unlock();
  std::lock_guard drawing(session->present);
  session->rooms.clear();
  session->compositor.reset();  // which waits for the GPU
  session->leaving.clear();
  return XR_SUCCESS;
}
API begin_session(XrSession handle, const XrSessionBeginInfo* info) {
  CHECK_SESSION(handle);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_VIEWS(info->primaryViewConfigurationType);
  if (session->running) return XR_ERROR_SESSION_RUNNING;
  if (session->state != XR_SESSION_STATE_READY) return XR_ERROR_SESSION_NOT_READY;
  session->running = true;
  session->frame_waited = session->frame_begun = false;
  session->extra_waits = 0;
  session->beat = {};
  if (session->instance->extensions.contains("XR_META_boundary_visibility")) {  // how it is to begin with
    XrEventDataBoundaryVisibilityChangedMETA event{XR_TYPE_EVENT_DATA_BOUNDARY_VISIBILITY_CHANGED_META};
    event.boundaryVisibility = XR_BOUNDARY_VISIBILITY_NOT_SUPPRESSED_META;
    session->instance->event(event);
  }
  if (session->instance->extensions.contains("XR_EXT_user_presence")) {  // somebody wears the headset
    XrEventDataUserPresenceChangedEXT event{XR_TYPE_EVENT_DATA_USER_PRESENCE_CHANGED_EXT};
    event.session = handle;
    event.isUserPresent = XR_TRUE;
    session->instance->event(event);
  }
  return XR_SUCCESS;
}
API end_session(XrSession handle) {
  CHECK_SESSION(handle);
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  if (session->state != XR_SESSION_STATE_STOPPING) return XR_ERROR_SESSION_NOT_STOPPING;
  session->running = false;
  session->begun.notify_all();
  session->change(XR_SESSION_STATE_IDLE);
  session->update();
  return XR_SUCCESS;
}
API request_exit(XrSession handle) {
  CHECK_SESSION(handle);
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  session->exiting = true;
  session->update();
  return XR_SUCCESS;
}

// --- Frames ----------------------------------------------------------------------
API wait_frame(XrSession handle, const XrFrameWaitInfo*, XrFrameState* out) {
  CHECK_SESSION(handle);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  // The frame waited for before must have begun. One that never does (a game
  // that dropped it) holds the next only for a moment.
  session->begun.wait_for(lock, std::chrono::milliseconds(200),
                          [&] { return !session->frame_waited || !session->running; });
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  const bool shown = visible_state(session->state);
  const auto period = Beat::period(), at = session->beat.next();
  if (session->state == XR_SESSION_STATE_READY) {
    session->change(XR_SESSION_STATE_SYNCHRONIZED);
    session->update();
  }
  lock.unlock();
  sleep_until(at);
  if (!shown) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  lock.lock();
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  if (session->frame_waited) ++session->extra_waits;  // the frame before is late to begin, not dropped
  session->frame_waited = true;
  out->predictedDisplayTime = at + 2 * period;
  out->predictedDisplayPeriod = period;
  out->shouldRender = visible_state(session->state);
  return XR_SUCCESS;
}
API begin_frame(XrSession handle, const XrFrameBeginInfo*) {
  CHECK_SESSION(handle);
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  if (!session->frame_waited && !session->extra_waits) return XR_ERROR_CALL_ORDER_INVALID;
  const bool dropped = session->frame_begun;
  if (session->frame_waited) session->frame_waited = false;
  else --session->extra_waits;
  session->frame_begun = true;
  session->begun.notify_all();
  return dropped ? XR_FRAME_DISCARDED : XR_SUCCESS;
}
// setprop debug.flatplay.layers 1: what a frame is made of, every three seconds. 2: and without the room, to see what else there is.
char layers_wanted() {
  static const char wanted = [] {
    char value[PROP_VALUE_MAX]{};
    return __system_property_get("debug.flatplay.layers", value) > 0 ? *value : '0';
  }();
  return wanted;
}
std::string chained_to(const XrCompositionLayerBaseHeader& layer) {
  std::string out;
  for (auto* item = static_cast<const XrBaseInStructure*>(layer.next); leads_on(item); item = item->next) {
    out += " +" + std::to_string(int(item->type));
    if (item->type != XR_TYPE_COMPOSITION_LAYER_ALPHA_BLEND_FB) continue;
    const auto& mix = *reinterpret_cast<const XrCompositionLayerAlphaBlendFB*>(item);
    for (const auto factor : {mix.srcFactorColor, mix.dstFactorColor, mix.srcFactorAlpha, mix.dstFactorAlpha}) out += "/" + std::to_string(int(factor));
  }
  return out;
}
void describe(const XrFrameEndInfo& info, const LayerContext& context, const std::vector<Draw>& draws) {
  static std::int64_t next = 0;
  if (layers_wanted() == '0' || now_ns() < next) return;
  next = now_ns() + 3'000'000'000;
  XrPosef head;
  context.space(XR_NULL_HANDLE, head);
  PHONE_LOG("a frame of %u layers, drawn as %zu, the head at %.2f %.2f %.2f, turned %.2f %.2f %.2f %.2f", info.layerCount, draws.size(), head.position.x, head.position.y,
            head.position.z, head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w);
  const auto tell = [&](std::uint32_t i, const char* kind, const XrCompositionLayerBaseHeader& layer, const XrSwapchainSubImage& part, const XrPosef& pose, float width, float height) {
    XrPosef space = kIdentity;
    const bool known = context.space(layer.space, space);
    const auto at = compose(space, pose);
    const auto chain = get<Swapchain>(part.swapchain);
    const auto more = chained_to(layer);
    PHONE_LOG("  %u %s, flags %llx%s, at %.2f %.2f %.2f%s turned %.2f %.2f %.2f %.2f, %.2f x %.2f; %d,%d %dx%d of %ux%ux%u, format 0x%llx, picture %u%s", i, kind,
              static_cast<unsigned long long>(layer.layerFlags), more.c_str(), at.position.x, at.position.y, at.position.z, known ? "" : " (unknown)", at.orientation.x,
              at.orientation.y, at.orientation.z, at.orientation.w, width, height, part.imageRect.offset.x, part.imageRect.offset.y, part.imageRect.extent.width,
              part.imageRect.extent.height, chain ? chain->info.width : 0, chain ? chain->info.height : 0, part.imageArrayIndex,
              static_cast<unsigned long long>(chain ? chain->info.format : 0), chain ? chain->released : 0, chain && chain->any_released ? "" : ", none given back yet");
  };
  for (std::uint32_t i = 0; i < info.layerCount; ++i) {
    if (!info.layers || !info.layers[i]) continue;
    const auto& header = *info.layers[i];
    if (header.type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
      const auto& layer = reinterpret_cast<const XrCompositionLayerProjection&>(header);
      if (layer.viewCount && layer.views) tell(i, "projection", header, layer.views[0].subImage, layer.views[0].pose, layer.views[0].fov.angleRight, layer.views[0].fov.angleUp);
    } else if (header.type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
      const auto& layer = reinterpret_cast<const XrCompositionLayerQuad&>(header);
      tell(i, "quad", header, layer.subImage, layer.pose, layer.size.width, layer.size.height);
    } else if (header.type == XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR) {
      const auto& layer = reinterpret_cast<const XrCompositionLayerCylinderKHR&>(header);
      tell(i, "cylinder", header, layer.subImage, layer.pose, layer.radius, layer.centralAngle);
    } else {
      PHONE_LOG("  %u type %d, flags %llx%s", i, int(header.type), static_cast<unsigned long long>(header.layerFlags), chained_to(header).c_str());
    }
  }
  for (const auto& draw : draws)
    PHONE_LOG("  drawn: %zu corners, blend %d, premultiplied %d, scale %.2f %.2f, picture %u of layer %u", draw.triangles.size(), draw.blend, draw.premultiplied, draw.scale.r,
              draw.scale.a, draw.index, draw.layer);
}
XrResult finish_frame(XrSession handle, const XrFrameEndInfo* info);
// A game may not tell anyone that its frames are refused: say each reason once.
API end_frame(XrSession handle, const XrFrameEndInfo* info) {
  const auto result = finish_frame(handle, info);
  static std::atomic<int> last{1};
  if (last.exchange(int(result)) != int(result)) {
    if (XR_FAILED(result)) PHONE_WARN("a frame is refused: %d", int(result));
    else PHONE_LOG("frames are taken, the first with %u layers", info->layerCount);
  }
  return result;
}
XrResult finish_frame(XrSession handle, const XrFrameEndInfo* info) {
  CHECK_SESSION(handle);
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  if (!session->running) return XR_ERROR_SESSION_NOT_RUNNING;
  if (!session->frame_begun) return XR_ERROR_CALL_ORDER_INVALID;
  if (info->displayTime <= 0) return XR_ERROR_TIME_INVALID;
  const bool room_behind = info->environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND && lets_the_room_in(*session->instance);
  // Some send the second kind without asking, as every Quest takes it.
  if (info->environmentBlendMode != XR_ENVIRONMENT_BLEND_MODE_OPAQUE && info->environmentBlendMode != XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND)
    return XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
  // Some mixed reality games send more panels than they are told of, which a Quest shows.
  if (info->layerCount > (session->instance->exact ? kMaxLayers : kEndless)) return XR_ERROR_LAYER_LIMIT_EXCEEDED;
  LayerContext context;
  context.fov = rig().fov();
  context.bottom_up = !session->compositor || session->compositor->bottom_up();
  context.image_layout = session->instance->extensions.contains("XR_FB_composition_layer_image_layout");
  context.alpha_blend = session->instance->extensions.contains("XR_FB_composition_layer_alpha_blend");
  context.image = [](XrSwapchain chain, LayerImage& out) {
    const auto swapchain = get<Swapchain>(chain);
    if (!swapchain || !swapchain->any_released) return false;
    out = {swapchain->images, swapchain->released, swapchain->info.width, swapchain->info.height,
           swapchain->info.faceCount};
    return true;
  };
  context.space = [&session, time = info->displayTime](XrSpace handle, XrPosef& out) {
    if (handle == XR_NULL_HANDLE) {
      out = rig_at(time).head;
      return false;
    }
    auto space = get<Space>(handle);
    if (!space)
      if (const auto last = std::ranges::find(session->gone, handle, &Session::Gone::handle); last != session->gone.end()) space = last->space;
    if (!space) return false;
    const auto at = locate(*space, time);
    out = at.pose;
    return at.valid;
  };
  context.room_behind = room_behind;
  context.exact = session->instance->exact;
  if (layers_wanted() != '2') context.room = [&](XrPassthroughLayerFB layer, const XrPosef& eye, std::vector<Draw>& out) { add_room(*session, layer, eye, info->displayTime, out); };
  // Says once why frames stop reaching the screen, and what the game sent.
  const auto dropped = [&](std::string why) {
    if (why == session->last_drop) return;
    session->last_drop = why;
    if (why.empty()) return;
    for (std::uint32_t i = 0; i < info->layerCount && info->layers; ++i)
      why += info->layers[i] ? ", layer type " + std::to_string(int(info->layers[i]->type)) : ", null layer";
    PHONE_WARN("frame not shown: %s", why.c_str());
  };
  std::vector<Draw> draws;
  if (const auto result = build_draws(*info, context, draws); XR_FAILED(result)) {
    dropped("refused with " + std::to_string(int(result)));
    return result;
  }
  describe(*info, context, draws);
  session->frame_begun = false;
  if (!visible_state(session->state)) return XR_SUCCESS;
  dropped(draws.empty() ? "nothing to draw in " + std::to_string(info->layerCount) + " layers" : "");
  if (draws.empty()) return XR_SUCCESS;
  lock.unlock();
  std::lock_guard drawing(session->present);
  if (session->compositor) session->compositor->present(draws);
  return XR_SUCCESS;
}
API locate_views(XrSession handle, const XrViewLocateInfo* info, XrViewState* state, std::uint32_t capacity,
                 std::uint32_t* count, XrView* out) {
  CHECK_SESSION(handle);
  if (!info || !state || !count) return XR_ERROR_VALIDATION_FAILURE;
  CHECK_VIEWS(info->viewConfigurationType);
  const auto space = get<Space>(info->space);
  if (!space) return XR_ERROR_HANDLE_INVALID;
  if (info->displayTime <= 0) return XR_ERROR_TIME_INVALID;
  *count = 2;
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < 2) return XR_ERROR_SIZE_INSUFFICIENT;
  const auto base = locate(*space, info->displayTime);
  const auto head = rig_at(info->displayTime).head;
  const auto fov = rig().fov();
  // A headset does not look at the type of what it fills in. OpenArena's is whatever its memory held, and it waits for ever without an answer.
  for (int i = 0; i < 2; ++i) {
    // The left eye is what the screen shows, so it sits at the head's centre.
    // The right keeps its distance: games measure the player by it.
    out[i].pose = compose(inverse(base.pose), compose(head, {{0, 0, 0, 1}, {i * kEyeDistance, 0, 0}}));
    out[i].fov = fov;
  }
  state->viewStateFlags = base.valid ? XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT |
                                           XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT
                                     : 0;
  return XR_SUCCESS;
}

// --- Spaces ----------------------------------------------------------------------
constexpr std::array kReferences{XR_REFERENCE_SPACE_TYPE_VIEW, XR_REFERENCE_SPACE_TYPE_LOCAL,
                                 XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR, XR_REFERENCE_SPACE_TYPE_STAGE};
API reference_spaces(XrSession handle, std::uint32_t capacity, std::uint32_t* count, XrReferenceSpaceType* out) {
  CHECK_SESSION(handle);
  // The local floor is news to games of OpenXR 1.0 that did not ask for it.
  const auto& asked = session->instance->extensions;
  std::vector<XrReferenceSpaceType> all(kReferences.begin(), kReferences.end());
  if (session->instance->api < XR_MAKE_VERSION(1, 1, 0) && !asked.contains("XR_EXT_local_floor"))
    std::erase(all, XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR);
  return copy_list(all, capacity, count, out);
}
API create_reference_space(XrSession handle, const XrReferenceSpaceCreateInfo* info, XrSpace* out) {
  CHECK_SESSION(handle);
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  // A headset maker's own space, seen in games made with its tools: its numbers
  // are far above OpenXR's own. Those spaces start on the floor, as the stage does.
  const bool makers = int(info->referenceSpaceType) >= 1'000'000'000 && info->referenceSpaceType != XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR;
  if (makers) PHONE_LOG("the game asked for reference space %d: it gets the stage", int(info->referenceSpaceType));
  else if (std::ranges::find(kReferences, info->referenceSpaceType) == kReferences.end())
    return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
  const auto& q = info->poseInReferenceSpace.orientation;
  if (std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) > 0.02f) return XR_ERROR_POSE_INVALID;
  auto space = std::make_shared<Space>();
  space->session = session;
  space->reference = info->referenceSpaceType;
  space->offset = info->poseInReferenceSpace;
  *out = to_handle<XrSpace>(add_object(space));
  return XR_SUCCESS;
}
API bounds(XrSession handle, XrReferenceSpaceType type, XrExtent2Df* out) {
  CHECK_SESSION(handle);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const bool makers = int(type) == 1'000'043'000 || int(type) == 1'000'043'001;  // Oculus' own floor spaces (create_reference_space)
  if (!makers && std::ranges::find(kReferences, type) == kReferences.end()) return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
  *out = {};
  if (!makers && type != XR_REFERENCE_SPACE_TYPE_STAGE && type != XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR) return XR_SPACE_BOUNDS_UNAVAILABLE;
  *out = {3, 3};
  return XR_SUCCESS;
}
struct Relation { XrPosef pose; XrVector3f linear, angular; bool valid; };
Relation relate(const Space& space, const Space& base, XrTime time) {
  const auto a = locate(space, time), b = locate(base, time);
  const auto to_base = inverse(b.pose);
  // Seen from a moving base, as from the head, a still thing moves.
  const auto arm = a.pose.position - b.pose.position;
  const XrVector3f swept{b.angular.y * arm.z - b.angular.z * arm.y, b.angular.z * arm.x - b.angular.x * arm.z,
                         b.angular.x * arm.y - b.angular.y * arm.x};
  return {compose(to_base, a.pose), rotate(to_base.orientation, a.linear - b.linear - swept),
          rotate(to_base.orientation, a.angular - b.angular), a.valid && b.valid};
}
constexpr XrSpaceLocationFlags kLocated = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                          XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
constexpr XrSpaceVelocityFlags kMoving = XR_SPACE_VELOCITY_LINEAR_VALID_BIT | XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
API locate_space(XrSpace handle, XrSpace base_handle, XrTime time, XrSpaceLocation* out) {
  Lock lock(g_lock);
  const auto space = get<Space>(handle), base = get<Space>(base_handle);
  if (!space || !base) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (time <= 0) return XR_ERROR_TIME_INVALID;
  const auto r = relate(*space, *base, time);
  out->locationFlags = r.valid ? kLocated : 0;
  out->pose = r.valid ? r.pose : kIdentity;
  if (auto* v = chained_out<XrSpaceVelocity>(out->next, XR_TYPE_SPACE_VELOCITY)) {
    v->velocityFlags = r.valid ? kMoving : 0;
    v->linearVelocity = r.valid ? r.linear : XrVector3f{};
    v->angularVelocity = r.valid ? r.angular : XrVector3f{};
  }
  return XR_SUCCESS;
}
API locate_spaces(XrSession handle, const XrSpacesLocateInfo* info, XrSpaceLocations* out) {
  CHECK_SESSION(handle);
  if (!info || !out || !info->spaceCount || !info->spaces || out->locationCount != info->spaceCount || !out->locations)
    return XR_ERROR_VALIDATION_FAILURE;
  if (info->time <= 0) return XR_ERROR_TIME_INVALID;
  const auto base = get<Space>(info->baseSpace);
  if (!base) return XR_ERROR_HANDLE_INVALID;
  auto* velocities = chained_out<XrSpaceVelocities>(out->next, XR_TYPE_SPACE_VELOCITIES);
  if (velocities && velocities->velocityCount != info->spaceCount) return XR_ERROR_VALIDATION_FAILURE;
  for (std::uint32_t i = 0; i < info->spaceCount; ++i) {
    const auto space = get<Space>(info->spaces[i]);
    if (!space) return XR_ERROR_HANDLE_INVALID;
    const auto r = relate(*space, *base, info->time);
    out->locations[i] = {r.valid ? kLocated : 0, r.valid ? r.pose : kIdentity};
    if (velocities)
      velocities->velocities[i] = {r.valid ? kMoving : 0, r.valid ? r.linear : XrVector3f{}, r.valid ? r.angular : XrVector3f{}};
  }
  return XR_SUCCESS;
}
API destroy_space(XrSpace handle) {
  Lock lock(g_lock);
  const auto space = get<Space>(handle);
  if (!space) return XR_ERROR_HANDLE_INVALID;
  if (space->entity && stays(*space->entity)) return XR_SUCCESS;
  if (g_session) {
    const auto now = now_ns();
    std::erase_if(g_session->gone, [&](const auto& one) { return now - one.since > 2'000'000'000; });
    g_session->gone.push_back({now, handle, space});
  }
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}

// --- Swapchains --------------------------------------------------------------------
API swapchain_formats(XrSession handle, std::uint32_t capacity, std::uint32_t* count, std::int64_t* out) {
  CHECK_SESSION(handle);
  return copy_list(session->compositor ? session->compositor->formats() : gles_formats(), capacity, count, out);
}
API create_swapchain(XrSession handle, const XrSwapchainCreateInfo* info, XrSwapchain* out) {
  CHECK_SESSION(handle);
  if (!info || !out || !info->width || !info->height || !info->arraySize || !info->mipCount) return XR_ERROR_VALIDATION_FAILURE;
  if (info->width > kMaxImage || info->height > kMaxImage) return XR_ERROR_VALIDATION_FAILURE;
  *out = XR_NULL_HANDLE;  // some do not look at the answer
  if (!can_draw(*session)) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
  if (const auto* maps = chained<XrSwapchainCreateInfoFoveationFB>(info->next, XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB);
      maps && (maps->flags & XR_SWAPCHAIN_CREATE_FOVEATION_FRAGMENT_DENSITY_MAP_BIT_FB) && session->instance->extensions.contains("XR_FB_foveation_vulkan"))
    PHONE_LOG("the game counts on density maps for its pictures, which a phone does not give");
  auto swapchain = std::make_shared<Swapchain>();
  swapchain->info = *info;
  swapchain->info.next = nullptr;
  const auto result = session->compositor->create_images(*info, swapchain->images);
  PHONE_LOG("swapchain %ux%ux%u, format 0x%llx, samples %u: %d", info->width, info->height, info->arraySize,
            static_cast<unsigned long long>(info->format), info->sampleCount, int(result));
  if (XR_FAILED(result)) return result;
  *out = to_handle<XrSwapchain>(add_object(swapchain));
  return XR_SUCCESS;
}
// What a video or a page of Android's is drawn on.
API create_surface_swapchain(XrSession handle, const XrSwapchainCreateInfo* info, XrSwapchain* out, jobject* surface) {
  CHECK_SESSION(handle);
  if (!info || !out || !surface || !info->width || !info->height) return XR_ERROR_VALIDATION_FAILURE;
  if (!can_draw(*session)) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
  auto swapchain = std::make_shared<Swapchain>();
  swapchain->info = *info;
  swapchain->info.next = nullptr;
  swapchain->info.faceCount = swapchain->info.arraySize = swapchain->info.mipCount = 1;
  swapchain->any_released = true;  // it is never acquired: what was drawn last is shown
  *surface = session->compositor->create_surface(info->width, info->height, swapchain->images);
  if (!*surface) {
    // One that takes what is drawn and shows it nowhere, so that the game goes on.
    swapchain->images.reset();
    swapchain->blind = std::make_unique<BlindSurface>(info->width, info->height);
    *surface = swapchain->blind->surface;
  }
  PHONE_LOG("a surface of %ux%u for Android%s", info->width, info->height, swapchain->blind ? ", which is not shown" : "");
  if (!*surface) return XR_ERROR_RUNTIME_FAILURE;
  *out = to_handle<XrSwapchain>(add_object(swapchain));
  return XR_SUCCESS;
}
#define CHECK_SWAPCHAIN(handle)              \
  Lock lock(g_lock);                         \
  auto swapchain = get<Swapchain>(handle);   \
  if (!swapchain) return XR_ERROR_HANDLE_INVALID
API destroy_swapchain(XrSwapchain handle) {
  CHECK_SWAPCHAIN(handle);
  if (g_session) g_session->leave(swapchain->images);
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
API swapchain_images(XrSwapchain handle, std::uint32_t capacity, std::uint32_t* count, XrSwapchainImageBaseHeader* out) {
  CHECK_SWAPCHAIN(handle);
  if (!count) return XR_ERROR_VALIDATION_FAILURE;
  if (!swapchain->images) return XR_ERROR_CALL_ORDER_INVALID;  // Android's
  *count = swapchain->images->count();
  if (!capacity) return XR_SUCCESS;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
  return swapchain->images->enumerate(capacity, out);
}
API acquire_image(XrSwapchain handle, const XrSwapchainImageAcquireInfo*, std::uint32_t* index) {
  CHECK_SWAPCHAIN(handle);
  if (!index) return XR_ERROR_VALIDATION_FAILURE;
  if (!swapchain->images) return XR_ERROR_CALL_ORDER_INVALID;
  const auto count = swapchain->images->count();
  const bool still = swapchain->info.createFlags & XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT;
  if (swapchain->acquired.size() >= count || (still && swapchain->used)) return XR_ERROR_CALL_ORDER_INVALID;
  if (!swapchain->used && !swapchain->images->prepare()) return XR_ERROR_RUNTIME_FAILURE;
  *index = swapchain->next;
  swapchain->acquired.push_back(swapchain->next);
  swapchain->next = (swapchain->next + 1) % count;
  swapchain->used = true;
  return XR_SUCCESS;
}
API wait_image(XrSwapchain handle, const XrSwapchainImageWaitInfo*) {
  CHECK_SWAPCHAIN(handle);
  if (swapchain->acquired.empty() || swapchain->waited) return XR_ERROR_CALL_ORDER_INVALID;
  swapchain->waited = true;
  return XR_SUCCESS;
}
API release_image(XrSwapchain handle, const XrSwapchainImageReleaseInfo*) {
  CHECK_SWAPCHAIN(handle);
  if (!swapchain->waited) return XR_ERROR_CALL_ORDER_INVALID;
  swapchain->waited = false;
  swapchain->released = swapchain->acquired.front();
  swapchain->acquired.pop_front();
  swapchain->any_released = true;
  swapchain->images->released(swapchain->released);
  return XR_SUCCESS;
}

// Drawing the edges less sharply. It is a wish, and a phone's picture is drawn sharp
// everywhere, but Meta's plugin counts on making a profile for it.
struct FoveationProfile : Object {};
API create_foveation(XrSession handle, const XrFoveationProfileCreateInfoFB* info, XrFoveationProfileFB* out) {
  CHECK_SESSION(handle);
  if (!info || !out || info->type != XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB) return XR_ERROR_VALIDATION_FAILURE;
  *out = to_handle<XrFoveationProfileFB>(add_object(std::make_shared<FoveationProfile>()));
  return XR_SUCCESS;
}
API destroy_foveation(XrFoveationProfileFB handle) {
  Lock lock(g_lock);
  if (!get<FoveationProfile>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
// How a picture is to be smoothed. The phone's screen smooths them all; Meta's plugin
// calls these for every panel, whether or not it found them.
API update_swapchain(XrSwapchain handle, const XrSwapchainStateBaseHeaderFB* state) {
  CHECK_SWAPCHAIN(handle);
  return state ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}
API swapchain_state(XrSwapchain handle, XrSwapchainStateBaseHeaderFB* state) {
  CHECK_SWAPCHAIN(handle);
  return state ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}

// --- Extensions --------------------------------------------------------------------
API time_from_timespec(XrInstance handle, const timespec* in, XrTime* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!in || !out) return XR_ERROR_VALIDATION_FAILURE;
  *out = XrTime(in->tv_sec) * 1'000'000'000 + in->tv_nsec;
  return *out > 0 ? XR_SUCCESS : XR_ERROR_TIME_INVALID;
}
API timespec_from_time(XrInstance handle, XrTime in, timespec* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (in <= 0) return XR_ERROR_TIME_INVALID;
  *out = {time_t(in / 1'000'000'000), long(in % 1'000'000'000)};
  return XR_SUCCESS;
}
// Quest's rates, for the games that choose among them; the player's choice is what runs.
constexpr std::array kRates{60.f, 72.f, 80.f, 90.f, 120.f};
API refresh_rates(XrSession handle, std::uint32_t capacity, std::uint32_t* count, float* out) {
  CHECK_SESSION(handle);
  return copy_list(kRates, capacity, count, out);
}
API get_refresh_rate(XrSession handle, float* out) {
  CHECK_SESSION(handle);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  *out = rig().get(Setting::refresh_rate);
  return XR_SUCCESS;
}
API request_refresh_rate(XrSession handle, float rate) {
  CHECK_SESSION(handle);
  if (rate != 0 && std::ranges::find(kRates, rate) == kRates.end()) return XR_ERROR_DISPLAY_REFRESH_RATE_UNSUPPORTED_FB;
  return XR_SUCCESS;
}

// --- XR_EXT_debug_utils --------------------------------------------------------------
// Khronos' loader has it whatever the headset, and this library stands in for that loader. The runtime has nothing to
// tell this way; what the game says itself goes to its own listeners.
struct Listener : Object { XrDebugUtilsMessengerCreateInfoEXT info; };
API create_listener(XrInstance handle, const XrDebugUtilsMessengerCreateInfoEXT* info, XrDebugUtilsMessengerEXT* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  auto listener = std::make_shared<Listener>();
  listener->info = *info;
  *out = to_handle<XrDebugUtilsMessengerEXT>(add_object(listener));
  return XR_SUCCESS;
}
API destroy_listener(XrDebugUtilsMessengerEXT handle) {
  Lock lock(g_lock);
  if (!get<Listener>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
API name_object(XrInstance handle, const XrDebugUtilsObjectNameInfoEXT* info) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  return info ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}
API submit_message(XrInstance handle, XrDebugUtilsMessageSeverityFlagsEXT severity, XrDebugUtilsMessageTypeFlagsEXT kinds, const XrDebugUtilsMessengerCallbackDataEXT* data) {
  std::vector<XrDebugUtilsMessengerCreateInfoEXT> all;
  {
    Lock lock(g_lock);
    if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
    if (!data) return XR_ERROR_VALIDATION_FAILURE;
    for (const auto& entry : g_objects)
      if (const auto one = std::dynamic_pointer_cast<Listener>(entry.second)) all.push_back(one->info);
  }
  for (const auto& one : all)
    if ((one.messageSeverities & severity) && (one.messageTypes & kinds) && one.userCallback) one.userCallback(severity, kinds, data, one.userData);
  return XR_SUCCESS;
}
API begin_label(XrSession handle, const XrDebugUtilsLabelEXT* label) {
  CHECK_SESSION(handle);
  return label ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}
API end_label(XrSession handle) {
  CHECK_SESSION(handle);
  return XR_SUCCESS;
}

// --- What games ask of a headset that a phone settles itself -----------------------
API initialize_loader(const XrLoaderInitInfoBaseHeaderKHR* info) { return info ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE; }
// Hints: Android runs the phone's processor and picks its threads' cores.
API performance_level(XrSession handle, XrPerfSettingsDomainEXT, XrPerfSettingsLevelEXT) {
  CHECK_SESSION(handle);
  return XR_SUCCESS;
}
API application_thread(XrSession handle, XrAndroidThreadTypeKHR, std::uint32_t) {
  CHECK_SESSION(handle);
  return XR_SUCCESS;
}
// The phone's screen keeps its own colours whatever the game names.
constexpr std::array kColorSpaces{XR_COLOR_SPACE_REC709_FB, XR_COLOR_SPACE_REC2020_FB, XR_COLOR_SPACE_P3_FB,
                                  XR_COLOR_SPACE_RIFT_CV1_FB, XR_COLOR_SPACE_RIFT_S_FB, XR_COLOR_SPACE_QUEST_FB,
                                  XR_COLOR_SPACE_ADOBE_RGB_FB, XR_COLOR_SPACE_UNMANAGED_FB};
API color_spaces(XrSession handle, std::uint32_t capacity, std::uint32_t* count, XrColorSpaceFB* out) {
  CHECK_SESSION(handle);
  return copy_list(kColorSpaces, capacity, count, out);
}
API set_color_space(XrSession handle, XrColorSpaceFB space) {
  CHECK_SESSION(handle);
  return std::ranges::find(kColorSpaces, space) != kColorSpaces.end() ? XR_SUCCESS : XR_ERROR_COLOR_SPACE_UNSUPPORTED_FB;
}

struct Function { std::string_view name; PFN_xrVoidFunction function; };
template <class T>
PFN_xrVoidFunction plain(T function) { return reinterpret_cast<PFN_xrVoidFunction>(function); }
const Function kFunctions[]{
    {"xrGetInstanceProcAddr", plain(get_proc)},
    {"xrEnumerateInstanceExtensionProperties", plain(enumerate_extensions)},
    {"xrEnumerateApiLayerProperties", plain(enumerate_layers)},
    {"xrInitializeLoaderKHR", plain(initialize_loader)},
    {"xrPerfSettingsSetPerformanceLevelEXT", plain(performance_level)},
    {"xrSetAndroidApplicationThreadKHR", plain(application_thread)},
    {"xrEnumerateColorSpacesFB", plain(color_spaces)},
    {"xrSetColorSpaceFB", plain(set_color_space)},
    {"xrCreateInstance", plain(create_instance)},
    {"xrDestroyInstance", plain(destroy_instance)},
    {"xrGetInstanceProperties", plain(instance_properties)},
    {"xrPollEvent", plain(poll_event)},
    {"xrResultToString", plain(result_to_string)},
    {"xrStructureTypeToString", plain(structure_type_to_string)},
    {"xrStringToPath", plain(string_to_path)},
    {"xrPathToString", plain(path_to_string)},
    {"xrGetSystem", plain(get_system)},
    {"xrGetSystemProperties", plain(system_properties)},
    {"xrEnumerateViewConfigurations", plain(view_configurations)},
    {"xrGetViewConfigurationProperties", plain(view_configuration_properties)},
    {"xrEnumerateViewConfigurationViews", plain(view_configuration_views)},
    {"xrEnumerateEnvironmentBlendModes", plain(blend_modes)},
    {"xrGetOpenGLESGraphicsRequirementsKHR", plain(gles_requirements)},
    {"xrGetVulkanGraphicsRequirementsKHR", plain(vulkan_requirements)},
    {"xrGetVulkanGraphicsRequirements2KHR", plain(vulkan_requirements)},
    {"xrGetVulkanInstanceExtensionsKHR", plain(vulkan_instance_extensions)},
    {"xrGetVulkanDeviceExtensionsKHR", plain(vulkan_device_extensions)},
    {"xrGetVulkanGraphicsDeviceKHR", plain(vulkan_device)},
    {"xrGetVulkanGraphicsDevice2KHR", plain(vulkan_device2)},
    {"xrCreateVulkanInstanceKHR", plain(create_vulkan_instance)},
    {"xrCreateVulkanDeviceKHR", plain(create_vulkan_device)},
    {"xrCreateSession", plain(create_session)},
    {"xrDestroySession", plain(destroy_session)},
    {"xrBeginSession", plain(begin_session)},
    {"xrEndSession", plain(end_session)},
    {"xrRequestExitSession", plain(request_exit)},
    {"xrWaitFrame", plain(wait_frame)},
    {"xrBeginFrame", plain(begin_frame)},
    {"xrEndFrame", plain(end_frame)},
    {"xrLocateViews", plain(locate_views)},
    {"xrEnumerateReferenceSpaces", plain(reference_spaces)},
    {"xrCreateReferenceSpace", plain(create_reference_space)},
    {"xrGetReferenceSpaceBoundsRect", plain(bounds)},
    {"xrLocateSpace", plain(locate_space)},
    {"xrLocateSpaces", plain(locate_spaces)},
    {"xrLocateSpacesKHR", plain(locate_spaces)},
    {"xrDestroySpace", plain(destroy_space)},
    {"xrEnumerateSwapchainFormats", plain(swapchain_formats)},
    {"xrCreateSwapchain", plain(create_swapchain)},
    {"xrCreateSwapchainAndroidSurfaceKHR", plain(create_surface_swapchain)},
    {"xrDestroySwapchain", plain(destroy_swapchain)},
    {"xrEnumerateSwapchainImages", plain(swapchain_images)},
    {"xrAcquireSwapchainImage", plain(acquire_image)},
    {"xrWaitSwapchainImage", plain(wait_image)},
    {"xrReleaseSwapchainImage", plain(release_image)},
    {"xrCreateFoveationProfileFB", plain(create_foveation)},
    {"xrDestroyFoveationProfileFB", plain(destroy_foveation)},
    {"xrUpdateSwapchainFB", plain(update_swapchain)},
    {"xrGetSwapchainStateFB", plain(swapchain_state)},
    {"xrConvertTimespecTimeToTimeKHR", plain(time_from_timespec)},
    {"xrConvertTimeToTimespecTimeKHR", plain(timespec_from_time)},
    {"xrEnumerateDisplayRefreshRatesFB", plain(refresh_rates)},
    {"xrGetDisplayRefreshRateFB", plain(get_refresh_rate)},
    {"xrRequestDisplayRefreshRateFB", plain(request_refresh_rate)},
    {"xrCreateDebugUtilsMessengerEXT", plain(create_listener)},
    {"xrDestroyDebugUtilsMessengerEXT", plain(destroy_listener)},
    {"xrSetDebugUtilsObjectNameEXT", plain(name_object)},
    {"xrSubmitDebugUtilsMessageEXT", plain(submit_message)},
    {"xrSessionBeginDebugUtilsLabelRegionEXT", plain(begin_label)},
    {"xrSessionEndDebugUtilsLabelRegionEXT", plain(end_label)},
    {"xrSessionInsertDebugUtilsLabelEXT", plain(begin_label)},
};

// A headset has an extension's functions only for games that asked for it, and some games go by
// what they find. Which extension each function is from: tools/exports.py, from Khronos' headers.
struct Owner { std::string_view function, extension; };
constexpr Owner kOwners[]{
#include "owners.inc"
};
static_assert(std::ranges::is_sorted(kOwners, {}, &Owner::function));
std::string_view extension_of(std::string_view function) {
  const auto found = std::ranges::lower_bound(kOwners, function, {}, &Owner::function);
  return found != std::end(kOwners) && found->function == function ? found->extension : std::string_view();
}
bool asked_for(std::string_view name) {
  if (!g_instance || name == "xrInitializeLoaderKHR") return true;
  if (name == "xrLocateSpaces") return g_instance->api >= XR_MAKE_VERSION(1, 1, 0);
  const auto extension = extension_of(name);
  return extension.empty() || g_instance->extensions.contains(extension);
}
// Games may name any extension a Quest has (create_instance), and call its functions without a look at what they got.
XRAPI_ATTR XrResult XRAPI_CALL absent() { return XR_ERROR_FEATURE_UNSUPPORTED; }
}  // namespace

XRAPI_ATTR XrResult XRAPI_CALL get_proc(XrInstance, const char* name, PFN_xrVoidFunction* function) {
  if (!name || !function) return XR_ERROR_VALIDATION_FAILURE;
  *function = nullptr;
  if (!asked_for(name)) {
    PHONE_LOG("the game looked for %s without asking for its extension", name);
    return XR_ERROR_FUNCTION_UNSUPPORTED;
  }
  for (const auto& entry : kFunctions)
    if (entry.name == name) *function = entry.function;
  if (!*function) *function = find_action_function(name);
  if (!*function) *function = find_hand_function(name);
  if (!*function) *function = find_extra_function(name);
  if (!*function) *function = find_scene_function(name);
  if (!*function) {
    const auto extension = extension_of(name);
    const bool named = !extension.empty() && g_instance && g_instance->extensions.contains(extension);
    if (named) *function = plain(absent);
    PHONE_LOG("the game looked for %s%s", name, named ? ", which does nothing here" : "");
  }
  return *function ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}
}  // namespace flat::phone

extern "C" __attribute__((visibility("default"))) XRAPI_ATTR XrResult XRAPI_CALL
xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo* loader, XrNegotiateRuntimeRequest* request) {
  if (!loader || !request || loader->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
      request->structType != XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST ||
      loader->minInterfaceVersion > XR_CURRENT_LOADER_RUNTIME_VERSION ||
      loader->maxInterfaceVersion < XR_CURRENT_LOADER_RUNTIME_VERSION)
    return XR_ERROR_INITIALIZATION_FAILED;
  request->runtimeInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
  request->runtimeApiVersion = flat::phone::kApi;
  request->getInstanceProcAddr = flat::phone::get_proc;
  flat::phone::g_loader_asks = true;
  return XR_SUCCESS;
}
