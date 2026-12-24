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
// Arms that carry the player, as Gorilla Tag's published code has it: a hand is a ball, and while it touches, the player
// moves by the opposite of its way; when it leaves they fly on at 1.1 times the mean speed of 8 frames, 6.5 m/s at most.
// So a push is straight and even, and a hand that comes too fast throws them back. All from the eyes, in metres; the
// ground is 0.49 below them when the body lies on it (docs/controls.md).
constexpr XrVector3f kStand{0.25f, -0.70f, 0}, kPlanted{0, -0.40f, -0.92f};  // with nothing to do they stand on their hands
constexpr float kAboveGround = -0.42f, kComesDown = 5, kSetsDown = 1.3f;     // how quickly a hand goes there, and touches it
constexpr float kPushes = 6.3f, kFlat = 2.2f;                                // metres a second; below the second they walk
struct Stroke { float phase, y, z; };                                        // of a round: the push is its first part
constexpr Stroke kRun[]{{0, -0.62f, -0.60f}, {0.42f, -0.74f, 0.28f}, {0.565f, -0.50f, 0.15f}, {0.709f, -0.38f, -0.16f}, {0.856f, -0.44f, -0.47f}, {1, -0.62f, -0.60f}};
constexpr Stroke kWalk[]{{0, -0.70f, -0.30f}, {0.55f, -0.70f, 0.30f}, {0.70f, -0.54f, 0.15f}, {0.85f, -0.54f, -0.15f}, {1, -0.70f, -0.30f}};
constexpr float kRunRound = 2.17f, kWalkRound = 1.09f, kFastest = 6.4f, kRunsFrom = 0.286f, kEasesIn = 0.10f;
constexpr float kGentle = 2.5f;                                              // an arm that reaches in such a game
// An arm that reaches: where it starts from, how fast and how far it goes, how
// firmly it then presses, and the furthest a pull takes the hand (metres).
constexpr float kArmFrom = 0.3f, kArmSpeed = 4.5f, kPress = 0.03f, kArmSlack = 0.15f;
// The eyes, from the joint of the neck they turn about: who looks down moves them ahead. Games hang what the player
// wears from that joint (metres).
constexpr XrVector3f kNeck{0, 0.075f, -0.08f};
constexpr float kPokeRest = 0.09f;  // seconds a poking hand stays where it arrived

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
constexpr float kFetch = 0.36f, kNock = 0.18f, kClose = 0.06f, kDraw = 0.4f, kShortDraw = 0.2f, kLetsDown = 0.25f;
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
  if (left(acts_[hand], hand) <= 0) aside(hand);
  stretch(hand, x, y, false);
}
void Rig::poke(float x, float y) {
  std::lock_guard lock(mutex_);
  int hand = x < -0.15f ? 0 : 1;  // the nearer one, unless it holds something. From a wheel or a stick it comes for a moment
  const auto busy = [&](int i) {
    const auto& act = acts_[i];
    return (arms_[i].active && !arms_[i].pokes) || (act.step != Act::Step::none && (act.ended || (act.move != Move::wheel && act.move != Move::flight)));
  };
  if (busy(hand) || (closed(hand, false) && !busy(1 - hand) && !closed(1 - hand, false))) hand = 1 - hand;
  if (busy(hand)) return;
  aside(hand);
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
  if (by_arms()) {
    const auto level = about_y(yaw_);
    return in_view(rotate(level, own(kStand)), rotate(level, kPlanted), {0, 1, 0});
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
std::span<const Key> Rig::keys(const Act& act, int hand) const {
  if (act.move == Move::slash) return made_[hand];
  if (act.move == Move::leap || act.move == Move::launch || act.move == Move::spring) return {made_[hand].data(), std::size_t(act.planted && act.move != Move::launch ? 3 : 4)};
  return act.second ? movement(act.move).other : movement(act.move).lead;
}
void Rig::aside(int hand) {
  if (const auto& now = acts_[hand]; now.step == Act::Step::ready && !now.ended) under_[hand] = now;
  acts_[hand] = {};
}
float Rig::left(const Act& act, int hand) const {
  if (act.step == Act::Step::none || (!act.ended && !act.lets_down)) return 0;
  if (act.move == Move::fling) {
    if (act.opened || (!act.squeezed && !act.pulled)) return 0;
    const float power = act.power > 0 ? act.power : kThrow;
    return std::max(0.02f, (act.step == Act::Step::ready ? std::max(0.f, kDrawBack - act.time) : -act.time) + 2 * kSpeedUp / power + (std::clamp(power * kSwingLasts, kShortSwing, kLongSwing) - kSpeedUp) / power);
  }
  if (act.move == Move::bow) {
    if (act.lets_down) return std::max(0.02f, kLetsDown - act.waited);
    return act.step == Act::Step::ready ? std::max(0.02f, (settings_[std::size_t(Setting::takes_arrow)] > 0.5f ? kFetch : 0) + kNock + kClose + kShortDraw - act.time) : 0;
  }
  const auto all = keys(act, hand);
  float until = 0;
  for (std::size_t i = 0; i < all.size(); ++i) {
    const Key before = i ? all[i - 1] : Key{};
    if (all[i].time > act.time && (all[i].grip != before.grip || all[i].trigger != before.trigger || all[i].small != before.small)) until = all[i].time;
  }
  const auto& table = movement(act.move);
  return until <= 0 ? 0 : (until - act.time) / std::max(0.3f, act.pace) + (act.time <= table.waits ? std::max(0.f, table.least - act.waited) : 0) + 0.02f;
}
float Rig::busy(Move move, int hand) const {
  if (hand < 0 || hand > 1) return 0;
  std::lock_guard lock(mutex_);
  float out = left(acts_[hand], hand);
  if (std::size_t(move) >= std::size_t(Move::count)) return out;
  const auto& table = movement(move);
  const bool both = !table.other.empty() || move == Move::block || move == Move::bow || move == Move::wheel || move == Move::leap || move == Move::launch || move == Move::spring;
  if (table.lead.empty() && !table.other.empty()) out = 0;  // it is the other hand's alone
  if (table.lead.empty() && table.other.empty() && !table.head.empty()) return 0;
  return both ? std::max(out, left(acts_[1 - hand], 1 - hand)) : out;
}
bool Rig::goes(Move move) const {
  std::lock_guard lock(mutex_);
  for (int i = 0; i < 2; ++i) {
    const auto& act = acts_[i];
    if (act.step == Act::Step::none || act.move != move || !act.ended) continue;
    const auto all = keys(act, i);
    if (all.size() < 2 || all.back().space != Anchor::rest || act.time < all[all.size() - 2].time) return true;
  }
  if (move == Move::about_face) return std::abs(turning_) > 0.1f;
  return head_act_.active && head_act_.move == move && head_act_.ended;
}
float Rig::charges(Move move) const {
  if (std::size_t(move) >= std::size_t(Move::count)) return 0;
  if (move == Move::fling) return kFullThrow;
  if (move == Move::bow) return (get(Setting::takes_arrow) > 0.5f ? kFetch : 0) + kNock + kClose + kDraw;
  return movement(move).charge;
}
bool Rig::start(Move move, int hand, bool second) {
  if (left(acts_[hand], hand) > 0) return false;
  auto& arm = arms_[hand];
  Act act;
  act.step = Act::Step::ready;
  act.move = move;
  act.second = second;
  act.leader = second ? 1 - hand : hand;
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
  act.heading = yaw_;
  const auto low = rotate(state_.head.orientation, act.from);
  act.planted = std::abs(low.y - kStand.y) < 0.12f && std::hypot(low.x, low.z) < 0.40f;
  if (hand == 1) taps_.clear();
  acts_[hand] = act;
  return true;
}
int Rig::after(const Act& act, int hand) {
  const auto all = keys(act, hand);
  if (all.empty()) return 0;
  const auto last = all.back().grip;
  const bool opens = act.squeezed && (last == Hold::open || last == Hold::change), closes = !act.squeezed && (last == Hold::closed || last == Hold::change);
  // Held down still, the button would close the hand again on the same thing. What the hand takes anew it keeps.
  if (opens) spent_[hand].grip = pressed(hand ? Button::right_grip : Button::left_grip) > 0.5f;
  if (closes) spent_[hand].grip = false;
  return opens ? 1 << hand : closes ? 4 << hand : 0;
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
    case Move::leap:
    case Move::launch:
    case Move::spring:
      for (int i = 0; i < 2; ++i)
        if (!holds_on(i) && start(move, i, false) && move != Move::launch) acts_[i].ended = true;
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
    // The pin of a grenade stays where it is when the other hand's trigger is a gun's.
    const bool leaves = move == Move::grenade && closed(1 - hand, false);
    if (!table.other.empty() && !holds_on(1 - hand) && !leaves) start(move, 1 - hand, true);
    if (!table.head.empty()) {
      if (head_act_.active && !head_act_.ended && (head_act_.move != move || head_act_.side != (hand ? 1.f : -1.f))) head_under_ = head_act_;
      sway_.yaw = std::remainder(sway_.yaw, 360.f);
      head_act_ = {true, move, 0, 0, hand ? 1.f : -1.f, at_once};
    }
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
int Rig::end(Move move, float x, float y, int hand) {
  std::lock_guard lock(mutex_);
  // Two buttons may do the same with one hand each.
  const auto its = [&](const Act& act) { return act.move == move && (hand < 0 || act.leader == hand || move == Move::block || move == Move::wheel || move == Move::launch); };
  const auto leans = [&](const HeadAct& act) { return act.active && act.move == move && (hand < 0 || act.side == (hand ? 1.f : -1.f)); };
  if (move == Move::crouch) crouches_ = false;
  if (move == Move::lie) lies_ = false;
  if (move == Move::look_back && looks_back_) {
    turning_ += kPi;
    looks_back_ = false;
  }
  for (auto* act : {&head_act_, &head_under_})
    if (leans(*act)) act->ended = true;
  for (auto& under : under_)
    if (its(under)) under = {};
  int opens = 0;
  for (int i = 0; i < 2; ++i) {
    auto& act = acts_[i];
    if (act.step != Act::Step::ready || !its(act) || act.ended || act.lets_down) continue;
    if (move == Move::block || move == Move::wheel || move == Move::flight) {
      act = {};
      continue;
    }
    act.ended = true;
    if (move == Move::launch) continue;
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
void Rig::cancel(Move move, int hand) {
  if (move == Move::crouch || move == Move::lie || move == Move::look_back) {
    end(move, 0, 0);
    return;
  }
  std::lock_guard lock(mutex_);
  const auto its = [&](const Act& act) { return act.move == move && (hand < 0 || act.leader == hand || move == Move::block || move == Move::wheel || move == Move::launch); };
  for (auto& act : acts_)
    if (act.step == Act::Step::ready && its(act) && !act.ended) {
      // The hand itself holds the string: opened where it is, it would shoot.
      if (move == Move::bow && act.time >= kNock) {
        act.lets_down = true;
        act.power = std::max(act.far, kStringFrom);
        act.waited = 0;
      } else {
        act = {};
      }
    }
  for (auto& act : under_)
    if (its(act)) act = {};
  for (auto* act : {&head_act_, &head_under_})
    if (act->active && act->move == move && (hand < 0 || act->side == (hand ? 1.f : -1.f))) act->ended = true;
}
void Rig::drop() {
  std::lock_guard lock(mutex_);
  acts_ = under_ = {};
  head_act_ = head_under_ = {};
  sway_.yaw = std::remainder(sway_.yaw, 360.f);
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
  const auto level = about_y(act.step == Act::Step::strike ? act.heading : yaw_);
  const auto upright = [&] { return rotate(level, at + kNeck) - rotate(head, kNeck); };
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
      return {upright(), multiply(level, turns)};
    case Anchor::ground: {
      const auto there = state_.feet + rotate(about_y(yaw_), {at.x, at.y, -act.far});
      return {there - state_.head.position, multiply(about_y(yaw_), turns)};
    }
    case Anchor::partner: {
      // Where the other hand is; but if that one goes by this one, neither would ever stop.
      const bool follows = acts_[1 - hand].step != Act::Step::none && acts_[1 - hand].second;
      const auto partner = follows ? rest(1 - hand) : Spot{hands_[1 - hand].position, hands_[1 - hand].turned};
      const auto along = multiply(head, partner.turned);
      return {rotate(head, partner.at) + rotate(along, kGripOffset + at), multiply(along, turns)};
    }
    case Anchor::sights:
      // A long gun, which the other hand holds, too, comes to the shoulder.
      at = at + XrVector3f{0, -settings_[std::size_t(Setting::sights)] - 0.04f * hands_[hand].long_gun, 0.12f * hands_[hand].long_gun};
      [[fallthrough]];
    case Anchor::view: break;
  }
  const auto& view = act.step == Act::Step::strike ? act.view : head;
  return {rotate(view, at), multiply(view, turns)};
}
// The steeper the player looks up, the steeper they fly. From the ground at once; out of the air or a run the hands go
// ahead first.
std::span<const Key> Rig::push(const Act& act, int hand) {
  auto& out = made_[hand];
  const float up = std::clamp((act.move == Move::spring ? 82.f : 40.f + pitch_ * 180 / kPi), 30.f, 85.f), slope = degrees(up), steep = std::clamp((up - 40) / 40, 0.f, 1.f);
  const auto key = [](float time, XrVector3f at, bool even, bool passes, XrVector3f to = kPlanted) { return Key{.time = time, .at = at, .to = to, .space = Anchor::body, .passes = passes, .even = even}; };
  const bool planted = act.planted && act.move != Move::launch;
  const XrVector3f from = planted ? kStand : XrVector3f{0.21f, -0.40f - 0.05f * steep, -0.50f + 0.25f * steep};
  const float far = planted ? 0.86f - 0.09f * steep : 1.16f - 0.25f * steep;
  const auto to = from + XrVector3f{0, -std::sin(slope), std::cos(slope)} * far;
  int n = 0;
  const float ready = planted ? 0 : act.move == Move::launch ? movement(act.move).waits : 0.06f, done = ready + far / kPushes;
  if (!planted) out[n++] = key(ready, from, false, false);
  out[n++] = key(done, to, true, true);
  out[n++] = key(done + 0.12f, {0.30f, -0.40f, 0.10f}, false, true);
  out[n++] = key(done + 0.25f, {0.25f, 0.05f, -0.35f}, false, false, {0, 0, -1});
  return {out.data(), std::size_t(n)};
}
Rig::Pose Rig::follow(Act& act, int hand, float dt) {
  const auto& table = movement(act.move);
  const bool pushes = act.move == Move::leap || act.move == Move::launch || act.move == Move::spring;
  if (act.move == Move::slash) {  // the same swing whatever its way, which is the player's
    const float side = hand ? 1.f : -1.f;
    const XrVector3f way{side * act.way.x, act.way.y, 0};
    const auto key = [&](float time, float along, XrVector3f more, float points, XrVector3f also, bool passes) {
      return Key{.time = time, .at = kSlashAt + way * along + more, .to = way * points + also, .passes = passes};
    };
    made_[hand] = {key(kRaised, -0.40f, {0, 0.04f, 0.38f}, -0.75f, {0, 0.2f, 0.5f}, false), key(kRaised + 0.05f, -0.26f, {0, 0.02f, 0.18f}, -0.65f, {0, 0.1f, -0.75f}, true),
                      key(kRaised + 0.10f, 0, {}, 0, {0, 0, -1}, true), key(kRaised + 0.15f, 0.28f, {0, 0, 0.10f}, 0.7f, {0, 0, -0.7f}, true),
                      key(kRaised + 0.22f, 0.36f, {0, 0, 0.28f}, 0.95f, {0, 0, 0.2f}, false), Key{.time = kRaised + 0.46f, .at = {}, .space = Anchor::rest}};
  }
  if (pushes && (act.step == Act::Step::ready || act.time == 0)) push(act, hand);
  const auto keys = this->keys(act, hand);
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
    act.heading = yaw_;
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
  const auto here = [&]() -> Spot {
    if (i + 1 >= count) return at(count - 1);
    const auto a = at(i), b = at(i + 1);
    const float seconds = when(i + 1) - when(i), gone = act.time - when(i);
    if (!keys[std::size_t(i + 1)].even) return between(a, b, speed(i), speed(i + 1), seconds, gone);
    return {a.at + (b.at - a.at) * (gone / seconds), towards(a.turned, b.turned, gone / seconds)};
  }();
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
    return -1.f;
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
  // Who is ducked and strikes goes on from there. Of two sides to lean to, the later one counts.
  const bool instead = head_act_.active && head_act_.move == head_under_.move;
  for (auto* one : {&head_act_, &head_under_}) {
    auto& act = *one;
    if (!act.active) continue;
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
    auto at = head_at(table.head, act.time);
    at.side *= act.side;
    at.yaw *= act.side;
    at.roll *= act.side;
    if (table.head.back().time <= act.time && (table.waits < 0 || (act.ended && act.waited >= table.least))) {
      act = {};
      sway_.yaw = std::remainder(sway_.yaw, 360.f);  // once round is where it was
      at.yaw = 0;
    }
    if (one == &head_under_ && instead) continue;
    for (const auto what : {&HeadKey::side, &HeadKey::up, &HeadKey::back, &HeadKey::yaw, &HeadKey::pitch, &HeadKey::roll}) wanted.*what += at.*what;
  }
  if (!head_act_.active) head_act_ = std::exchange(head_under_, {});
  wanted.side += tilt_;
  for (const auto what : {&HeadKey::side, &HeadKey::up, &HeadKey::back, &HeadKey::yaw, &HeadKey::pitch, &HeadKey::roll})
    sway_.*what += (wanted.*what - sway_.*what) * blend(dt, kSway);
  return sway_;
}
Rig::Pose Rig::perform(Act& act, int hand, float dt) {
  if (const auto& table = movement(act.move); act.move == Move::slash || act.move == Move::leap || act.move == Move::launch || act.move == Move::spring || !table.lead.empty() || !table.other.empty())
    return follow(act, hand, dt);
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
      if (act.lets_down) {
        act.waited += dt;
        const float down = std::min(1.f, act.waited / kLetsDown);
        if (down >= 1) act.step = Act::Step::none;
        return act.second ? Pose{bow, facing(ahead), kMoveFollow, fist, -1} : Pose{bow - ahead * (act.power + (kStringFrom - act.power) * down), facing(ahead), kMoveFollow, 1, 1};
      }
      const float part = std::clamp((act.time - draws) / kDraw, 0.f, 1.f), drawn = kStringFrom + (kStringTo - kStringFrom) * part * part * (3 - 2 * part);
      act.far = drawn;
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
  if (!by_arms()) arm.length += kPress;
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
  head_act_ = head_under_ = {};
  sway_.yaw = std::remainder(sway_.yaw, 360.f);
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

  // A tap waits for a short strike to end, not for a button that is held. A wheel or a stick is let go for it.
  if (!taps_.empty() && acts_[1].step == Act::Step::ready && (acts_[1].move == Move::wheel || acts_[1].move == Move::flight)) aside(1);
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

  // Running: each hand in turn is put down ahead, drawn back along the ground and lifted forward again.
  const float pace = std::min(1.f, std::hypot(run.x, run.y)), fast = kFastest * pace;
  const bool running = pace > 0.15f, walks = fast < kFlat;
  if (running && ran_ == 0) stride_ = kRunsFrom;  // the hand that stands on the ground begins
  ran_ = running ? ran_ + dt : 0;
  if (running) stride_ = std::fmod(stride_ + dt * fast / (walks ? kWalkRound : kRunRound), 1.f);
  const auto stroke = [&](int hand) {
    const float phase = std::fmod(stride_ + 0.5f * hand, 1.f);
    const std::span<const Stroke> round = walks ? std::span<const Stroke>(kWalk) : std::span<const Stroke>(kRun);
    std::size_t i = 1;
    while (i + 1 < round.size() && round[i].phase <= phase) ++i;
    const auto &a = round[i - 1], &b = round[i];
    const float part = (phase - a.phase) / (b.phase - a.phase), y = a.y + (b.y - a.y) * part, z = a.z + (b.z - a.z) * part;
    const auto ahead = rotate(about_y(yaw_), XrVector3f{run.x / pace, 0, -run.y / pace}), side = rotate(about_y(yaw_), {hand ? 0.22f : -0.22f, 0, 0});
    return side + ahead * -z + XrVector3f{0, y, 0};
  };
  const bool jumps = by_arms() && pressed(Button::left_stick) > 0.5f;
  if (jumps && !leapt_)
    for (int i = 0; i < 2; ++i)
      if (!arms_[i].active && acts_[i].step == Act::Step::none && start(Move::spring, i, false)) acts_[i].ended = true;
  leapt_ = jumps;

  for (int i = 0; i < 2; ++i) {
    auto& h = hands_[i];
    // What the hand was holding still for goes on once it is free.
    if (acts_[i].step == Act::Step::none && under_[i].step != Act::Step::none && !arms_[i].active && (i == 0 || taps_.empty())) {
      const auto was = std::exchange(under_[i], {});
      start(was.move, i, was.second);
    }
    const auto holds_two = [&](const std::array<Act, 2>& acts) { return acts[1 - i].step != Act::Step::none && acts[1 - i].move == Move::two_hands; };
    h.long_gun += (float(holds_two(acts_) || holds_two(under_)) - h.long_gun) * blend(dt, 0.05f);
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
        arm.length = std::min(straight, arm.length + (by_arms() ? kGentle : kArmSpeed) * dt);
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
    const bool idle = !h.held && !taps && !arm.active && !swings;
    if (running && idle) {
      // Down is down wherever the player looks. Smoothed, a push would lose its speed: only the first moment is.
      const auto level = inverse(state_.head.orientation);
      position = rotate(level, stroke(i));
      turns_to = facing(rotate(level, rotate(about_y(yaw_), normalized(kPlanted))));
      follow = ran_ < kEasesIn ? 0.03f * (1 - ran_ / kEasesIn) : 0;
    }
    // A move of the whole arm goes before all of these.
    const bool acts = acts_[i].step != Act::Step::none;
    Pose pose{};
    if (acts) {
      pose = perform(acts_[i], i, dt);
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
    const float t = first || taps || strikes || follow <= 0 ? 1 : blend(dt, follow);
    if (by_arms() && idle && !running && !acts && !first) {
      // A hand is set down on the ground, not thrown: that would push the player off.
      const auto now = rotate(state_.head.orientation, h.position), way = rotate(state_.head.orientation, position) - now;
      const float far = length(way), most = (now.y > kAboveGround ? kComesDown : kSetsDown) * dt;
      h.position = far <= most ? position : h.position + (position - h.position) * (most / far);
    } else {
      h.position = h.position + (position - h.position) * t;
    }
    h.turned = towards(h.turned, turns_to, t);
    h.lower += (lower - h.lower) * t;

    auto& s = h.state;
    // The wrist turns the hand where it is, not about the point the controller aims from.
    auto& wrist = wrists_[i];
    const bool turned = std::abs(wrist.wanted.w) < 0.99999f;
    wrist.now = towards(wrist.now, wrist.wanted, blend(dt, turned ? kWristFollow : kWristBack));
    const XrPosef in_hand{kGripFromAim, kGripOffset};
    // What the player pointed at is hit; everything else is a little higher or lower for games that want it so.
    const bool aims = taps || arm.active;
    auto grip = compose({multiply(h.turned, about_x(degrees((aims ? 0 : settings_[std::size_t(Setting::hand_tilt)]) - h.lower))), h.position}, in_hand);
    if (!taps) grip.orientation = normalized(multiply(wrist.now, grip.orientation));
    s.grip = compose(state_.head, grip);
    s.aim = compose(s.grip, inverse(in_hand));
    const float pull = pressed(i ? Button::right_trigger : Button::left_trigger), close = pressed(i ? Button::right_grip : Button::left_grip);
    spent_[i].trigger = spent_[i].trigger && pull > 0.5f;
    spent_[i].grip = spent_[i].grip && close > 0.5f;
    s.trigger = acts && pose.trigger >= 0 ? pose.trigger : spent_[i].trigger ? 0 : pull;
    if (taps && taps_.front().pressed && !taps_.front().released) s.trigger = 1;
    // The hand closes where it arrives: what a game lets it hold must be in reach by then.
    s.squeeze = acts && pose.squeeze >= 0 ? pose.squeeze : arm.active && !(arm.pokes && close > 0.5f) ? float(arm.settled && !arm.pokes) : spent_[i].grip ? 0 : close;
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
