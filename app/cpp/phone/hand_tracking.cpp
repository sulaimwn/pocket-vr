// SPDX-License-Identifier: GPL-3.0-or-later
// OpenXR's bare hands: XR_EXT_hand_tracking, and what Meta's tools ask beside it.
// As on a headset, they are there while the player has put the controllers away
// (Setting::bare_hands).
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/runtime.h"

#include <algorithm>
#include <iterator>
#include <numbers>
#include <span>

namespace flat::phone {
namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
#define API XRAPI_ATTR XrResult XRAPI_CALL

struct HandTracker : Object {
  std::weak_ptr<Session> session;
  int hand = 0;
  bool bare = true, holding = false;  // it follows the hand without a controller, and with one (XR_EXT_hand_tracking_data_source)
};

API create_tracker(XrSession handle, const XrHandTrackerCreateInfoEXT* info, XrHandTrackerEXT* out) {
  Lock lock(g_lock);
  const auto session = get<Session>(handle);
  if (!session) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out || (info->hand != XR_HAND_LEFT_EXT && info->hand != XR_HAND_RIGHT_EXT) ||
      info->handJointSet != XR_HAND_JOINT_SET_DEFAULT_EXT)
    return XR_ERROR_VALIDATION_FAILURE;
  auto tracker = std::make_shared<HandTracker>();
  tracker->session = session;
  tracker->hand = info->hand == XR_HAND_RIGHT_EXT;
  if (const auto* wants = chained<XrHandTrackingDataSourceInfoEXT>(info->next, XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT);
      wants) {
    if (!wants->requestedDataSourceCount || !wants->requestedDataSources) return XR_ERROR_VALIDATION_FAILURE;
    const std::span sources(wants->requestedDataSources, wants->requestedDataSourceCount);
    for (std::size_t i = 1; i < sources.size(); ++i) if (std::ranges::contains(sources.first(i), sources[i])) return XR_ERROR_VALIDATION_FAILURE;
    tracker->bare = std::ranges::contains(sources, XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT);
    tracker->holding = std::ranges::contains(sources, XR_HAND_TRACKING_DATA_SOURCE_CONTROLLER_EXT);
  }
  PHONE_LOG("the game follows the %s hand%s", tracker->hand ? "right" : "left", tracker->holding ? ", with a controller in it too" : "");
  *out = to_handle<XrHandTrackerEXT>(add_object(tracker));
  return XR_SUCCESS;
}
API destroy_tracker(XrHandTrackerEXT handle) {
  Lock lock(g_lock);
  if (!get<HandTracker>(handle)) return XR_ERROR_HANDLE_INVALID;
  remove_object((std::uint64_t)(handle));
  return XR_SUCCESS;
}

constexpr XrSpaceLocationFlags kLocated = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                          XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;

API locate_joints(XrHandTrackerEXT handle, const XrHandJointsLocateInfoEXT* info, XrHandJointLocationsEXT* out) {
  Lock lock(g_lock);
  const auto tracker = get<HandTracker>(handle);
  if (!tracker) return XR_ERROR_HANDLE_INVALID;
  if (!info || !out || out->jointCount != XR_HAND_JOINT_COUNT_EXT || !out->jointLocations) return XR_ERROR_VALIDATION_FAILURE;
  if (info->time <= 0) return XR_ERROR_TIME_INVALID;
  const auto base = get<Space>(info->baseSpace);
  if (!base) return XR_ERROR_HANDLE_INVALID;
  auto* velocities = chained_out<XrHandJointVelocitiesEXT>(out->next, XR_TYPE_HAND_JOINT_VELOCITIES_EXT);
  if (velocities && (velocities->jointCount != XR_HAND_JOINT_COUNT_EXT || !velocities->jointVelocities)) return XR_ERROR_VALIDATION_FAILURE;

  const auto session = tracker->session.lock();
  const auto from = locate(*base, info->time);
  const bool bare = bare_hands();
  const bool active = (bare ? tracker->bare : tracker->holding) && session && session->state == XR_SESSION_STATE_FOCUSED && from.valid;
  if (auto* source = chained_out<XrHandTrackingDataSourceStateEXT>(out->next, XR_TYPE_HAND_TRACKING_DATA_SOURCE_STATE_EXT)) {
    source->isActive = active;
    source->dataSource = bare ? XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT : XR_HAND_TRACKING_DATA_SOURCE_CONTROLLER_EXT;
  }
  const auto state = rig_at(info->time).hands[std::size_t(tracker->hand)];
  const auto joints = bare_hand(state, tracker->hand);
  const auto to_base = inverse(from.pose);
  const auto seen = [&](XrVector3f point) { return compose(to_base, {{0, 0, 0, 1}, point}).position; };
  out->isActive = active;
  for (std::size_t i = 0; i < joints.size(); ++i)
    out->jointLocations[i] = active ? XrHandJointLocationEXT{kLocated, compose(to_base, joints[i].pose), joints[i].radius}
                                    : XrHandJointLocationEXT{0, kIdentity, 0};
  if (velocities)
    for (std::size_t i = 0; i < joints.size(); ++i)
      velocities->jointVelocities[i] = {active ? XR_SPACE_VELOCITY_LINEAR_VALID_BIT | XR_SPACE_VELOCITY_ANGULAR_VALID_BIT : XrSpaceVelocityFlags(0),
                                        active ? rotate(to_base.orientation, state.linear) : XrVector3f{},
                                        active ? rotate(to_base.orientation, state.angular) : XrVector3f{}};
  if (auto* aim = chained_out<XrHandTrackingAimStateFB>(out->next, XR_TYPE_HAND_TRACKING_AIM_STATE_FB)) {
    const float pressed = active ? pinch(state) : 0;
    aim->status = 0;
    if (active) aim->status = XR_HAND_TRACKING_AIM_COMPUTED_BIT_FB | XR_HAND_TRACKING_AIM_VALID_BIT_FB;
    if (pressed > 0.7f) aim->status |= XR_HAND_TRACKING_AIM_INDEX_PINCHING_BIT_FB;
    if (active && tracker->hand) aim->status |= XR_HAND_TRACKING_AIM_DOMINANT_HAND_BIT_FB;
    if (active && state.menu) aim->status |= XR_HAND_TRACKING_AIM_MENU_PRESSED_BIT_FB;
    aim->aimPose = active ? compose(to_base, state.aim) : kIdentity;
    aim->pinchStrengthIndex = pressed;
    aim->pinchStrengthMiddle = aim->pinchStrengthRing = aim->pinchStrengthLittle = 0;
  }
  if (auto* scale = chained_out<XrHandTrackingScaleFB>(out->next, XR_TYPE_HAND_TRACKING_SCALE_FB)) {
    scale->sensorOutput = 1;
    scale->currentOutput = scale->overrideHandScale ? scale->overrideValueInput : 1;
  }
  if (auto* capsules = chained_out<XrHandTrackingCapsulesStateFB>(out->next, XR_TYPE_HAND_TRACKING_CAPSULES_STATE_FB)) {
    static_assert(kBones == XR_HAND_TRACKING_CAPSULE_COUNT_FB);
    for (int i = 0; i < kBones; ++i) {
      const auto [joint, end] = hand_bones()[std::size_t(i)];
      capsules->capsules[i] = {{seen(joints[std::size_t(joint)].pose.position), seen(joints[std::size_t(end)].pose.position)},
                               joints[std::size_t(joint)].radius, XrHandJointEXT(joint)};
    }
  }
  return XR_SUCCESS;
}

