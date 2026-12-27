// SPDX-License-Identifier: GPL-3.0-or-later
// OpenXR actions on the virtual controllers.
#include "phone/components.h"
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/runtime.h"

#include <algorithm>
#include <atomic>
#include <iterator>

namespace flat::phone {
struct ActionSet : Object {
  std::uint64_t handle = 0;
  std::string name, label;
  std::uint32_t priority = 0;
  bool attached = false;
};
struct Binding {
  XrPath path = XR_NULL_PATH;
  Input input{};
};
struct Action : Object {
  std::uint64_t handle = 0;
  std::weak_ptr<ActionSet> set;
  std::string name, label;
  XrActionType type{};
  std::vector<XrPath> subactions;  // empty: none declared
  std::vector<Binding> bindings;   // of the current profiles
  // One state per hand and one for both.
  struct State {
    Value value;
    bool active = false, changed = false;
    XrTime time = 0;
  };
  std::array<State, 3> states;
};
namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
#define API XRAPI_ATTR XrResult XRAPI_CALL
constexpr std::string_view kHands[]{"/user/hand/left", "/user/hand/right"};

// Which of the game's profiles the controllers are: Quest's own first, then
// the ones closest to them.
constexpr std::string_view kProfiles[]{
    "/interaction_profiles/oculus/touch_controller",
    "/interaction_profiles/meta/touch_controller_quest_2",
    "/interaction_profiles/meta/touch_plus_controller",
    "/interaction_profiles/meta/touch_controller_plus",
    "/interaction_profiles/meta/touch_pro_controller",
    "/interaction_profiles/facebook/touch_controller_pro",
    "/interaction_profiles/valve/index_controller",
    "/interaction_profiles/hp/mixed_reality_controller",
    "/interaction_profiles/htc/vive_cosmos_controller",
    "/interaction_profiles/microsoft/motion_controller",
    "/interaction_profiles/khr/generic_controller",
    "/interaction_profiles/htc/vive_controller",
    "/interaction_profiles/khr/simple_controller",
};

// Those for bare hands, which take an extension each, the better one first. A headset also has bare hands play the
// simplest of the controllers, where a pinch selects.
constexpr std::string_view kBareHands[]{"/interaction_profiles/ext/hand_interaction_ext", "/interaction_profiles/microsoft/hand_interaction"};
constexpr std::string_view kSimple = "/interaction_profiles/khr/simple_controller";

// A Quest refuses the profiles of other makers' extensions, and games made for
// several headsets go by that: they suggest Pico's first and Quest's only when
// it is refused.
bool known_profile(const Instance& instance, std::string_view profile) {
  if (profile == kBareHands[0]) return instance.extensions.contains("XR_EXT_hand_interaction");
  if (profile == kBareHands[1]) return instance.extensions.contains("XR_MSFT_hand_interaction");
  if (profile == "/interaction_profiles/logitech/mx_ink_stylus_logitech") return instance.extensions.contains("XR_LOGITECH_mx_ink_stylus_interaction");
  constexpr std::string_view core[]{
      "/interaction_profiles/google/daydream_controller", "/interaction_profiles/htc/vive_pro",
      "/interaction_profiles/microsoft/xbox_controller",  "/interaction_profiles/oculus/go_controller"};
  // Since OpenXR 1.1 every headset takes these, too, and leaves them unused.
  constexpr std::string_view later[]{
      "/interaction_profiles/bytedance/pico_neo3_controller", "/interaction_profiles/bytedance/pico4_controller",
      "/interaction_profiles/htc/vive_focus3_controller",     "/interaction_profiles/ml/ml2_controller",
      "/interaction_profiles/samsung/odyssey_controller",     "/interaction_profiles/meta/touch_controller_quest_1_rift_s",
      "/interaction_profiles/meta/touch_controller_rift_cv1"};
  const auto among = [&](const auto& list) { return std::ranges::find(list, profile) != std::end(list); };
  return among(kProfiles) || among(core) || (instance.api >= XR_MAKE_VERSION(1, 1, 0) && among(later));
}

// 0 or 1 for a hand's top-level path, 2 for none, -1 for another.
int hand_index(const Instance& instance, XrPath path) {
  if (path == XR_NULL_PATH) return 2;
  const auto* text = instance.text(path);
  if (!text) return -1;
  for (int i = 0; i < 2; ++i)
    if (*text == kHands[i]) return i;
  return -1;
}
bool declared(const Action& action, XrPath subaction) {
  return subaction == XR_NULL_PATH || std::ranges::find(action.subactions, subaction) != action.subactions.end();
}
bool valid_name(const char* name) {
  const std::string_view text = name;
  return !text.empty() && text.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.") == text.npos;
}
[[clang::no_destroy]] std::vector<std::weak_ptr<Action>> g_actions;

API create_action_set(XrInstance handle, const XrActionSetCreateInfo* info, XrActionSet* out) {
  Lock lock(g_lock);
  if (!get<Instance>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  if (!valid_name(info->actionSetName)) return XR_ERROR_NAME_INVALID;
  if (!*info->localizedActionSetName) return XR_ERROR_LOCALIZED_NAME_INVALID;
  auto set = std::make_shared<ActionSet>();
  set->name = info->actionSetName;
  set->label = info->localizedActionSetName;
  set->priority = info->priority;
  set->handle = add_object(set);
  *out = to_handle<XrActionSet>(set->handle);
  return XR_SUCCESS;
}
API destroy_action_set(XrActionSet handle) {
  Lock lock(g_lock);
  if (!get<ActionSet>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
API create_action(XrActionSet handle, const XrActionCreateInfo* info, XrAction* out) {
  Lock lock(g_lock);
  const auto set = get<ActionSet>(handle);
  if (!set) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out || (info->countSubactionPaths && !info->subactionPaths)) return XR_ERROR_VALIDATION_FAILURE;
  if (set->attached) return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
  if (!valid_name(info->actionName)) return XR_ERROR_NAME_INVALID;
  if (!*info->localizedActionName) return XR_ERROR_LOCALIZED_NAME_INVALID;
  auto action = std::make_shared<Action>();
  action->set = set;
  action->name = info->actionName;
  action->label = info->localizedActionName;
  action->type = info->actionType;
  for (std::uint32_t i = 0; i < info->countSubactionPaths; ++i) {
    if (!g_instance->text(info->subactionPaths[i])) return XR_ERROR_PATH_INVALID;
    action->subactions.push_back(info->subactionPaths[i]);
  }
  action->handle = add_object(action);
  std::erase_if(g_actions, [](const auto& a) { return a.expired(); });
  g_actions.push_back(action);
  *out = to_handle<XrAction>(action->handle);
  return XR_SUCCESS;
}
API destroy_action(XrAction handle) {
  Lock lock(g_lock);
  if (!get<Action>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}
API suggest_bindings(XrInstance handle, const XrInteractionProfileSuggestedBinding* info) {
  Lock lock(g_lock);
  const auto instance = get<Instance>(handle);
  if (!instance) return XR_ERROR_HANDLE_INVALID;
  if (!info || !info->countSuggestedBindings || !info->suggestedBindings) return XR_ERROR_VALIDATION_FAILURE;
  if (g_session && g_session->attached) return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
  const auto* profile = instance->text(info->interactionProfile);
  if (!profile) return XR_ERROR_PATH_INVALID;
  if (!known_profile(*instance, *profile)) return XR_ERROR_PATH_UNSUPPORTED;
  std::vector<XrActionSuggestedBinding> bindings(info->suggestedBindings,
                                                 info->suggestedBindings + info->countSuggestedBindings);
  for (const auto& binding : bindings) {
    const auto action = get<Action>(binding.action);
    if (!action) return XR_ERROR_HANDLE_INVALID;
    const auto* text = instance->text(binding.binding);
    if (!text) return XR_ERROR_PATH_INVALID;
    if (!text->starts_with("/user/")) return XR_ERROR_PATH_UNSUPPORTED;
  }
  instance->suggested[info->interactionProfile] = std::move(bindings);
  return XR_SUCCESS;
}

// Gives each hand the best profile the game knows and its actions their inputs.
// Bare hands have one of their own; a game that does not know it goes by their
// joints alone (hand_tracking.cpp).
void bind(Session& session) {
  auto& instance = *session.instance;
  session.bare = bare_hands();
  for (const auto& weak : g_actions)
    if (const auto action = weak.lock()) action->bindings.clear();
  std::vector<XrPath> order;
  const std::array bare{instance.path(kBareHands[0]), instance.path(kBareHands[1])};
  if (session.bare) {
    for (const auto path : bare) if (instance.suggested.contains(path)) order.push_back(path);
    // Meta's plug-in asks about hands in its own way, and would take this for a controller as well.
    if (const auto simple = instance.path(kSimple); instance.suggested.contains(simple) && !instance.engine.starts_with("Oculus VR Plugin")) order.push_back(simple);
  } else {
    for (const auto name : kProfiles)
      if (const auto path = instance.path(name); instance.suggested.contains(path)) order.push_back(path);
    for (const auto& [path, bindings] : instance.suggested)
      if (!std::ranges::contains(bare, path) && std::ranges::find(order, path) == order.end()) order.push_back(path);
  }
  for (int hand = 0; hand < 2; ++hand) {
    session.profile[hand] = XR_NULL_PATH;
    for (const auto path : order) {
      int bound = 0;
      for (const auto& suggested : instance.suggested[path]) {
        const auto action = get<Action>(suggested.action);
        const auto set = action ? action->set.lock() : nullptr;
        if (!set || !session.attached_sets.contains(set->handle)) continue;
        const auto input = parse_input(*instance.text(suggested.binding));
        if (!input || input->hand != hand) continue;
        action->bindings.push_back({suggested.binding, *input});
        ++bound;
      }
      if (!bound) continue;
      session.profile[hand] = path;
      PHONE_LOG("%s hand: %s, %d bindings", hand ? "right" : "left", instance.text(path)->c_str(), bound);
      break;
    }
  }
  XrEventDataInteractionProfileChanged event{XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED};
  event.session = to_handle<XrSession>(session.handle);
  instance.event(event);
}

API attach_action_sets(XrSession handle, const XrSessionActionSetsAttachInfo* info) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info || !info->countActionSets || !info->actionSets) return XR_ERROR_VALIDATION_FAILURE;
  if (session->attached) return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
  std::vector<std::shared_ptr<ActionSet>> sets;
  for (std::uint32_t i = 0; i < info->countActionSets; ++i) {
    sets.push_back(get<ActionSet>(info->actionSets[i]));
    if (!sets.back()) return XR_ERROR_HANDLE_INVALID;
  }
  for (const auto& set : sets) {
    set->attached = true;
    session->attached_sets.insert(set->handle);
  }
  for (const auto& weak : g_actions)
    if (const auto action = weak.lock()) action->states = {};
  session->attached = true;
  bind(*session);
  return XR_SUCCESS;
}
API current_profile(XrSession handle, XrPath top, XrInteractionProfileState* out) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  if (!session->attached) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
  const auto* text = session->instance->text(top);
  if (!text) return XR_ERROR_PATH_INVALID;
  const int hand = hand_index(*session->instance, top);
  if (hand < 0 && *text != "/user/head" && *text != "/user/gamepad" && *text != "/user/treadmill")
    return XR_ERROR_PATH_UNSUPPORTED;
  out->interactionProfile = hand == 0 || hand == 1 ? session->profile[hand] : XR_NULL_PATH;
  return XR_SUCCESS;
}

float magnitude(const Value& v) { return std::hypot(v.x, v.y); }

API sync_actions(XrSession handle, const XrActionsSyncInfo* info) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info || (info->countActiveActionSets && !info->activeActionSets)) return XR_ERROR_VALIDATION_FAILURE;
  // For each active set, the hands it is active for.
  struct Active { ActionSet* set; std::array<bool, 2> hands; };
  std::vector<std::shared_ptr<ActionSet>> keep;
  std::vector<Active> active;
  for (std::uint32_t i = 0; i < info->countActiveActionSets; ++i) {
    const auto& entry = info->activeActionSets[i];
    const auto set = get<ActionSet>(entry.actionSet);
    if (!set) return XR_ERROR_HANDLE_INVALID;
    if (!session->attached_sets.contains(set->handle)) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    const int hand = hand_index(*session->instance, entry.subactionPath);
    keep.push_back(set);
    active.push_back({set.get(), {hand == 2 || hand == 0, hand == 2 || hand == 1}});
  }
  if (session->attached && session->bare != bare_hands()) bind(*session);
  const bool focused = session->state == XR_SESSION_STATE_FOCUSED;
  const auto now = now_ns();
  const auto state = rig().advance(now);
  // An input that several active sets bind goes to the ones of highest priority.
  std::map<std::pair<int, Component>, std::uint32_t> owner;
  const auto is_active = [&](const Action& action, int hand) {
    const auto set = action.set.lock();
    return set && std::ranges::any_of(active, [&](const Active& a) { return a.set == set.get() && a.hands[hand]; });
  };
  for (const auto& weak : g_actions)
    if (const auto action = weak.lock())
      for (const auto& binding : action->bindings)
        if (is_active(*action, binding.input.hand)) {
          auto& top = owner[{binding.input.hand, binding.input.component}];
          top = std::max(top, action->set.lock()->priority);
        }
  for (const auto& weak : g_actions) {
    const auto action = weak.lock();
    if (!action) continue;
    std::array<Action::State, 3> next;
    if (focused)
      for (const auto& binding : action->bindings) {
        const auto [hand, component] = binding.input;
        if (!is_active(*action, hand) || action->set.lock()->priority < owner[{hand, component}]) continue;
        const auto value = read(state.hands[hand], component);
        for (const int slot : {hand, 2}) {
          next[slot].active = true;
          if (magnitude(value) > magnitude(next[slot].value)) next[slot].value = value;
        }
      }
    for (int i = 0; i < 3; ++i) {
      auto& old = action->states[i];
      auto& s = next[i];
      const bool boolean = action->type == XR_ACTION_TYPE_BOOLEAN_INPUT;
      // A trigger as a button: pressed past the middle, let go a little before it.
      if (boolean) s.value = {s.value.x > (old.value.x > 0.5f ? 0.45f : 0.55f) ? 1.f : 0.f, 0};
      s.changed = s.active && old.active && (s.value.x != old.value.x || s.value.y != old.value.y);
      s.time = s.changed || !old.time ? now : old.time;
      old = s;
    }
  }
  if (focused) rig().buttons_read();
  return focused ? XR_SUCCESS : XR_SESSION_NOT_FOCUSED;
}

