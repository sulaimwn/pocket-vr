// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/components.h"

#include <algorithm>
#include <cmath>

namespace flat::phone {
std::optional<Input> parse_input(std::string_view path) {
  Input out{};
  constexpr std::string_view left = "/user/hand/left/", right = "/user/hand/right/";
  if (path.starts_with(left)) path.remove_prefix(left.size());
  else if (path.starts_with(right)) path.remove_prefix(right.size()), out.hand = 1;
  else return std::nullopt;
  if (path.starts_with("output/")) {
    out.component = path.starts_with("output/haptic") ? Component::haptic : Component::absent;
    return out;
  }
  constexpr std::string_view input = "input/";
  if (!path.starts_with(input)) return std::nullopt;
  path.remove_prefix(input.size());
  const auto slash = path.find('/');
  const auto name = path.substr(0, slash);
  const auto part = slash == path.npos ? std::string_view() : path.substr(slash + 1);
  const bool pose = part.empty() || part == "pose";
  // Resting a finger on a button is pressing it here, except on the ones it
  // always rests on: those report touch only with a press too.
  const bool press = part.empty() || part == "click" || part == "value" || part == "touch" || part == "force";
  out.component = Component::absent;
  if (name == "grip") {
    if (pose) out.component = Component::grip_pose;
  } else if (name == "grip_surface" || name == "palm_ext") {
    if (pose) out.component = Component::palm_pose;
  } else if (name == "aim") {
    if (pose) out.component = Component::aim_pose;
  } else if (name == "poke_ext") {
    if (pose) out.component = Component::poke_pose;
  } else if (part == "ready_ext") {
    out.component = Component::ready;
  } else if (name == "pinch_ext" && pose) {
    out.component = Component::pinch_pose;
  } else if (name == "pinch_ext" || name == "aim_activate_ext") {
    if (press) out.component = Component::pinch;
  } else if (name == "trigger" || name == "select" || name == "pinch") {
    if (press) out.component = Component::trigger;
  } else if (name == "squeeze" || name == "grasp_ext") {
    if (press) out.component = Component::squeeze;
  } else if (name == "thumbstick" || name == "trackpad") {
    if (part.empty()) out.component = Component::stick;
    else if (part == "x") out.component = Component::stick_x;
    else if (part == "y") out.component = Component::stick_y;
    else if (part == "click" && name == "thumbstick") out.component = Component::stick_click;
    else if (part == "touch") out.component = Component::stick_touch;
  } else if (name == "x" || name == "a") {
    if (press) out.component = Component::primary;
  } else if (name == "y" || name == "b") {
    if (press) out.component = Component::secondary;
  } else if (name == "menu") {
    if (press) out.component = Component::menu;
  } else if (name == "thumbrest") {
    if (part.empty() || part == "touch") out.component = Component::thumbrest;
  }
  return out;
}

Value read(const HandState& hand, Component component) {
  const auto on = [](bool pressed) { return Value{pressed ? 1.f : 0.f, 0}; };
  switch (component) {
    case Component::trigger: return {hand.trigger, 0};
    case Component::squeeze: return {hand.squeeze, 0};
    case Component::stick: return {hand.stick.x, hand.stick.y};
    case Component::stick_x: return {hand.stick.x, 0};
    case Component::stick_y: return {hand.stick.y, 0};
    case Component::stick_click: return on(hand.stick_click);
    case Component::stick_touch: return on(hand.stick_click || std::hypot(hand.stick.x, hand.stick.y) > 0.01f);
    case Component::primary: return on(hand.primary);
    case Component::secondary: return on(hand.secondary);
    case Component::menu: return on(hand.menu);
    case Component::pinch: return {hand.pointing || hand.thumb_up ? 0 : std::max(hand.trigger, hand.squeeze), 0};
    case Component::ready: return on(true);
    // The thumb rests there while it presses nothing: a closed fist grips.
    case Component::thumbrest: return on(hand.squeeze > 0.5f && !hand.primary && !hand.secondary && !hand.thumb_up);
    default: return {};
  }
}
}  // namespace flat::phone
