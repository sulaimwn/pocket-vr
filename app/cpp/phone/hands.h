// SPDX-License-Identifier: GPL-3.0-or-later
// Bare hands, for games that take no controllers: a hand's bones, bent as what
// its controller does would bend them, and a plain mesh over them. No Android
// here, so it is tested on any host.
#pragma once
#include "phone/rig.h"

#include <array>
#include <cstdint>
#include <vector>

namespace flat::phone {
// OpenXR's joints: each looks (-Z) towards the finger's tip, with the back of the hand up (+Y).
struct Joint {
  XrPosef pose{{0, 0, 0, 1}, {}};
  float radius = 0;  // metres
};
using Joints = std::array<Joint, XR_HAND_JOINT_COUNT_EXT>;

// In the stage. The trigger brings thumb and index finger together, the grip closes
// the whole hand, and a hand that presses something stretches its index finger.
Joints bare_hand(const HandState& state, int hand);
// How firmly the thumb presses the index finger, 0 to 1.
float pinch(const HandState& state);

// The open hand, with its wrist where the space begins.
const Joints& open_hand(int hand);
int joint_parent(int joint);  // -1 for the wrist

struct Bone { int joint, end; };  // the joint it turns with, and the one it ends at
inline constexpr int kBones = 19;
const std::array<Bone, kBones>& hand_bones();

struct HandMesh {
  struct Vertex {
    XrVector3f position, normal;
    XrVector2f uv;
    int joint;  // it moves with this one
  };
  std::vector<Vertex> vertices;
  std::vector<std::int16_t> indices;
};
const HandMesh& hand_mesh(int hand);  // of the open hand
}  // namespace flat::phone