XrResult find_state(XrSession handle, const XrActionStateGetInfo* info, XrActionType type, Lock& lock,
                    const Action::State*& out) {
  lock = Lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  const auto action = get<Action>(info->action);
  if (!action) return XR_ERROR_HANDLE_INVALID;
  if (action->type != type) return XR_ERROR_ACTION_TYPE_MISMATCH;
  const auto set = action->set.lock();
  if (!set || !session->attached_sets.contains(set->handle)) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
  if (!session->instance->text(info->subactionPath) && info->subactionPath != XR_NULL_PATH) return XR_ERROR_PATH_INVALID;
  if (!declared(*action, info->subactionPath)) return XR_ERROR_PATH_UNSUPPORTED;
  static const Action::State none;
  const int hand = hand_index(*session->instance, info->subactionPath);
  out = hand < 0 ? &none : &action->states[hand];
  return XR_SUCCESS;
}
template <class T, class Assign>
XrResult get_state(XrSession session, const XrActionStateGetInfo* info, XrActionType type, T* out, Assign&& assign) {
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  Lock lock;
  const Action::State* state = nullptr;
  if (const auto result = find_state(session, info, type, lock, state); XR_FAILED(result)) return result;
  out->isActive = state->active;
  if constexpr (requires { out->currentState; }) {
    assign(*state);
    out->changedSinceLastSync = state->active && state->changed;
    out->lastChangeTime = state->active ? state->time : 0;
  }
  return XR_SUCCESS;
}
API state_boolean(XrSession session, const XrActionStateGetInfo* info, XrActionStateBoolean* out) {
  return get_state(session, info, XR_ACTION_TYPE_BOOLEAN_INPUT, out,
                   [&](const Action::State& s) { out->currentState = s.active && s.value.x > 0.5f; });
}
API state_float(XrSession session, const XrActionStateGetInfo* info, XrActionStateFloat* out) {
  return get_state(session, info, XR_ACTION_TYPE_FLOAT_INPUT, out,
                   [&](const Action::State& s) { out->currentState = s.active ? s.value.x : 0; });
}
API state_vector(XrSession session, const XrActionStateGetInfo* info, XrActionStateVector2f* out) {
  return get_state(session, info, XR_ACTION_TYPE_VECTOR2F_INPUT, out, [&](const Action::State& s) {
    out->currentState = s.active ? XrVector2f{s.value.x, s.value.y} : XrVector2f{};
  });
}
API state_pose(XrSession session, const XrActionStateGetInfo* info, XrActionStatePose* out) {
  return get_state(session, info, XR_ACTION_TYPE_POSE_INPUT, out, [](const Action::State&) {});
}

