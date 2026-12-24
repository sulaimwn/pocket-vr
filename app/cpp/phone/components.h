// SPDX-License-Identifier: GPL-3.0-or-later
// The inputs a virtual controller answers, by OpenXR component path.
#pragma once
#include "phone/rig.h"

#include <optional>
#include <string_view>

namespace flat::phone {
enum class Component {
  trigger, squeeze, stick, stick_x, stick_y, stick_click, stick_touch, primary, secondary, menu, thumbrest,
  grip_pose, aim_pose, palm_pose, haptic,
  pinch, ready, pinch_pose, poke_pose,  // of a bare hand
  absent  // a real input the phone's controllers never press
};
struct Input {
  int hand;  // 0 left, 1 right
  Component component;
};
// The input a binding path such as /user/hand/left/input/trigger/value names;
// none for a path that belongs to no hand (a treadmill, the head).
std::optional<Input> parse_input(std::string_view path);

struct Value {
  float x = 0, y = 0;  // a button's or an axis's in x
};
Value read(const HandState& hand, Component component);
}  // namespace flat::phone
