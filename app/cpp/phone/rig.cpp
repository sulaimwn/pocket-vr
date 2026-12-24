// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/rig.h"

#include "phone/math.h"

namespace flat::phone {
namespace {
constexpr float kMaxPitch = 88 * kPi / 180;
// Where the hands rest, from the eyes, and the point ahead they aim at.
constexpr XrVector3f kRest[2]{{-0.20f, -0.22f, -0.42f}, {0.20f, -0.22f, -0.42f}};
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
// A slash: how far to either side of the look it goes, how long it takes, and until when the next one swings back.
constexpr float kSlashWide = 58 * kPi / 180, kSlashTime = 0.2f, kSlashAgain = 1.2f;
constexpr float kReady = 0.07f;    // seconds to raise a hand that strikes
constexpr float kPunchTime = 0.11f;
// The bow: fetching an arrow, going to the string, closing on it, drawing it (seconds), and how far the bow hand
// is and the string goes (metres).
constexpr float kFetch = 0.36f, kNock = 0.18f, kClose = 0.06f, kDraw = 0.4f, kShortDraw = 0.2f;
constexpr float kBowReach = 0.62f, kStringFrom = 0.08f, kStringTo = 0.5f;
constexpr float kMoveFollow = 0.02f, kStrikeVelocity = 0.012f, kWristFollow = 0.02f, kWristBack = 0.08f;

float blend(float dt, float time) { return 1 - std::exp(-dt / time); }
XrQuaternionf towards(XrQuaternionf a, XrQuaternionf b, float t) {
  if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
  return normalized(XrQuaternionf{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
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
  height_ = settings_[std::size_t(Setting::eye_height)];
  for (int i = 0; i < 2; ++i) {
    hands_[i].position = kRest[i];
    hands_[i].direction = normalized(XrVector3f{0, 0, -kFocus} - kRest[i]);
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

// --- Moves of a whole arm --------------------------------------------------------------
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
  // What an arm holds on to stays in its hand.
  if (!arm.settled || arm.pokes) arm.active = false;
  if (hand == 1) taps_.clear();
  acts_[hand] = act;
  return true;
}
void Rig::begin(Move move, int hand) {
  if (std::size_t(move) >= std::size_t(Move::count) || hand < 0 || hand > 1) return;
  std::lock_guard lock(mutex_);
  const auto holds_on = [&](int i) { return arms_[i].active && !arms_[i].pokes; };
  if (move == Move::block) {
    for (int i = 0; i < 2; ++i)
      if (!holds_on(i)) start(move, i, false);
    return;
  }
  if (!start(move, hand, false)) return;
  auto& act = acts_[hand];
  if (move == Move::bow && !start(move, 1 - hand, true)) act = {};
  if (move == Move::punch) act.ended = true;
  if (move == Move::slash) {
    if (since_slash_ > kSlashAgain) slashes_back_ = false;
    const float side = hand ? 1.f : -1.f, sense = slashes_back_ ? -1.f : 1.f;
    act.way = {-side * sense * std::sqrt(0.5f), -sense * std::sqrt(0.5f)};
  }
}
int Rig::end(Move move, float x, float y) {
  std::lock_guard lock(mutex_);
  int opens = 0;
  for (int i = 0; i < 2; ++i) {
    auto& act = acts_[i];
    if (act.step != Act::Step::ready || act.move != move || act.ended) continue;
    if (move == Move::block) {
      act = {};
      continue;
    }
    act.ended = true;
    const float far = std::hypot(x, y);
    if (move == Move::slash && std::isfinite(far) && far > 1e-3f) {
      // It is raised on another side: round the edge of the view, for in front of the player it would strike.
      const XrVector2f to{x / far, y / far}, between{-act.way.x - to.x, -act.way.y - to.y};
      const float size = std::hypot(between.x, between.y);
      act.by = size < 0.1f ? XrVector2f{0, 1} : XrVector2f{between.x / size, between.y / size};
      act.way = to;
      act.swiped = size < 1.9f;
      act.time = 0;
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
void Rig::drop() {
  std::lock_guard lock(mutex_);
  acts_ = {};
  for (auto& wrist : wrists_) wrist.wanted = kIdentity.orientation;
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
Rig::Pose Rig::perform(Act& act, int hand, float dt) {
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
        return {back, aimed(back), kDrawFollow, held, pulled};
      }
      const float lets_go = std::clamp(act.power * kSwingLasts, kShortSwing, kLongSwing), last = lets_go + std::min(act.power * kAfter, 0.35f);
      const float speeding = 2 * kSpeedUp / act.power;
      const float gone = act.time < speeding ? act.power * act.time * act.time / (2 * speeding) : kSpeedUp + act.power * (act.time - speeding);
      if (gone >= lets_go) act.opened = true;
      const Pose out{rotate(locked, act.from + act.along * std::min(gone, last)), rotate(locked, act.along), 0, act.opened ? 0 : held, act.opened ? 0 : pulled};
      if (act.time > speeding + (last - kSpeedUp) / act.power + kAfter) act.step = Act::Step::none;
      return out;
    }
    case Move::slash: {
      const auto at = [&](float angle) { return XrVector3f{act.way.x * std::sin(angle), act.way.y * std::sin(angle), -std::cos(angle)}; };
      const XrVector3f shoulder{side * 0.12f, -0.16f, -0.12f};
      const auto pose = [&](float angle, float follow) {
        return Pose{shoulder + at(angle) * 0.42f, at(angle * 1.15f), follow, -1, -1};
      };
      if (act.step == Act::Step::ready) {
        if (act.swiped && act.time < kReady)
          return {shoulder + XrVector3f{act.by.x * 0.3f, act.by.y * 0.3f, 0.1f}, normalized(XrVector3f{act.by.x, act.by.y, 0.15f}), kMoveFollow, -1, -1};
        if (act.ended && act.time >= (act.swiped ? 2 : 1) * kReady) {
          strike();
          since_slash_ = 0;
          slashes_back_ = !slashes_back_;
        }
        return pose(-kSlashWide, kMoveFollow);
      }
      auto out = pose(-kSlashWide * std::cos(kPi * std::min(1.f, act.time / kSlashTime)), 0);
      out.position = rotate(locked, out.position);
      out.direction = rotate(locked, out.direction);
      if (act.time >= kSlashTime + kAfter) act.step = Act::Step::none;
      return out;
    }
    case Move::punch: {
      if (act.step == Act::Step::ready) {
        if (act.time >= kReady) strike();
        return {{side * 0.2f, -0.2f, -0.12f}, {0, 0, -1}, kMoveFollow, fist, -1};
      }
      const float part = std::min(1.f, act.time / kPunchTime);
      const XrVector3f goal{side * 0.05f, -0.06f, -std::max(0.68f, settings_[std::size_t(Setting::reach)])};
      if (act.time >= kPunchTime + kAfter) act.step = Act::Step::none;
      return {rotate(locked, act.from + (goal - act.from) * (part * part)), rotate(locked, {0, 0, -1}), 0, fist, -1};
    }
    case Move::block:
      return {{side * 0.11f, -0.10f, -0.36f}, normalized(XrVector3f{-side * 0.45f, 1, -0.25f}), kMoveFollow, fist, -1};
    case Move::bow: {
      // Both hands on one line, which runs along the look: that is where an arrow goes.
      const bool fetches = settings_[std::size_t(Setting::takes_arrow)] > 0.5f;
      const float leads = act.second ? -side : side;  // the side of the hand that draws
      const XrVector3f ahead{0, 0, -1}, bow = XrVector3f{leads * 0.05f, -0.08f, 0} + ahead * kBowReach;
      const float nocked = (fetches ? kFetch : 0) + kNock, draws = nocked + kClose;
      if (act.step == Act::Step::strike) {
        if (act.time >= 0.3f) act.step = Act::Step::none;
        return act.second ? Pose{bow, ahead, kMoveFollow, fist, -1} : Pose{bow - ahead * act.power, ahead, kMoveFollow, 0, 0};
      }
      const float part = std::clamp((act.time - draws) / kDraw, 0.f, 1.f), drawn = kStringFrom + (kStringTo - kStringFrom) * part * part * (3 - 2 * part);
      const bool fetching = fetches && act.time < kFetch, closed = act.time >= nocked || (fetches && act.time >= kFetch - 0.12f);
      if (act.ended && act.time >= draws + kShortDraw) {
        strike();
        act.power = drawn;
      }
      if (act.second) return {bow, ahead, kMoveFollow, fist, -1};
      if (fetching) return {{side * 0.16f, 0.02f, 0.14f}, ahead, kMoveFollow, closed ? 1.f : -1.f, closed ? 1.f : -1.f};
      return {bow - ahead * drawn, ahead, kMoveFollow, closed ? 1.f : -1.f, closed ? 1.f : -1.f};
    }
    default: break;
  }
  act.step = Act::Step::none;
  return {kRest[hand], {0, 0, -1}, kReturn, -1, -1};
}

bool Rig::touched(int hand) {
  if (hand < 0 || hand > 1) return false;
  std::lock_guard lock(mutex_);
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
  acts_ = {};
  spent_ = {};
  wrists_ = {};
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
  height_ += (settings_[std::size_t(Setting::eye_height)] - height_) * (first ? 1 : blend(dt, 0.1f));

  const auto before = state_;
  state_.head = {multiply(about_y(yaw_), about_x(pitch_)), {feet_.x, height_, feet_.z}};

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
    auto position = kRest[i];
    auto direction = normalized(XrVector3f{0, 0, -kFocus} - position);
    float follow = kReturn;
    if (h.held || taps) {
      direction = taps ? ray(taps_.front().x, taps_.front().y) : ray(h.x, h.y);
      position = direction * (taps ? kTapReach : settings_[std::size_t(Setting::reach)]);
      follow = kFollow;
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
      direction = rotate(level, arm.along);
      follow = kReachFollow;
      if (arm.pokes && arm.rested > kPokeRest) arm.active = false;
    }
    if (swinging && !h.held && !taps && !arm.active) {
      // Down is down wherever the player looks.
      const auto level = inverse(state_.head.orientation);
      position = rotate(level, swing(i));
      direction = rotate(level, rotate(about_y(yaw_), normalized(XrVector3f{0, -0.4f, -1})));
      follow = kSwing;
    }
    // A move of the whole arm goes before all of these.
    const bool acts = acts_[i].step != Act::Step::none;
    Pose pose{};
    if (acts) {
      pose = perform(acts_[i], i, dt);
      position = pose.position;
      direction = pose.direction;
      follow = pose.follow;
    }
    const bool strikes = acts && follow <= 0;
    // A tap must point at its target before the trigger goes down.
    // A settled hand has nothing to catch up with but its pull: turning the head must not drag it.
    if (arm.active && !acts) {
      const auto turn = multiply(inverse(state_.head.orientation), before.head.orientation);
      h.position = rotate(turn, h.position);
      h.direction = rotate(turn, h.direction);
    }
    const float t = first || taps || strikes ? 1 : blend(dt, follow);
    h.position = h.position + (position - h.position) * t;
    h.direction = normalized(h.direction + (direction - h.direction) * t);

    auto& s = h.state;
    // The wrist turns the hand where it is, not about the point the controller aims from.
    auto& wrist = wrists_[i];
    const bool turned = std::abs(wrist.wanted.w) < 0.99999f;
    wrist.now = towards(wrist.now, wrist.wanted, blend(dt, turned ? kWristFollow : kWristBack));
    const XrPosef in_hand{kGripFromAim, kGripOffset};
    auto grip = compose({facing(h.direction), h.position}, in_hand);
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
    s.pointing = arm.active && arm.pokes;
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