API create_action_space(XrSession handle, const XrActionSpaceCreateInfo* info, XrSpace* out) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  const auto action = get<Action>(info->action);
  if (!action) return XR_ERROR_HANDLE_INVALID;
  if (action->type != XR_ACTION_TYPE_POSE_INPUT) return XR_ERROR_ACTION_TYPE_MISMATCH;
  if (info->subactionPath != XR_NULL_PATH && !session->instance->text(info->subactionPath)) return XR_ERROR_PATH_INVALID;
  if (!declared(*action, info->subactionPath)) return XR_ERROR_PATH_UNSUPPORTED;
  const auto& q = info->poseInActionSpace.orientation;
  if (std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) > 0.02f) return XR_ERROR_POSE_INVALID;
  auto space = std::make_shared<Space>();
  space->session = session;
  space->action = action;
  space->subaction = info->subactionPath;
  space->offset = info->poseInActionSpace;
  *out = to_handle<XrSpace>(add_object(space));
  return XR_SUCCESS;
}

// On the skin of the palm: -Z goes along the stretched fingers, and X out of the left palm's back and into the right palm.
XrPosef palm(const HandState& state, int hand) {
  const float side = hand ? 1 : -1;
  if (bare_hands()) {  // whose joints have the back of the hand up
    const auto [pose, radius] = bare_hand(state, hand)[XR_HAND_JOINT_PALM_EXT];
    return {multiply(pose.orientation, about({0, 0, 1}, side * kPi / 2)), pose.position + rotate(pose.orientation, {0, -radius, 0})};
  }
  return {state.aim.orientation, state.grip.position + rotate(state.aim.orientation, {side * 0.025f, 0, 0})};
}

