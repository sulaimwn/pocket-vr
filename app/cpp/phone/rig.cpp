// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/rig.h"

#include "phone/math.h"

#include <utility>

namespace flat::phone {
namespace {
constexpr float kMaxPitch = 88 * kPi / 180;
// Where the hands rest, from the eyes, for each Stance; x is to the hand's own side.
constexpr XrVector3f kRest{0.20f, -0.22f, -0.42f}, kGuard{0.13f, -0.20f, -0.30f}, kBlades{0.20f, -0.34f, -0.36f}, kGun{0.11f, -0.18f, -0.46f}, kFree{0.21f, -0.28f, -0.36f};
// Blades that strokes swing wait beside the way of what flies at the player: before the chest they would touch it.
constexpr XrVector3f kParked{1.18f, -0.45f, -0.35f};
constexpr float kFocus = 4;
// A Touch controller's handle leans back from where it points.
const XrQuaternionf kGripFromAim = about_x(60 * kPi / 180);
constexpr XrVector3f kGripOffset{0, -0.01f, 0.05f};
// How quickly a hand follows its finger, and velocities follow the hands.
constexpr float kReachFollow = 0.015f, kFollow = 0.035f, kReturn = 0.10f, kVelocity = 0.03f;
// A tap points, presses, lets go, then rests, each at least this long (nanoseconds).
constexpr std::int64_t kTapPoint = 100'000'000, kTapPress = 130'000'000, kTapRest = 150'000'000;
constexpr float kTapReach = 0.35f, kWalkSpeed = 1.4f, kRoomEnd = 2.2f;
// The running arms: strides a second, how far a hand is drawn back, how far
// below the eyes it presses and how high it swings forward (metres).
constexpr float kSteps = 2, kStride = 0.7f, kArm = 0.85f, kLift = 0.35f, kSwing = 0.012f;
// An arm that reaches: where it starts from, how fast and how far it goes, how
// firmly it then presses, and the furthest a pull takes the hand (metres).
constexpr float kArmFrom = 0.3f, kArmSpeed = 4.5f, kPress = 0.03f, kArmSlack = 0.15f;
// The eyes, from the joint of the neck they turn about: who looks down moves them ahead. Games hang what the player
// wears from that joint (metres).
constexpr XrVector3f kNeck{0, 0.075f, -0.08f};
constexpr float kPokeRest = 0.09f;  // seconds a poking hand stays where it arrived
// A jump: arms up, thrown down, then done (seconds).
constexpr float kJumpLift = 0.12f, kJumpDown = 0.22f, kJumpEnd = 0.34f;

// A throw: how long the hand is drawn back at least and until its full strength (seconds), its speed then (metres
// a second), how much higher than the look it goes, and how far the hand speeds up (metres).
// Some games take the hand's speed when it opens, others its mean of up to a quarter of a second: Unity's kit for
// VR does, times 1.5. So the hand rests before it swings, and goes the further the faster it is (seconds, metres).
constexpr float kDrawBack = 0.25f, kDrawFollow = 0.045f, kFullThrow = 0.7f, kThrow = 7, kThrowLift = 10 * kPi / 180;
constexpr float kSpeedUp = 0.15f, kSwingLasts = 0.17f, kShortSwing = 0.45f, kLongSwing = 1.4f;
constexpr float kAfter = 0.05f;    // seconds a hand goes on at that speed once it is open: a slow game still sees it
// A slash: when it is raised, at the middle and over (seconds), and until when the next one swings back.
constexpr float kRaised = 0.13f, kSlashAgain = 1.2f;
constexpr XrVector3f kSlashAt{0.05f, -0.10f, -0.55f};
// A blade that a stroke swings: degrees a second, how far it turns to either side of straight ahead, how long it goes
// round for something to hit (seconds), and how far the hand goes along (metres). Beat Saber wants 100 degrees before
// what it cuts and 60 after, and takes no more than 100 m/s for its tip.
constexpr float kSpin = 2880, kSwingWide = 120, kSpins = 0.45f, kSwingReach = 0.25f, kSwingDepth = 0.20f, kSwingAt = 0.05f;
// The bow: fetching an arrow, going to the string, closing on it, drawing it (seconds), and how far the bow hand
// is and the string goes (metres).
constexpr float kFetch = 0.36f, kNock = 0.18f, kClose = 0.06f, kDraw = 0.4f, kShortDraw = 0.2f;
constexpr float kBowReach = 0.62f, kStringFrom = 0.12f, kStringTo = 0.68f;
constexpr float kMoveFollow = 0.02f, kStrikeVelocity = 0.012f, kWristFollow = 0.02f, kWristBack = 0.08f;
// Someone who lies on the floor, and how quickly the player goes down, up, to a side and round.
constexpr float kLying = 0.3f, kPosture = 0.08f, kSway = 0.025f, kTurn = 0.05f;
constexpr float kStoopNear = 0.3f, kStoopFar = 0.7f;  // metres ahead: where someone who stoops reaches the floor
// A finger that holds a blade by its tip: how far ahead that is, where the hand is for it, and how much of the
// finger's way the hand goes along (metres).
constexpr float kBladeTip = 1.15f, kBladeGoes = 0.35f, kBladeFollow = 0.018f, kGunReach = 0.42f, kGunFollow = 0.006f;
constexpr XrVector3f kBladeHand{0.15f, -0.27f, -0.34f};
constexpr float kChargeLeast = 0.45f;  // of its full speed, for a stroke that was not held at all
// The steering wheel: where it is, its size (metres), how far it leans and how far it turns (degrees).
constexpr XrVector3f kWheel{0, -0.36f, -0.44f};
constexpr float kWheelRadius = 0.17f, kWheelLeans = 25, kWheelTurns = 110;
// A flight stick: its handle, how long it is below that (metres), and how far it tilts (degrees).
constexpr XrVector3f kStick{0.06f, -0.52f, -0.36f};
constexpr float kStickLong = 0.30f, kStickTilts = 45;
constexpr float degrees(float angle) { return angle * kPi / 180; }

float blend(float dt, float time) { return 1 - std::exp(-dt / time); }
XrQuaternionf towards(XrQuaternionf a, XrQuaternionf b, float t) {
  if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
  return normalized(XrQuaternionf{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

// A hand that points along `to` with its thumb's side towards `up`.
XrQuaternionf turned(XrVector3f to, XrVector3f up) {
  const auto level = facing(to);
  return multiply(level, about({0, 0, 1}, std::atan2(-dot(up, rotate(level, {1, 0, 0})), dot(up, rotate(level, {0, 1, 0})))));
}

// The rotation from a to b as an angular velocity over dt, in the stage.
XrVector3f angular_velocity(XrQuaternionf a, XrQuaternionf b, float dt) {
  auto d = multiply(b, inverse(a));
  if (d.w < 0) d = {-d.x, -d.y, -d.z, -d.w};
  const XrVector3f axis{d.x, d.y, d.z};
  const float sine = length(axis);
  if (sine < 1e-6f) return {};
  return axis * (2 * std::atan2(sine, d.w) / sine / dt);
}
}  // namespace

Rig::Rig() {
  settings_[std::size_t(Setting::vertical_fov)] = 75;
  settings_[std::size_t(Setting::eye_height)] = 1.6f;
  settings_[std::size_t(Setting::reach)] = 0.6f;
  settings_[std::size_t(Setting::left_stick)] = float(LeftStick::game);
  settings_[std::size_t(Setting::refresh_rate)] = 60;
  settings_[std::size_t(Setting::arm_length)] = 1.2f;
  settings_[std::size_t(Setting::headset)] = 2;
  settings_[std::size_t(Setting::throw_strength)] = 1;
  settings_[std::size_t(Setting::crouch_to)] = 0.6f;
  settings_[std::size_t(Setting::lean_by)] = 0.35f;
  settings_[std::size_t(Setting::focus)] = kFocus;
  settings_[std::size_t(Setting::sights)] = 0.09f;
  settings_[std::size_t(Setting::main_hand)] = 1;
  settings_[std::size_t(Setting::blade_up)] = 45;
  height_ = settings_[std::size_t(Setting::eye_height)];
  for (int i = 0; i < 2; ++i) {
    const auto at = rest(i);
    hands_[i].position = at.at;
    hands_[i].turned = at.turned;
  }
  advance(1);
}

void Rig::look(float yaw, float pitch) {
  std::lock_guard lock(mutex_);
  yaw_ = std::remainder(yaw_ + yaw, 2 * kPi);
  pitch_ = std::clamp(pitch_ + pitch, -kMaxPitch, kMaxPitch);
}
void Rig::button(Source source, Button button, float value) {
  if (std::size_t(source) >= std::size_t(Source::count) || std::size_t(button) >= std::size_t(Button::count)) return;
  std::lock_guard lock(mutex_);
  auto& held = buttons_[std::size_t(source)][std::size_t(button)];
  auto& press = presses_[std::size_t(source)][std::size_t(button)];
  value = std::clamp(value, 0.f, 1.f);
  if (value > 0.5f && held <= 0.5f) press = {true, false};
  if (value <= 0.5f && press.unread) {
    press.let_go = true;
    return;
  }
  press.let_go = false;
  held = value;
}
void Rig::buttons_read() {
  std::lock_guard lock(mutex_);
  if (!taps_.empty()) {
    auto& tap = taps_.front();
    if (tap.released) tap.release_read = true;
    else if (tap.pressed) tap.press_read = true;
  }
  for (std::size_t s = 0; s < buttons_.size(); ++s)
    for (std::size_t b = 0; b < buttons_[s].size(); ++b) {
      auto& press = presses_[s][b];
      if (press.let_go) buttons_[s][b] = 0;
      press = {};
    }
}
void Rig::stick(Source source, int hand, float x, float y) {
  if (std::size_t(source) >= std::size_t(Source::count) || hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  sticks_[std::size_t(source)][hand] = {std::clamp(x, -1.f, 1.f), std::clamp(y, -1.f, 1.f)};
}
void Rig::hold(int hand, float x, float y) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  auto& h = hands_[hand];
  h.held = true;
  h.x = std::clamp(x, -1.f, 1.f);
  h.y = std::clamp(y, -1.f, 1.f);
}
void Rig::release(int hand) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  hands_[hand].held = false;
}
void Rig::stretch(int hand, float x, float y, bool pokes) {
  const auto view = multiply(about_y(yaw_), about_x(pitch_));
  Arm arm;
  arm.active = true;
  arm.pokes = pokes;
  arm.length = kArmFrom;
  arm.view = view;
  arm.along = rotate(view, ray(std::clamp(x, -1.f, 1.f), std::clamp(y, -1.f, 1.f)));
  arms_[hand] = arm;
}
void Rig::reach(int hand, float x, float y) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  if (acts_[hand].move != Move::fling || !acts_[hand].ended) acts_[hand] = {};
  stretch(hand, x, y, false);
}
void Rig::poke(float x, float y) {
  std::lock_guard lock(mutex_);
  int hand = x < -0.15f ? 0 : 1;  // the nearer one, unless it holds on to something
  const auto busy = [&](int i) { return (arms_[i].active && !arms_[i].pokes) || acts_[i].step != Act::Step::none; };
  if (busy(hand)) hand = 1 - hand;
  if (busy(hand)) return;
  stretch(hand, x, y, true);
}
void Rig::pull(int hand, float across, float up) {
  if (hand < 0 || hand > 1 || !std::isfinite(across) || !std::isfinite(up)) return;
  std::lock_guard lock(mutex_);
  auto& arm = arms_[hand];
  if (!arm.active) return;
  arm.drag = arm.drag + rotate(arm.view, {across, up, 0});
  if (length(arm.drag) > 0.06f) arm.settled = true;  // pulling means it is where it should be
}
void Rig::let(int hand) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  arms_[hand].active = false;
}

// How a hand rests that has nothing to do.
Spot Rig::rest(int hand) const {
  const float side = hand ? 1.f : -1.f;
  const auto stance = Stance(int(settings_[std::size_t(Setting::stance)]));
  const bool main = hand == (settings_[std::size_t(Setting::main_hand)] > 0.5f ? 1 : 0);
  const auto own = [&](XrVector3f v) { return XrVector3f{side * v.x, v.y, v.z}; };
  if (const auto holds = FingerHolds(int(settings_[std::size_t(Setting::finger_holds)])); holds == FingerHolds::swing || holds == FingerHolds::spin) {
    const auto level = about_y(yaw_);
    const auto at = state_.feet + rotate(level, own(kParked) + XrVector3f{0, settings_[std::size_t(Setting::eye_height)], 0}) - state_.head.position;
    return in_view(at, rotate(level, normalized(own({0.08f, 0.22f, -1}))), {0, 1, 0});
  }
  if (stance == Stance::guard) return {own(kGuard), facing(own({-0.15f, 0.45f, -0.88f}))};
  if (stance == Stance::blades) return {own(kBlades)};
  const auto at = own(stance != Stance::gun ? kRest : main ? kGun : kFree);
  return {at, facing(XrVector3f{0, 0, -settings_[std::size_t(Setting::focus)]} - at)};
}

Spot Rig::in_view(XrVector3f from_eyes, XrVector3f points, XrVector3f up) const {
  const auto back = inverse(state_.head.orientation);
  return {rotate(back, from_eyes), turned(rotate(back, points), rotate(back, up))};
}
void Rig::stroke(int hand, float x, float y, float way_x, float way_y) {
  const float far = std::hypot(way_x, way_y);
  if (hand < 0 || hand > 1 || !std::isfinite(x + y + far) || far < 1e-4f) return;  // (no way at all is no stroke)
  std::lock_guard lock(mutex_);
  auto& swing = swings_[hand];
  // It begins behind the player, and from where it is if that is on the way.
  swing = {true, true, false, {std::clamp(x, -0.75f, 0.75f), std::clamp(y, 0.9f, 1.75f)}, {way_x / far, way_y / far}, -kSwingWide, 0};
}
void Rig::rest_blade(int hand) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  swings_[hand].held = false;
}

