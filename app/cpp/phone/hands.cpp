// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/hands.h"

#include "phone/math.h"

namespace flat::phone {
namespace {
constexpr float kDegree = kPi / 180;
using Bend = std::array<float, 3>;  // degrees, for the three joints that bend

// A grown-up's right hand, palm down and fingers ahead, in metres from the wrist.
// The left one is its mirror image.
struct Finger {
  int first;                 // OpenXR's number of its first joint
  XrVector3f root, knuckle;  // where its bone in the palm begins and ends
  float spread;              // of the finger, towards the thumb
  std::array<float, 3> bones;
  std::array<float, 5> radii;
  Bend open, fist;
};
constexpr Finger kFingers[]{
    {XR_HAND_JOINT_INDEX_METACARPAL_EXT, {-0.018f, 0, -0.030f}, {-0.024f, 0.003f, -0.092f}, 0.07f, {0.039f, 0.024f, 0.021f},
     {0.012f, 0.0115f, 0.0090f, 0.0080f, 0.0070f}, {5, 6, 4}, {78, 95, 60}},
    {XR_HAND_JOINT_MIDDLE_METACARPAL_EXT, {-0.003f, 0.002f, -0.030f}, {-0.002f, 0.006f, -0.095f}, 0, {0.044f, 0.027f, 0.022f},
     {0.012f, 0.0115f, 0.0092f, 0.0082f, 0.0072f}, {9, 11, 7}, {80, 98, 62}},
    {XR_HAND_JOINT_RING_METACARPAL_EXT, {0.010f, 0.001f, -0.030f}, {0.018f, 0.003f, -0.088f}, -0.07f, {0.041f, 0.026f, 0.022f},
     {0.012f, 0.0110f, 0.0086f, 0.0077f, 0.0068f}, {11, 14, 9}, {82, 98, 62}},
    {XR_HAND_JOINT_LITTLE_METACARPAL_EXT, {0.020f, -0.002f, -0.030f}, {0.036f, -0.003f, -0.078f}, -0.17f, {0.032f, 0.019f, 0.020f},
     {0.012f, 0.0100f, 0.0077f, 0.0069f, 0.0061f}, {13, 16, 10}, {84, 95, 60}},
};
constexpr Bend kPointing{2, 3, 2};
// With these the pads of thumb and index finger meet.
constexpr Bend kIndexPinch{42.6f, 45.5f, 23};
struct ThumbShape { float yaw, pitch, roll; Bend bend; };
constexpr ThumbShape kThumbOpen{0.75f, -0.25f, 1.0f, {3, 6, 6}}, kThumbPinch{0.491f, -0.515f, 1.338f, {8.2f, 12.2f, 9.1f}};
constexpr XrVector3f kThumbRoot{-0.020f, -0.012f, -0.024f};
constexpr std::array<float, 3> kThumbBones{0.044f, 0.033f, 0.024f};
constexpr std::array<float, 4> kThumbRadii{0.0135f, 0.0115f, 0.0100f, 0.0085f};
// A resting hand is turned a little inwards.
constexpr float kInwards = 0.35f;

XrQuaternionf about_z(float angle) { return about({0, 0, 1}, angle); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
Bend mix(const Bend& a, const Bend& b, float t) { return {mix(a[0], b[0], t), mix(a[1], b[1], t), mix(a[2], b[2], t)}; }

// Three joints that bend, one after the other, and the tip.
void chain(Joints& out, int first, XrVector3f at, XrQuaternionf turn, const Bend& bend, const std::array<float, 3>& bones,
           const float* radii) {
  for (int i = 0; i < 4; ++i) {
    if (i < 3) turn = multiply(turn, about_x(-bend[i] * kDegree));
    out[first + i] = {{turn, at}, radii[i]};
    if (i < 3) at = at + rotate(turn, {0, 0, -bones[i]});
  }
}

struct Shape { float pinch = 0, fist = 0; bool pointing = false, thumb_up = false; };
// From the wrist.
Joints bent(const Shape& shape, int hand) {
  Joints out;
  out[XR_HAND_JOINT_WRIST_EXT].radius = 0.022f;
  for (const auto& finger : kFingers) {
    const bool index = finger.first == XR_HAND_JOINT_INDEX_METACARPAL_EXT;
    const auto bone = finger.knuckle - finger.root;
    out[finger.first] = {{facing(bone), finger.root}, finger.radii[0]};
    const auto bend = !index           ? mix(finger.open, finger.fist, std::max(shape.fist, shape.pointing ? 0.9f : 0.2f * shape.pinch))
                      : shape.pointing ? kPointing
                      : shape.thumb_up ? finger.fist
                                       : mix(finger.open, kIndexPinch, shape.pinch);
    chain(out, finger.first + 1, finger.knuckle, about_y(finger.spread), bend, finger.bones, finger.radii.data() + 1);
    if (finger.first == XR_HAND_JOINT_MIDDLE_METACARPAL_EXT)
      out[XR_HAND_JOINT_PALM_EXT] = {{facing(bone), finger.root + bone * 0.5f}, 0.020f};
  }
  const float t = shape.pointing ? 0.7f : shape.pinch;
  const auto turn = multiply(multiply(about_y(mix(kThumbOpen.yaw, kThumbPinch.yaw, t)), about_x(mix(kThumbOpen.pitch, kThumbPinch.pitch, t))),
                             about_z(mix(kThumbOpen.roll, kThumbPinch.roll, t)));
  chain(out, XR_HAND_JOINT_THUMB_METACARPAL_EXT, kThumbRoot, turn, mix(kThumbOpen.bend, kThumbPinch.bend, t), kThumbBones, kThumbRadii.data());
  if (hand == 0)
    for (auto& [pose, radius] : out) {
      pose.position.x *= -1;
      pose.orientation.y *= -1;
      pose.orientation.z *= -1;
    }
  return out;
}

// A capsule around each bone, which moves with the joint the bone begins at.
HandMesh around(const Joints& joints) {
  constexpr int kSides = 8;
  constexpr struct { float along, wide; } rings[]{{-0.7f, 0.7f}, {0, 1}, {0, 1}, {0.7f, 0.7f}};  // in radii, from either end
  HandMesh out;
  for (const auto& [joint, end] : hand_bones()) {
    const auto &a = joints[joint], &b = joints[end];
    const auto first = std::int16_t(out.vertices.size());
    const auto along = normalized(b.pose.position - a.pose.position);
    const auto side = rotate(a.pose.orientation, {1, 0, 0}), up = cross(side, along);
    const auto add = [&](XrVector3f position, XrVector3f normal, float u, float v) {
      out.vertices.push_back({position, normalized(normal), {u, v}, joint});
    };
    add(a.pose.position - along * a.radius, along * -1, 0.5f, 0);
    for (int r = 0; r < 4; ++r) {
      const auto& at = r < 2 ? a : b;
      for (int s = 0; s < kSides; ++s) {
        const float angle = 2 * kPi * float(s) / kSides;
        const auto out_of = side * std::cos(angle) + up * std::sin(angle);
        add(at.pose.position + (along * rings[r].along + out_of * rings[r].wide) * at.radius, along * rings[r].along + out_of * rings[r].wide,
            float(s) / kSides, float(r + 1) / 5);
      }
    }
    add(b.pose.position + along * b.radius, along, 0.5f, 1);
    const auto ring = [&](int r, int s) { return std::int16_t(first + 1 + r * kSides + s % kSides); };
    const auto face = [&](std::int16_t i, std::int16_t j, std::int16_t k) { out.indices.insert(out.indices.end(), {i, k, j}); };
    for (int s = 0; s < kSides; ++s) {
      face(first, ring(0, s + 1), ring(0, s));
      for (int r = 0; r < 3; ++r) {
        face(ring(r, s), ring(r, s + 1), ring(r + 1, s));
        face(ring(r, s + 1), ring(r + 1, s + 1), ring(r + 1, s));
      }
      face(ring(3, s), ring(3, s + 1), std::int16_t(first + 1 + 4 * kSides));
    }
  }
  return out;
}
}  // namespace

const std::array<Bone, kBones>& hand_bones() {
  static const auto all = [] {
    std::array<Bone, kBones> out;
    int n = 0;
    for (int joint = XR_HAND_JOINT_THUMB_METACARPAL_EXT; joint < XR_HAND_JOINT_COUNT_EXT; ++joint)
      if (joint != XR_HAND_JOINT_THUMB_TIP_EXT && joint != XR_HAND_JOINT_INDEX_TIP_EXT && joint != XR_HAND_JOINT_MIDDLE_TIP_EXT &&
          joint != XR_HAND_JOINT_RING_TIP_EXT && joint != XR_HAND_JOINT_LITTLE_TIP_EXT)
        out[n++] = {joint, joint + 1};
    return out;
  }();
  return all;
}

int joint_parent(int joint) {
  switch (joint) {
    case XR_HAND_JOINT_WRIST_EXT: return -1;
    case XR_HAND_JOINT_PALM_EXT:
    case XR_HAND_JOINT_THUMB_METACARPAL_EXT:
    case XR_HAND_JOINT_INDEX_METACARPAL_EXT:
    case XR_HAND_JOINT_MIDDLE_METACARPAL_EXT:
    case XR_HAND_JOINT_RING_METACARPAL_EXT:
    case XR_HAND_JOINT_LITTLE_METACARPAL_EXT: return XR_HAND_JOINT_WRIST_EXT;
    default: return joint - 1;
  }
}

const Joints& open_hand(int hand) {
  static const std::array<Joints, 2> both{bent({}, 0), bent({}, 1)};
  return both[hand != 0];
}
const HandMesh& hand_mesh(int hand) {
  static const std::array<HandMesh, 2> both{around(open_hand(0)), around(open_hand(1))};
  return both[hand != 0];
}

// A closed hand also pinches: some games take hold of things one way, some the other.
float pinch(const HandState& state) { return state.pointing || state.thumb_up ? 0 : std::max(state.trigger, state.squeeze); }

Joints bare_hand(const HandState& state, int hand) {
  // The stretched index finger ends where the hand is, looking where it points.
  static const std::array<XrVector3f, 2> tips{bent({0, 0, true}, 0)[XR_HAND_JOINT_INDEX_TIP_EXT].pose.position,
                                              bent({0, 0, true}, 1)[XR_HAND_JOINT_INDEX_TIP_EXT].pose.position};
  const auto turn = multiply(state.aim.orientation, about_z(hand ? -kInwards : kInwards));
  const XrPosef wrist{turn, state.aim.position - rotate(turn, tips[hand != 0])};
  auto out = bent({pinch(state), state.squeeze, state.pointing, state.thumb_up}, hand);
  for (auto& joint : out) joint.pose = compose(wrist, joint.pose);
  return out;
}
}  // namespace flat::phone