std::vector<int> haptic_hands(const Session& session, const XrHapticActionInfo& info, const Action& action) {
  std::vector<int> out;
  const int wanted = hand_index(*session.instance, info.subactionPath);
  for (const auto& binding : action.bindings)
    if (binding.input.component == Component::haptic && (wanted == 2 || wanted == binding.input.hand))
      out.push_back(binding.input.hand);
  return out;
}
}  // namespace
static int motor_strength(float amplitude) { return int(std::clamp(amplitude, 0.f, 1.f) * 255); }
// The hands that the phone's one motor shakes for, a bit each: the one that shook last.
static std::atomic<unsigned> g_shaken{0};
void shake(std::span<const int> hands, std::int64_t nanoseconds, float amplitude) {
  const int milliseconds = nanoseconds <= 0 ? 15 : int(std::clamp<std::int64_t>(nanoseconds / 1'000'000, 10, 2000));
  const int strength = motor_strength(amplitude);
  unsigned all = 0;
  for (const int hand : hands) all |= 1u << hand;
  if (strength <= 0) {  // a vibration takes the place of the last: Meta's newer kits begin one of two seconds, and end it with one of no strength
    if (g_shaken.fetch_and(~all) & all) vibrate(0, 0);  // once: some games say so in every frame, and Android takes its time
    return;
  }
  for (const int hand : hands)
    if (rig().touched(hand)) PHONE_LOG("the %s hand touched something", hand ? "right" : "left");
  g_shaken = all;
  vibrate(milliseconds, strength);
}
namespace {
constexpr float kSampleRate = 2000;  // Hz: what a Quest's controllers take
API apply_haptics(XrSession handle, const XrHapticActionInfo* info, const XrHapticBaseHeader* feedback) {
  std::vector<int> felt;
  {
    Lock lock(g_lock);
    const auto session = get<Session>(handle);
    if (!session) return XR_ERROR_HANDLE_INVALID;
    if (!info || !feedback) return XR_ERROR_VALIDATION_FAILURE;
    const auto action = get<Action>(info->action);
    if (!action) return XR_ERROR_HANDLE_INVALID;
    if (action->type != XR_ACTION_TYPE_VIBRATION_OUTPUT) return XR_ERROR_ACTION_TYPE_MISMATCH;
    // It takes all of it at once, and says so in any case: games go on from there.
    if (int(feedback->type) == XR_TYPE_HAPTIC_PCM_VIBRATION_FB)
      if (const auto* pcm = reinterpret_cast<const XrHapticPcmVibrationFB*>(feedback); pcm->samplesConsumed) *pcm->samplesConsumed = pcm->bufferSize;
    if (session->state != XR_SESSION_STATE_FOCUSED) return XR_SESSION_NOT_FOCUSED;
    felt = haptic_hands(*session, *info, *action);
  }
  if (felt.empty()) return XR_SUCCESS;  // for something without a motor
  // A phone's motor gets the strongest part of what has a shape, for as long as it takes.
  const auto strongest = [](const float* values, std::uint32_t count) {
    float most = 0;
    for (std::uint32_t i = 0; values && i < count; ++i) most = std::max(most, std::abs(values[i]));
    return most;
  };
  switch (int(feedback->type)) {
    case XR_TYPE_HAPTIC_VIBRATION: {
      const auto& vibration = *reinterpret_cast<const XrHapticVibration*>(feedback);
      shake(felt, vibration.duration, vibration.amplitude);
      break;
    }
    case XR_TYPE_HAPTIC_AMPLITUDE_ENVELOPE_VIBRATION_FB: {
      const auto& vibration = *reinterpret_cast<const XrHapticAmplitudeEnvelopeVibrationFB*>(feedback);
      shake(felt, vibration.duration, strongest(vibration.amplitudes, vibration.amplitudeCount));
      break;
    }
    case XR_TYPE_HAPTIC_PCM_VIBRATION_FB: {
      const auto& vibration = *reinterpret_cast<const XrHapticPcmVibrationFB*>(feedback);
      const float rate = vibration.sampleRate > 0 ? vibration.sampleRate : kSampleRate;
      const float strength = strongest(vibration.buffer, vibration.bufferSize);
      // A silent piece that is to follow the one before does not break that one off.
      if (vibration.bufferSize && !(vibration.append && !motor_strength(strength))) shake(felt, std::int64_t(double(vibration.bufferSize) / rate * 1e9), strength);
      break;
    }
    default: break;
  }
  return XR_SUCCESS;
}
API sample_rate(XrSession handle, const XrHapticActionInfo* info, XrDevicePcmSampleRateGetInfoFB* out) {
  Lock lock(g_lock);
  if (!get<Session>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out) return XR_ERROR_VALIDATION_FAILURE;
  out->sampleRate = kSampleRate;
  return XR_SUCCESS;
}
API stop_haptics(XrSession handle, const XrHapticActionInfo* info) {
  unsigned stop = 0;
  {
    Lock lock(g_lock);
    const auto session = get<Session>(handle);
    const auto action = session && info ? get<Action>(info->action) : nullptr;
    if (!action) return XR_ERROR_HANDLE_INVALID;
    for (const int hand : haptic_hands(*session, *info, *action)) stop |= 1u << hand;
  }
  if (g_shaken.fetch_and(~stop) & stop) vibrate(0, 0);  // the other hand goes on
  return XR_SUCCESS;
}
API bound_sources(XrSession handle, const XrBoundSourcesForActionEnumerateInfo* info, std::uint32_t capacity,
                  std::uint32_t* count, XrPath* out) {
  Lock lock(g_lock);
  if (!get<Session>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info) return XR_ERROR_VALIDATION_FAILURE;
  const auto action = get<Action>(info->action);
  if (!action) return XR_ERROR_HANDLE_INVALID;
  std::vector<XrPath> sources;
  for (const auto& binding : action->bindings)
    if (std::ranges::find(sources, binding.path) == sources.end()) sources.push_back(binding.path);
  return copy_list(sources, capacity, count, out);
}
API source_name(XrSession handle, const XrInputSourceLocalizedNameGetInfo* info, std::uint32_t capacity,
                std::uint32_t* count, char* out) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info || !info->whichComponents) return XR_ERROR_VALIDATION_FAILURE;
  const auto* path = session->instance->text(info->sourcePath);
  if (!path) return XR_ERROR_PATH_INVALID;
  std::string name;
  const auto add = [&](std::string_view part) { name += (name.empty() ? "" : " ") + std::string(part); };
  const auto input = parse_input(*path);
  if (info->whichComponents & XR_INPUT_SOURCE_LOCALIZED_NAME_USER_PATH_BIT)
    add(input && input->hand ? "Right hand" : "Left hand");
  if (info->whichComponents & XR_INPUT_SOURCE_LOCALIZED_NAME_INTERACTION_PROFILE_BIT) add("Touch controller");
  if (info->whichComponents & XR_INPUT_SOURCE_LOCALIZED_NAME_COMPONENT_BIT) {
    auto part = std::string_view(*path);
    if (const auto at = part.find("put/"); at != part.npos) part.remove_prefix(at + 4);
    add(part.substr(0, part.find('/')));
  }
  return copy_text(name, capacity, count, out);
}