// --- Moves -----------------------------------------------------------------------------
bool Rig::closed(int hand, bool trigger) const {
  if (trigger) return pressed(hand ? Button::right_trigger : Button::left_trigger) > 0.5f && !spent_[hand].trigger;
  return pressed(hand ? Button::right_grip : Button::left_grip) > 0.5f && !spent_[hand].grip;
}
bool Rig::start(Move move, int hand, bool second) {
  if (const auto& now = acts_[hand]; now.step != Act::Step::none && now.move == Move::fling && now.ended && !now.opened && (now.squeezed || now.pulled)) return false;
  auto& arm = arms_[hand];
  Act act;
  act.step = Act::Step::ready;
  act.move = move;
  act.second = second;
  act.squeezed = arm.active ? arm.settled && !arm.pokes : closed(hand, false);
  act.pulled = closed(hand, true);
  // One that is still held waits for this one to end.
  if (const auto& now = acts_[hand]; now.step == Act::Step::ready && !now.ended && now.move != move) under_[hand] = now;
  const float down = -std::sin(std::min(pitch_, -0.01f)) / std::max(0.05f, std::cos(pitch_));
  act.far = std::clamp(state_.head.position.y / down, kStoopNear, kStoopFar);
  // What an arm holds on to stays in its hand.
  if (!arm.settled || arm.pokes) arm.active = false;
  act.from = hands_[hand].position;
  act.turned = hands_[hand].turned;
  if (hand == 1) taps_.clear();
  acts_[hand] = act;
  return true;
}
int Rig::after(const Act& act, int hand) {
  const auto& table = movement(act.move);
  const auto keys = act.second ? table.other : table.lead;
  if (keys.empty()) return 0;
  const auto last = keys.back().grip;
  const bool opens = act.squeezed && (last == Hold::open || last == Hold::change);
  // Held down still, the button would close the hand again on the same thing.
  if (opens) spent_[hand].grip = pressed(hand ? Button::right_grip : Button::left_grip) > 0.5f;
  return opens ? 1 << hand : !act.squeezed && (last == Hold::closed || last == Hold::change) ? 4 << hand : 0;
}
int Rig::begin(Move move, int hand) {
  if (std::size_t(move) >= std::size_t(Move::count) || hand < 0 || hand > 1) return 0;
  std::lock_guard lock(mutex_);
  const auto holds_on = [&](int i) { return arms_[i].active && !arms_[i].pokes; };
  switch (move) {
    case Move::crouch: crouches_ = true; return 0;
    case Move::lie: lies_ = true; return 0;
    case Move::about_face: turning_ -= kPi; return 0;
    case Move::look_back:
      if (!looks_back_) turning_ -= kPi;
      looks_back_ = true;
      return 0;
    case Move::block:
    case Move::wheel:
      for (int i = 0; i < 2; ++i)
        if (!holds_on(i)) start(move, i, false);
      return 0;
    case Move::flight:  // the throttle is the other hand's
      start(move, hand, false);
      return 0;
    default: break;
  }
  const auto& table = movement(move);
  if (!table.lead.empty() || !table.other.empty() || !table.head.empty()) {
    const bool at_once = table.waits < 0;
    int out = 0;
    if (!table.lead.empty() && !start(move, hand, false)) return 0;
    if (!table.other.empty() && !holds_on(1 - hand)) start(move, 1 - hand, true);
    if (!table.head.empty()) head_act_ = {true, move, 0, 0, hand ? 1.f : -1.f, at_once};
    for (int i = 0; i < 2 && at_once; ++i)
      if (acts_[i].step == Act::Step::ready && acts_[i].move == move && !acts_[i].ended) {
        acts_[i].ended = true;
        out |= after(acts_[i], i);
      }
    return out;
  }
  if (!start(move, hand, false)) return 0;
  auto& act = acts_[hand];
  if (move == Move::bow && !start(move, 1 - hand, true)) act = {};
  if (move == Move::slash) {
    if (since_slash_ > kSlashAgain) slashes_back_ = false;
    const float side = hand ? 1.f : -1.f, sense = slashes_back_ ? -1.f : 1.f;
    act.way = {-side * sense * std::sqrt(0.5f), -sense * std::sqrt(0.5f)};
  }
  return 0;
}
int Rig::end(Move move, float x, float y) {
  std::lock_guard lock(mutex_);
  if (move == Move::crouch) crouches_ = false;
  if (move == Move::lie) lies_ = false;
  if (move == Move::look_back && looks_back_) {
    turning_ += kPi;
    looks_back_ = false;
  }
  if (head_act_.active && head_act_.move == move) head_act_.ended = true;
  for (auto& under : under_)
    if (under.move == move) under = {};
  int opens = 0;
  for (int i = 0; i < 2; ++i) {
    auto& act = acts_[i];
    if (act.step != Act::Step::ready || act.move != move || act.ended) continue;
    if (move == Move::block || move == Move::wheel || move == Move::flight) {
      act = {};
      continue;
    }
    act.ended = true;
    if (const auto& table = movement(move); !table.lead.empty() || !table.other.empty()) {
      if (table.charge > 0)
        act.pace = (kChargeLeast + (1 - kChargeLeast) * std::min(1.f, act.held / table.charge)) * std::clamp(settings_[std::size_t(Setting::throw_strength)], 0.4f, 1.6f);
      opens |= after(act, i);
      continue;
    }
    const float far = std::hypot(x, y);
    if (move == Move::slash && std::isfinite(far) && far > 1e-3f) {
      const XrVector2f to{x / far, y / far};
      if (to.x * act.way.x + to.y * act.way.y < 0.97f) {  // it is raised on another side first
        act.time = 0;
        act.from = hands_[i].position;
        act.turned = hands_[i].turned;
      }
      act.way = to;
    }
    if (move == Move::fling || (move == Move::bow && !act.second)) {
      // What it took meanwhile flies, too. The presses until now are used up by it; a later one closes the hand again.
      auto& arm = arms_[i];
      act.squeezed |= closed(i, false) || (arm.active && arm.settled && !arm.pokes);
      arm.active = false;
      act.pulled |= closed(i, true);
      spent_[i] = {pressed(i ? Button::right_grip : Button::left_grip) > 0.5f, pressed(i ? Button::right_trigger : Button::left_trigger) > 0.5f};
      opens |= 1 << i;
    }
  }
  return opens;
}
void Rig::cancel(Move move) {
  if (move == Move::crouch || move == Move::lie || move == Move::look_back) {
    end(move, 0, 0);
    return;
  }
  std::lock_guard lock(mutex_);
  for (auto* acts : {&acts_, &under_})
    for (auto& act : *acts)
      if (act.step == Act::Step::ready && act.move == move && !act.ended) act = {};
  if (head_act_.active && head_act_.move == move) head_act_.ended = true;
}
void Rig::drop() {
  std::lock_guard lock(mutex_);
  acts_ = under_ = {};
  head_act_ = {};
  swings_ = {};
  guide_ = {};
  tilt_ = 0;
  for (auto& wrist : wrists_) wrist.wanted = kIdentity.orientation;
}
void Rig::guide(float x, float y) {
  if (!std::isfinite(x + y)) return;
  std::lock_guard lock(mutex_);
  guide_ = {std::clamp(x, -1.f, 1.f), std::clamp(y, -1.f, 1.f)};
}
void Rig::lean(float side) {
  if (!std::isfinite(side)) return;
  std::lock_guard lock(mutex_);
  tilt_ = std::clamp(side, -1.f, 1.f);
}
void Rig::turn(int hand, float x, float y, float z) {
  if (hand < 0 || hand > 1 || !std::isfinite(x + y + z)) return;
  std::lock_guard lock(mutex_);
  const XrVector3f axis{x, y, z};
  const float angle = length(axis);
  if (angle < 1e-6f) return;
  auto& wanted = wrists_[hand].wanted;
  wanted = normalized(multiply(about(axis * (1 / angle), angle), wanted));
}
void Rig::straighten(int hand) {
  if (hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  wrists_[hand].wanted = kIdentity.orientation;
}
Spot Rig::spot(const Key& key, const Act& act, int hand) const {
  const float side = hand ? 1.f : -1.f;
  const auto& head = state_.head.orientation;
  XrVector3f at{side * key.at.x, key.at.y, key.at.z}, to = normalized(XrVector3f{side * key.to.x, key.to.y, key.to.z});
  // What hangs on the player does not move with the eyes when these look down.
  const auto upright = [&] { return rotate(about_y(yaw_), at + kNeck) - rotate(head, kNeck); };
  auto turns = facing(to);
  // The thumb's side is square to where the hand points and to where its palm faces.
  if (length(key.palm) > 0.1f) turns = turned(to, cross(XrVector3f{-key.palm.x, -side * key.palm.y, -side * key.palm.z}, to));
  if (const auto way = act.move == Move::slash ? XrVector3f{act.way.x, act.way.y, 0} : [&] {
        const auto cuts = movement(act.move).cuts;
        return XrVector3f{side * cuts.x, cuts.y, cuts.z};
      }(); length(way) > 0.1f && key.space != Anchor::rest) {
    // The edge of a blade leads: it turns with the blade in the plane of the cut. The hand is so much below the blade.
    const auto blade = to;
    const float ahead = -blade.z, along = dot(blade, way), gone = std::atan2(along, ahead), up = degrees(settings_[std::size_t(Setting::blade_up)]);
    auto edge = way * std::cos(gone) + XrVector3f{0, 0, std::sin(gone)};
    edge = normalized(edge - blade * dot(edge, blade));
    turns = turned(blade * std::cos(up) + edge * std::sin(up), blade * std::sin(up) - edge * std::cos(up));
  }
  switch (key.space) {
    case Anchor::rest: {
      const auto own = rest(hand);
      return {rotate(head, own.at + rotate(own.turned, kGripOffset)), multiply(head, own.turned)};
    }
    case Anchor::body:
      return {upright(), multiply(about_y(yaw_), turns)};
    case Anchor::ground: {
      const auto there = state_.feet + rotate(about_y(yaw_), {at.x, at.y, -act.far});
      return {there - state_.head.position, multiply(about_y(yaw_), turns)};
    }
    case Anchor::partner: {
      const auto& partner = hands_[1 - hand];
      const auto along = multiply(head, partner.turned);
      return {rotate(head, partner.position) + rotate(along, kGripOffset + at), multiply(along, turns)};
    }
    case Anchor::sights:
      at.y -= settings_[std::size_t(Setting::sights)];
      // A long gun, which the other hand holds, too, comes to the shoulder.
      if (acts_[1 - hand].step != Act::Step::none && acts_[1 - hand].move == Move::two_hands) at = {at.x, at.y - 0.04f, -0.30f};
      [[fallthrough]];
    case Anchor::view: break;
  }
  const auto& view = act.step == Act::Step::strike ? act.view : head;
  return {rotate(view, at), multiply(view, turns)};
}
Rig::Pose Rig::follow(Act& act, int hand, float dt) {
  const auto& table = movement(act.move);
  if (act.move == Move::slash) {  // the same swing whatever its way, which is the player's
    const float side = hand ? 1.f : -1.f;
    const XrVector3f way{side * act.way.x, act.way.y, 0};
    const auto key = [&](float time, float along, XrVector3f more, float points, XrVector3f also, bool passes) {
      return Key{.time = time, .at = kSlashAt + way * along + more, .to = way * points + also, .passes = passes};
    };
    slashes_[hand] = {key(kRaised, -0.40f, {0, 0.04f, 0.38f}, -0.75f, {0, 0.2f, 0.5f}, false), key(kRaised + 0.05f, -0.26f, {0, 0.02f, 0.18f}, -0.65f, {0, 0.1f, -0.75f}, true),
                      key(kRaised + 0.10f, 0, {}, 0, {0, 0, -1}, true), key(kRaised + 0.15f, 0.28f, {0, 0, 0.10f}, 0.7f, {0, 0, -0.7f}, true),
                      key(kRaised + 0.22f, 0.36f, {0, 0, 0.28f}, 0.95f, {0, 0, 0.2f}, false), Key{.time = kRaised + 0.46f, .at = {}, .space = Anchor::rest}};
  }
  const auto keys = act.move == Move::slash ? std::span<const Key>(slashes_[hand]) : act.second ? table.other : table.lead;
  const int count = int(keys.size());
  const auto let_go = [&] { return act.ended && act.waited >= table.least; };
  if (!act.ended) act.held += dt;
  act.time += dt * (act.ended && act.time >= table.waits ? act.pace : 1);
  if (table.waits >= 0 && act.time >= table.waits && !let_go() && act.step == Act::Step::ready) {
    if (table.repeats >= 0) {
      act.time = table.repeats + std::fmod(act.time - table.waits, table.waits - table.repeats);
    } else {
      act.waited += act.time - table.waits;
      act.time = table.waits;
    }
  } else if (act.step == Act::Step::ready && act.ended && act.time >= table.waits && table.strikes) {
    act.step = Act::Step::strike;
    act.view = state_.head.orientation;
    if (act.move == Move::slash) {
      since_slash_ = 0;
      slashes_back_ = !slashes_back_;
    }
  }
  // Where it began, which went along with the view until now.
  const Spot start{rotate(state_.head.orientation, act.from + rotate(act.turned, kGripOffset)), multiply(state_.head.orientation, act.turned)};
  const auto at = [&](int i) { return i < 0 ? start : spot(keys[std::size_t(i)], act, hand); };
  const auto when = [&](int i) { return i < 0 ? 0.f : keys[std::size_t(i)].time; };
  const auto speed = [&](int i) -> Spot {
    if (i < 0 || !keys[std::size_t(i)].passes) return {{}, {0, 0, 0, 0}};
    const int next = std::min(i + 1, count - 1);
    const auto a = at(i - 1), b = at(next);
    const float each = 1 / (when(next) - when(i - 1));
    const auto here = at(i).turned;
    const auto near = [&](const XrQuaternionf& q) { return here.x * q.x + here.y * q.y + here.z * q.z + here.w * q.w < 0 ? -each : each; };
    const float from = near(a.turned), to = near(b.turned);
    return {(b.at - a.at) * each, {b.turned.x * to - a.turned.x * from, b.turned.y * to - a.turned.y * from, b.turned.z * to - a.turned.z * from, b.turned.w * to - a.turned.w * from}};
  };
  int i = -1;
  while (i + 1 < count && when(i + 1) <= act.time) ++i;
  const auto here = i + 1 >= count ? at(count - 1) : between(at(i), at(i + 1), speed(i), speed(i + 1), when(i + 1) - when(i), act.time - when(i));
  if (act.time >= when(count - 1) && (table.waits < 0 || let_go())) act.step = Act::Step::none;
  const bool bare = settings_[std::size_t(Setting::bare_hands)] > 0.5f;
  const auto held = [&](Hold hold, bool began) {
    switch (hold) {
      case Hold::began: return began ? 1.f : -1.f;
      case Hold::open: return 0.f;
      case Hold::closed: return 1.f;
      case Hold::change: return began ? 0.f : 1.f;
      case Hold::fist: return bare ? 1.f : -1.f;
      case Hold::buttons: break;
    }
    return -1.f;
  };
  // What will be another way at the end is as it was until then, whatever its button says already.
  const auto until = [&](Hold Key::* which, bool began) {
    for (const auto& key : keys)
      if (key.*which != Hold::began && key.*which != Hold::buttons) return began ? 1.f : 0.f;
    return began ? 1.f : -1.f;
  };
  // A fist is one before it is drawn back.
  const auto& now = keys[std::size_t(std::max(i, 0))];
  float grip = now.grip == Hold::began ? until(&Key::grip, act.squeezed) : held(now.grip, act.squeezed);
  float trigger = now.trigger == Hold::began ? until(&Key::trigger, act.pulled) : held(now.trigger, act.pulled);
  if (now.small != Hold::began) (settings_[std::size_t(Setting::small_by)] > 0.5f ? grip : trigger) = held(now.small, false);
  const auto back = inverse(state_.head.orientation);
  const auto turned = multiply(back, here.turned);
  return {rotate(back, here.at) - rotate(turned, kGripOffset), turned, 0, grip, trigger, table.fingers};
}
// Where the head is out of its place now: what a movement does with it, and a phone that is tilted.
HeadKey Rig::sway(float dt) {
  HeadKey wanted{};
  auto& act = head_act_;
  if (act.active) {
    const auto& table = movement(act.move);
    act.time += dt;
    if (table.waits >= 0 && act.time >= table.waits && !(act.ended && act.waited >= table.least)) {
      if (table.repeats >= 0) {
        act.time = table.repeats + std::fmod(act.time - table.waits, table.waits - table.repeats);
      } else {
        act.waited += act.time - table.waits;
        act.time = table.waits;
      }
    }
    wanted = head_at(table.head, act.time);
    wanted.side *= act.side;
    wanted.yaw *= act.side;
    wanted.roll *= act.side;
    if (table.head.back().time <= act.time && (table.waits < 0 || (act.ended && act.waited >= table.least))) {
      act.active = false;
      sway_.yaw = std::remainder(sway_.yaw, 360.f);  // once round is where it was
      wanted.yaw = 0;
    }
  }
  wanted.side += tilt_;
  for (const auto what : {&HeadKey::side, &HeadKey::up, &HeadKey::back, &HeadKey::yaw, &HeadKey::pitch, &HeadKey::roll})
    sway_.*what += (wanted.*what - sway_.*what) * blend(dt, kSway);
  return sway_;
}
Rig::Pose Rig::perform(Act& act, int hand, float dt) {
  if (const auto& table = movement(act.move); act.move == Move::slash || !table.lead.empty() || !table.other.empty()) return follow(act, hand, dt);
  const float side = hand ? 1.f : -1.f;
  const bool bare = settings_[std::size_t(Setting::bare_hands)] > 0.5f;
  const auto strike = [&] {
    act.step = Act::Step::strike;
    act.time = 0;
    act.view = state_.head.orientation;
    act.from = hands_[hand].position;
  };
  // A strike goes where the player looked when it began.
  const auto locked = multiply(inverse(state_.head.orientation), act.view);
  const float held = act.squeezed ? 1.f : -1.f, pulled = act.pulled ? 1.f : -1.f, fist = bare ? 1.f : -1.f;
  act.time += dt;
  switch (act.move) {
    case Move::fling: {
      const XrVector3f back{side * 0.22f, -0.02f, 0.35f};
      const auto aimed = [&](XrVector3f from) { return normalized(XrVector3f{0, 5 * std::tan(kThrowLift), -5} - from); };
      if (act.step == Act::Step::ready) {
        const float drawn = act.time;
        if (act.ended && drawn >= kDrawBack) {
          strike();
          act.along = aimed(act.from);
          act.power = kThrow * (0.5f + 0.5f * std::min(1.f, drawn / kFullThrow)) * settings_[std::size_t(Setting::throw_strength)];
        }
        return {back, facing(aimed(back)), kDrawFollow, held, pulled};
      }
      const float lets_go = std::clamp(act.power * kSwingLasts, kShortSwing, kLongSwing), last = lets_go + std::min(act.power * kAfter, 0.35f);
      const float speeding = 2 * kSpeedUp / act.power;
      const float gone = act.time < speeding ? act.power * act.time * act.time / (2 * speeding) : kSpeedUp + act.power * (act.time - speeding);
      if (gone >= lets_go) act.opened = true;
      const Pose out{rotate(locked, act.from + act.along * std::min(gone, last)), facing(rotate(locked, act.along)), 0, act.opened ? 0 : held, act.opened ? 0 : pulled};
      if (act.time > speeding + (last - kSpeedUp) / act.power + kAfter) act.step = Act::Step::none;
      return out;
    }
    case Move::block:
      return {{side * 0.10f, -0.10f, -0.32f}, facing({-side * 0.12f, 0.95f, -0.3f}), kMoveFollow, fist, -1};
    case Move::bow: {
      // Both hands on one line, which runs along the look: that is where an arrow goes.
      const bool fetches = settings_[std::size_t(Setting::takes_arrow)] > 0.5f;
      const float leads = act.second ? -side : side;  // the side of the hand that draws
      const XrVector3f ahead{0, 0, -1}, bow = XrVector3f{leads * 0.05f, -0.08f, 0} + ahead * kBowReach;
      const float nocked = (fetches ? kFetch : 0) + kNock, draws = nocked + kClose;
      if (act.step == Act::Step::strike) {
        if (act.time >= 0.3f) act.step = Act::Step::none;
        return act.second ? Pose{bow, facing(ahead), kMoveFollow, fist, -1} : Pose{bow - ahead * act.power, facing(ahead), kMoveFollow, 0, 0};
      }
      const float part = std::clamp((act.time - draws) / kDraw, 0.f, 1.f), drawn = kStringFrom + (kStringTo - kStringFrom) * part * part * (3 - 2 * part);
      const bool fetching = fetches && act.time < kFetch, closed = act.time >= nocked || (fetches && act.time >= kFetch - 0.12f);
      if (act.ended && act.time >= draws + kShortDraw) {
        strike();
        act.power = drawn;
      }
      if (act.second) return {bow, facing(ahead), kMoveFollow, fist, -1};
      if (fetching) return {{side * 0.16f, 0.02f, 0.14f}, facing(ahead), kMoveFollow, closed ? 1.f : -1.f, closed ? 1.f : -1.f};
      return {bow - ahead * drawn, facing(ahead), kMoveFollow, closed ? 1.f : -1.f, closed ? 1.f : -1.f};
    }
    case Move::wheel: {
      // Some games go by the line between the hands, others by how each of them is turned: they do both.
      const auto turns = multiply(about_x(degrees(-kWheelLeans)), about(XrVector3f{0, 0, 1}, degrees(-kWheelTurns) * guide_.x));
      const auto upright = multiply(inverse(state_.head.orientation), about_y(yaw_));
      return {rotate(upright, kWheel + rotate(turns, {side * kWheelRadius, 0, 0})), multiply(upright, turns), kMoveFollow, 1, -1};
    }
    case Move::flight: {
      // Some games go by where the handle is, others by how the hand is turned: it does both.
      const auto tilted = multiply(about_x(degrees(-kStickTilts) * guide_.y), about({0, 0, 1}, degrees(-kStickTilts) * guide_.x));
      const auto upright = multiply(inverse(state_.head.orientation), about_y(yaw_));
      const XrVector3f foot{side * kStick.x, kStick.y - kStickLong, kStick.z};
      return {rotate(upright, foot + rotate(tilted, {0, kStickLong, 0})), multiply(multiply(upright, tilted), about_x(degrees(17))), kMoveFollow, 1, -1};
    }
    default: break;
  }
  act.step = Act::Step::none;
  return {rest(hand).at, kIdentity.orientation, kReturn, -1, -1};
}

bool Rig::touched(int hand) {
  if (hand < 0 || hand > 1) return false;
  std::lock_guard lock(mutex_);
  if (auto& swing = swings_[hand]; swing.on) {
    // Its own blade felt something ahead of the player: it hit.
    if (std::abs(swing.shown) < 75) swing.hit = true;
    return false;
  }
  auto& arm = arms_[hand];
  if (!arm.active || arm.settled) return false;
  arm.settled = true;
  arm.length += kPress;
  return true;
}
void Rig::tap(float x, float y) {
  std::lock_guard lock(mutex_);
  if (taps_.size() < 4) taps_.push_back({std::clamp(x, -1.f, 1.f), std::clamp(y, -1.f, 1.f)});
}
void Rig::recenter() {
  std::lock_guard lock(mutex_);
  yaw_ = pitch_ = 0;
  feet_ = {};
}
void Rig::set(Setting setting, float value) {
  if (std::size_t(setting) >= std::size_t(Setting::count) || !std::isfinite(value)) return;
  switch (setting) {
    case Setting::vertical_fov: value = std::clamp(value, 40.f, 110.f); break;
    case Setting::eye_height: value = std::clamp(value, 0.3f, 2.5f); break;
    case Setting::reach: value = std::clamp(value, 0.2f, 1.2f); break;
    case Setting::arm_length: value = std::clamp(value, 0.3f, 1.5f); break;
    case Setting::refresh_rate: value = std::clamp(value, 30.f, 144.f); break;
    case Setting::throw_strength: value = std::clamp(value, 0.3f, 3.f); break;
    case Setting::crouch_to: value = std::clamp(value, 0.25f, 0.95f); break;
    case Setting::lean_by: value = std::clamp(value, 0.f, 0.8f); break;
    case Setting::focus: value = std::clamp(value, 1.f, 50.f); break;
    case Setting::stance: value = std::clamp(value, 0.f, float(Stance::gun)); break;
    case Setting::finger_holds: value = std::clamp(value, 0.f, float(FingerHolds::gun)); break;
    case Setting::hand_tilt: value = std::clamp(value, -80.f, 80.f); break;
    case Setting::sights: value = std::clamp(value, -0.1f, 0.25f); break;
    case Setting::blade_up: value = std::clamp(value, -30.f, 90.f); break;
    case Setting::beam_up: value = std::clamp(value, -60.f, 60.f); break;
    default: break;
  }
  std::lock_guard lock(mutex_);
  settings_[std::size_t(setting)] = value;
}
float Rig::get(Setting setting) const {
  std::lock_guard lock(mutex_);
  return settings_[std::size_t(setting)];
}
void Rig::set_aspect(float aspect) {
  if (!std::isfinite(aspect) || aspect <= 0) return;
  std::lock_guard lock(mutex_);
  aspect_ = std::clamp(aspect, 0.3f, 4.f);
}
XrFovf Rig::fov_locked() const {
  const float up = settings_[std::size_t(Setting::vertical_fov)] * kPi / 360;
  const float side = std::atan(std::tan(up) * aspect_);
  return {-side, side, up, -up};
}
XrFovf Rig::fov() const {
  std::lock_guard lock(mutex_);
  return fov_locked();
}
void Rig::release_all() {
  std::lock_guard lock(mutex_);
  buttons_ = {};
  presses_ = {};
  sticks_ = {};
  taps_.clear();
  for (auto& h : hands_) h.held = false;
  arms_ = {};
  acts_ = under_ = {};
  spent_ = {};
  wrists_ = {};
  head_act_ = {};
  swings_ = {};
  guide_ = {};
  tilt_ = 0;
  crouches_ = lies_ = looks_back_ = false;
}

XrVector3f Rig::ray(float x, float y) const {
  const auto f = fov_locked();
  return normalized(XrVector3f{x * std::tan(f.angleRight), y * std::tan(f.angleUp), -1});
}
float Rig::pressed(Button button) const {
  float out = 0;
  for (const auto& source : buttons_) out = std::max(out, source[std::size_t(button)]);
  return out;
}

RigState Rig::advance(std::int64_t now) {
  std::lock_guard lock(mutex_);
  const bool first = last_ == 0;
  if (!first && now <= last_) return state_;
  // A long gap (the game was away) is one ordinary step, never a leap.
  const float dt = first ? 1 / 60.f : std::min(float(double(now - last_) * 1e-9), 0.1f);
  last_ = now;

  std::array<XrVector2f, 2> sticks{};
  for (const auto& source : sticks_)
    for (int i = 0; i < 2; ++i)
      if (std::hypot(source[i].x, source[i].y) > std::hypot(sticks[i].x, sticks[i].y)) sticks[i] = source[i];
  const auto left_stick = LeftStick(int(settings_[std::size_t(Setting::left_stick)]));
  XrVector2f run{};
  if (left_stick == LeftStick::arms) {
    run = sticks[0];
    sticks[0] = {};
  }
  if (left_stick == LeftStick::walk) {
    feet_ = feet_ + rotate(about_y(yaw_), {sticks[0].x, 0, -sticks[0].y}) * (kWalkSpeed * dt);
    if (settings_[std::size_t(Setting::sees_room)] > 0.5f)  // games made for a room stop outside its walls (room.h)
      feet_ = {std::clamp(feet_.x, -kRoomEnd, kRoomEnd), 0, std::clamp(feet_.z, -kRoomEnd, kRoomEnd)};
    sticks[0] = {};
  }
  const float full = settings_[std::size_t(Setting::eye_height)];
  const float height = lies_ ? std::min(full, kLying) : crouches_ ? full * settings_[std::size_t(Setting::crouch_to)] : full;
  height_ += (height - height_) * (first ? 1 : blend(dt, kPosture));
  if (turning_ != 0) {
    const float step = std::abs(turning_) < 0.002f ? turning_ : turning_ * blend(dt, kTurn);
    yaw_ = std::remainder(yaw_ + step, 2 * kPi);
    turning_ -= step;
  }

  const auto before = state_;
  const auto sways = sway(dt);
  const auto looks = multiply(multiply(about_y(yaw_ + degrees(sways.yaw)), about_x(std::clamp(pitch_ + degrees(sways.pitch), -kMaxPitch, kMaxPitch))), about({0, 0, 1}, degrees(-sways.roll)));
  state_.head = {looks, rotate(looks, kNeck) - rotate(about_y(yaw_), kNeck) + XrVector3f{feet_.x, height_, feet_.z} + rotate(about_y(yaw_), {sways.side * settings_[std::size_t(Setting::lean_by)], sways.up, sways.back})};
  state_.head.position.y = std::max(state_.head.position.y, 0.15f);
  state_.feet = feet_;

  // A hand that holds on stays where it is while the player crouches, leans or looks up; only walking takes it along.
  const auto moved = first ? XrVector3f{} : (state_.head.position - state_.feet) - (before.head.position - before.feet);
  for (auto& arm : arms_)
    if (arm.active && arm.settled && !arm.pokes) arm.drag = arm.drag - moved;

  // A tap waits for a short strike to end, not for a button that is held.
  if (hands_[1].held || (acts_[1].step == Act::Step::ready && !acts_[1].ended)) taps_.clear();
  since_slash_ += dt;
  while (!taps_.empty() && taps_.front().release_read && now - taps_.front().released >= kTapRest) taps_.pop_front();
  const bool tapping = !taps_.empty() && acts_[1].step == Act::Step::none;
  if (tapping) {
    auto& tap = taps_.front();
    if (!tap.start) tap.start = now;
    if (!tap.pressed && now - tap.start >= kTapPoint) tap.pressed = now;
    else if (tap.pressed && !tap.released && tap.press_read && now - tap.pressed >= kTapPress) tap.released = now;
  }

  // Running: each hand in turn is put down ahead and drawn back along the
  // floor, then lifted forward again. A jump lifts both and throws them down.
  const float pace = std::min(1.f, std::hypot(run.x, run.y));
  const bool running = pace > 0.15f;
  stride_ = running ? std::fmod(stride_ + dt * kSteps * (0.5f + 0.5f * pace), 1.f) : 0;
  const bool leaps = left_stick == LeftStick::arms && pressed(Button::left_stick) > 0.5f;
  if (jump_ >= 0) jump_ += dt;
  if (jump_ >= kJumpEnd && !leaps) jump_ = -1;
  if (jump_ < 0 && leaps) jump_ = 0;
  const auto swing = [&](int hand) {
    const auto ahead = rotate(about_y(yaw_), running ? XrVector3f{run.x / pace, 0, -run.y / pace} : XrVector3f{0, 0, -1});
    const auto side = rotate(about_y(yaw_), {hand ? 0.22f : -0.22f, 0, 0});
    if (jump_ >= 0) {
      const float down = std::clamp((jump_ - kJumpLift) / (kJumpDown - kJumpLift), 0.f, 1.f);
      return side + ahead * (0.25f - 0.45f * down) + XrVector3f{0, -0.25f - (kArm - 0.05f) * down, 0};
    }
    const float phase = std::fmod(stride_ + 0.5f * hand, 1.f) * 2;
    if (phase < 1) return side + ahead * (kStride * (0.5f - phase)) + XrVector3f{0, -kArm, 0};
    const float back = phase - 1;
    return side + ahead * (kStride * (back - 0.5f)) + XrVector3f{0, kLift * std::sin(kPi * back) - kArm, 0};
  };
  const bool swinging = running || (jump_ >= 0 && jump_ < kJumpEnd);

  for (int i = 0; i < 2; ++i) {
    auto& h = hands_[i];
    const bool taps = i == 1 && tapping;
    auto [position, turns_to] = rest(i);
    float follow = kReturn, lower = 0;  // lower: degrees that the hand points below what it holds
    if (h.held || taps) {
      auto direction = taps ? ray(taps_.front().x, taps_.front().y) : ray(h.x, h.y);
      position = direction * (taps ? kTapReach : settings_[std::size_t(Setting::reach)]);
      follow = kFollow;
      const auto holds = FingerHolds(int(settings_[std::size_t(Setting::finger_holds)]));
      if (!taps && holds == FingerHolds::gun) {
        position = direction * kGunReach;
        follow = kGunFollow;
      }
      if (!taps && holds == FingerHolds::blade) {
        const auto tip = direction * (kBladeTip / -direction.z);
        position = XrVector3f{i ? kBladeHand.x : -kBladeHand.x, kBladeHand.y, kBladeHand.z} + XrVector3f{tip.x, tip.y, 0} * (kBladeGoes * -kBladeHand.z / kBladeTip);
        direction = normalized(tip - position);
        follow = kBladeFollow;
      }
      turns_to = facing(direction);
      lower = taps ? settings_[std::size_t(Setting::beam_up)] : holds == FingerHolds::blade ? settings_[std::size_t(Setting::blade_up)] : 0;
    }
    // A blade that strokes swing keeps to its place in the room, however the player leans and ducks.
    auto& turns = swings_[i];
    if (taps) turns = {};
    const bool swings = turns.on;
    if (swings) {
      const auto level = about_y(yaw_);
      turns.shown = turns.angle > 180 ? turns.angle - 360 : turns.angle;
      const float angle = degrees(turns.angle);
      const XrVector3f way{turns.way.x, turns.way.y, 0}, blade = way * std::sin(angle) - XrVector3f{0, 0, std::cos(angle)}, edge = way * std::cos(angle) + XrVector3f{0, 0, std::sin(angle)};
      const auto at = XrVector3f{turns.at.x, turns.at.y, kSwingAt} + way * (kSwingReach * std::sin(angle)) - XrVector3f{0, 0, kSwingDepth * std::cos(angle)};
      const float up = degrees(settings_[std::size_t(Setting::blade_up)]);
      const auto spot = in_view(state_.feet + rotate(level, at) - state_.head.position, rotate(level, blade * std::cos(up) + edge * std::sin(up)),
                                rotate(level, blade * std::sin(up) - edge * std::cos(up)));
      position = spot.at;
      turns_to = spot.turned;
      follow = 0;
      const float next = turns.angle + kSpin * dt;
      turns.time += dt;
      const bool goes_on = FingerHolds(int(settings_[std::size_t(Setting::finger_holds)])) == FingerHolds::spin && !turns.hit && (turns.held || turns.time < kSpins);
      if (turns.angle < kSwingWide && next >= kSwingWide && !goes_on) turns.angle = kSwingWide;  // it is seen there, and that was it
      else if (turns.angle == kSwingWide) turns.on = false;
      else turns.angle = next >= 360 - kSwingWide ? next - 360 : next;
    }

    auto& arm = arms_[i];
    if (arm.active) {
      const float straight = settings_[std::size_t(Setting::arm_length)];
      if (!arm.settled) {
        arm.length = std::min(straight, arm.length + kArmSpeed * dt);
        arm.settled = arm.length >= straight;
      } else {
        arm.rested += dt;
      }
      auto at = arm.along * arm.length + arm.drag;
      if (const float far = length(at); far > straight + kArmSlack) at = at * ((straight + kArmSlack) / far);
      // It stays in the room while the head turns.
      const auto level = inverse(state_.head.orientation);
      position = rotate(level, at);
      turns_to = facing(rotate(level, arm.along));
      follow = kReachFollow;
      if (arm.pokes && arm.rested > kPokeRest) arm.active = false;
    }
    if (swinging && !h.held && !taps && !arm.active) {
      // Down is down wherever the player looks.
      const auto level = inverse(state_.head.orientation);
      position = rotate(level, swing(i));
      turns_to = facing(rotate(level, rotate(about_y(yaw_), normalized(XrVector3f{0, -0.4f, -1}))));
      follow = kSwing;
    }
    // A move of the whole arm goes before all of these.
    const bool acts = acts_[i].step != Act::Step::none;
    Pose pose{};
    if (acts) {
      pose = perform(acts_[i], i, dt);
      if (acts_[i].step == Act::Step::none && under_[i].step != Act::Step::none) {
        const auto was = std::exchange(under_[i], {});
        start(was.move, i, was.second);
      }
      position = pose.position;
      turns_to = pose.turned;
      follow = pose.follow;
    }
    const bool strikes = (acts || swings) && follow <= 0;
    // A tap must point at its target before the trigger goes down.
    // A settled hand has nothing to catch up with but its pull: turning the head must not drag it.
    if (arm.active && !acts) {
      const auto turn = multiply(inverse(state_.head.orientation), before.head.orientation);
      h.position = rotate(turn, h.position);
      h.turned = multiply(turn, h.turned);
    }
    const float t = first || taps || strikes ? 1 : blend(dt, follow);
    h.position = h.position + (position - h.position) * t;
    h.turned = towards(h.turned, turns_to, t);

    auto& s = h.state;
    // The wrist turns the hand where it is, not about the point the controller aims from.
    auto& wrist = wrists_[i];
    const bool turned = std::abs(wrist.wanted.w) < 0.99999f;
    wrist.now = towards(wrist.now, wrist.wanted, blend(dt, turned ? kWristFollow : kWristBack));
    const XrPosef in_hand{kGripFromAim, kGripOffset};
    // What the player pointed at is hit; everything else is a little higher or lower for games that want it so.
    const bool aims = taps || arm.active;
    auto grip = compose({multiply(h.turned, about_x(degrees((aims ? 0 : settings_[std::size_t(Setting::hand_tilt)]) - lower))), h.position}, in_hand);
    if (!taps) grip.orientation = normalized(multiply(wrist.now, grip.orientation));
    s.grip = compose(state_.head, grip);
    s.aim = compose(s.grip, inverse(in_hand));
    const float pull = pressed(i ? Button::right_trigger : Button::left_trigger), close = pressed(i ? Button::right_grip : Button::left_grip);
    spent_[i].trigger = spent_[i].trigger && pull > 0.5f;
    spent_[i].grip = spent_[i].grip && close > 0.5f;
    s.trigger = acts && pose.trigger >= 0 ? pose.trigger : spent_[i].trigger ? 0 : pull;
    if (taps && taps_.front().pressed && !taps_.front().released) s.trigger = 1;
    // The hand closes where it arrives: what a game lets it hold must be in reach by then.
    s.squeeze = acts && pose.squeeze >= 0 ? pose.squeeze : arm.active ? float(arm.settled && !arm.pokes) : spent_[i].grip ? 0 : close;
    s.stick = sticks[i];
    s.primary = pressed(i ? Button::a : Button::x) > 0.5f;
    s.secondary = pressed(i ? Button::b : Button::y) > 0.5f;
    s.stick_click = pressed(i ? Button::right_stick : Button::left_stick) > 0.5f && (i || left_stick != LeftStick::arms);
    s.menu = i == 0 && pressed(Button::menu) > 0.5f;
    s.pointing = (arm.active && arm.pokes) || (acts && pose.fingers == Fingers::point);
    s.thumb_up = acts && pose.fingers == Fingers::thumb;
    if (first) continue;
    const float v = blend(dt, strikes ? kStrikeVelocity : kVelocity);
    const auto& old = before.hands[i];
    s.linear = old.linear + ((s.grip.position - old.grip.position) * (1 / dt) - old.linear) * v;
    s.angular = old.angular + (angular_velocity(old.grip.orientation, s.grip.orientation, dt) - old.angular) * v;
  }
  for (int i = 0; i < 2; ++i) state_.hands[i] = hands_[i].state;
  if (!first) {
    const float v = blend(dt, kVelocity);
    state_.linear = before.linear + ((state_.head.position - before.head.position) * (1 / dt) - before.linear) * v;
    state_.angular =
        before.angular + (angular_velocity(before.head.orientation, state_.head.orientation, dt) - before.angular) * v;
  }
  return state_;
}
}  // namespace flat::phone