// The space of the open hand is the runtime's to choose, and a headset takes that of Meta's older hands, which have their
// fingers along X. Meta's plug-in for Unity counts on it when it turns the joints into those hands' bones.
const XrPosef& meta_space(int hand) {
  constexpr float h = std::numbers::sqrt2_v<float> / 2;
  static constexpr XrPosef both[]{{{h, 0, -h, 0}, {}}, {{0, h, 0, h}, {}}};
  return both[hand != 0];
}

API get_mesh(XrHandTrackerEXT handle, XrHandTrackingMeshFB* out) {
  Lock lock(g_lock);
  const auto tracker = get<HandTracker>(handle);
  if (!tracker) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const auto& joints = open_hand(tracker->hand);
  const auto& mesh = hand_mesh(tracker->hand);
  const auto& space = meta_space(tracker->hand);
  out->jointCountOutput = std::uint32_t(joints.size());
  out->vertexCountOutput = std::uint32_t(mesh.vertices.size());
  out->indexCountOutput = std::uint32_t(mesh.indices.size());
  if (!out->jointCapacityInput && !out->vertexCapacityInput && !out->indexCapacityInput) return XR_SUCCESS;
  // Each list is asked for on its own: some games want the bones alone.
  if ((out->jointCapacityInput && out->jointCapacityInput < joints.size()) ||
      (out->vertexCapacityInput && out->vertexCapacityInput < mesh.vertices.size()) ||
      (out->indexCapacityInput && out->indexCapacityInput < mesh.indices.size()))
    return XR_ERROR_SIZE_INSUFFICIENT;
  if (out->jointCapacityInput)
    for (std::size_t i = 0; i < joints.size(); ++i) {
      if (out->jointBindPoses) out->jointBindPoses[i] = compose(space, joints[i].pose);
      if (out->jointRadii) out->jointRadii[i] = joints[i].radius;
      const int parent = joint_parent(int(i));
      if (out->jointParents) out->jointParents[i] = parent < 0 ? XR_HAND_JOINT_MAX_ENUM_EXT : XrHandJointEXT(parent);
    }
  if (out->vertexCapacityInput)
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
      const auto& v = mesh.vertices[i];
      if (out->vertexPositions) out->vertexPositions[i] = compose(space, {{0, 0, 0, 1}, v.position}).position;
      if (out->vertexNormals) out->vertexNormals[i] = rotate(space.orientation, v.normal);
      if (out->vertexUVs) out->vertexUVs[i] = v.uv;
      if (out->vertexBlendIndices) out->vertexBlendIndices[i] = {std::int16_t(v.joint), 0, 0, 0};
      if (out->vertexBlendWeights) out->vertexBlendWeights[i] = {1, 0, 0, 0};
    }
  if (out->indexCapacityInput && out->indices) std::ranges::copy(mesh.indices, out->indices);
  return XR_SUCCESS;
}

struct Function { std::string_view name; PFN_xrVoidFunction function; };
const Function kFunctions[]{
    {"xrCreateHandTrackerEXT", reinterpret_cast<PFN_xrVoidFunction>(create_tracker)},
    {"xrDestroyHandTrackerEXT", reinterpret_cast<PFN_xrVoidFunction>(destroy_tracker)},
    {"xrLocateHandJointsEXT", reinterpret_cast<PFN_xrVoidFunction>(locate_joints)},
    {"xrGetHandMeshFB", reinterpret_cast<PFN_xrVoidFunction>(get_mesh)},
};
}  // namespace

bool bare_hands() { return rig().get(Setting::bare_hands) > 0.5f; }

PFN_xrVoidFunction find_hand_function(std::string_view name) {
  for (const auto& entry : kFunctions)
    if (entry.name == name) return entry.function;
  return nullptr;
}
}  // namespace flat::phone