struct Function { std::string_view name; PFN_xrVoidFunction function; };
template <class T>
PFN_xrVoidFunction plain(T function) { return reinterpret_cast<PFN_xrVoidFunction>(function); }
const Function kFunctions[]{
    {"xrGetDeviceSampleRateFB", plain(sample_rate)},
    {"xrCreateActionSet", plain(create_action_set)},
    {"xrDestroyActionSet", plain(destroy_action_set)},
    {"xrCreateAction", plain(create_action)},
    {"xrDestroyAction", plain(destroy_action)},
    {"xrSuggestInteractionProfileBindings", plain(suggest_bindings)},
    {"xrAttachSessionActionSets", plain(attach_action_sets)},
    {"xrGetCurrentInteractionProfile", plain(current_profile)},
    {"xrSyncActions", plain(sync_actions)},
    {"xrGetActionStateBoolean", plain(state_boolean)},
    {"xrGetActionStateFloat", plain(state_float)},
    {"xrGetActionStateVector2f", plain(state_vector)},
    {"xrGetActionStatePose", plain(state_pose)},
    {"xrCreateActionSpace", plain(create_action_space)},
    {"xrApplyHapticFeedback", plain(apply_haptics)},
    {"xrStopHapticFeedback", plain(stop_haptics)},
    {"xrEnumerateBoundSourcesForAction", plain(bound_sources)},
    {"xrGetInputSourceLocalizedName", plain(source_name)},
};
}  // namespace

Located locate_action(const Space& space, XrTime time) {
  Located out;
  const auto session = space.session.lock();
  if (!session) return out;
  const int wanted = hand_index(*session->instance, space.subaction);
  for (const auto& binding : space.action->bindings) {
    const auto [hand, component] = binding.input;
    if (wanted != 2 && wanted != hand) continue;
    if (component != Component::grip_pose && component != Component::aim_pose && component != Component::pinch_pose &&
        component != Component::poke_pose && component != Component::palm_pose)
      continue;
    const auto state = rig_at(time).hands[hand];
    out.pose = component == Component::grip_pose ? state.grip : state.aim;
    if (component == Component::palm_pose) out.pose = palm(state, hand);
    if (component == Component::pinch_pose || component == Component::poke_pose) {
      const auto joints = bare_hand(state, hand);
      const auto &finger = joints[XR_HAND_JOINT_INDEX_TIP_EXT].pose, &thumb = joints[XR_HAND_JOINT_THUMB_TIP_EXT].pose;
      out.pose = component == Component::poke_pose ? finger : XrPosef{state.aim.orientation, (finger.position + thumb.position) * 0.5f};
    }
    out.linear = state.linear;
    out.angular = state.angular;
    out.valid = session->state == XR_SESSION_STATE_FOCUSED;
    return out;
  }
  return out;
}

PFN_xrVoidFunction find_action_function(std::string_view name) {
  for (const auto& entry : kFunctions)
    if (entry.name == name) return entry.function;
  return nullptr;
}
}  // namespace flat::phone
