// SPDX-License-Identifier: GPL-3.0-or-later
// The headset and controllers a phone stands in for (src/phone/rig.h).
#include "phone/components.h"
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/paths.h"
#include "phone/rig.h"
#include "phone/room.h"

#include <doctest/doctest.h>

#include <deque>

using namespace flat::phone;

namespace {
constexpr std::int64_t kFrame = 16'666'667;
struct Clock {
  Rig& rig;
  std::int64_t now = kFrame;
  RigState run(int frames = 1) {
    RigState out;
    for (int i = 0; i < frames; ++i) out = rig.advance(now += kFrame);
    return out;
  }
};
XrVector3f forward(XrQuaternionf q) { return rotate(q, {0, 0, -1}); }
// How far `point` lies from the line that starts at the pose and runs along its -Z.
float distance_to_aim(const XrPosef& aim, XrVector3f point) {
  const auto to = point - aim.position, along = forward(aim.orientation);
  return length(to - along * dot(to, along));
}
}  // namespace

TEST_CASE("the phone's player starts standing at the centre, looking ahead, hands at rest") {
  Rig rig;
  Clock clock{rig};
  const auto s = clock.run(60);
  CHECK(s.head.position.y == doctest::Approx(1.6f));
  CHECK(forward(s.head.orientation).z == doctest::Approx(-1));
  CHECK(s.hands[0].aim.position.x < 0);
  CHECK(s.hands[1].aim.position.x > 0);
  for (const auto& hand : s.hands) {
    CHECK(length(hand.linear) < 1e-3f);
    // Both aim at the middle of the view.
    CHECK(distance_to_aim(hand.aim, {0, 1.6f, -4}) < 0.01f);
  }
}

TEST_CASE("looking turns the head and carries the hands with it, and never over the top") {
  Rig rig;
  Clock clock{rig};
  rig.look(-kPi / 2, 0);  // right
  auto s = clock.run(30);
  CHECK(forward(s.head.orientation).x == doctest::Approx(1).epsilon(0.01));
  CHECK(s.hands[1].aim.position.z > 0.1f);  // the right hand is now behind the start
  rig.look(0, 10);
  s = clock.run();
  CHECK(forward(s.head.orientation).y < 1);
  CHECK(forward(s.head.orientation).y > 0.99f);
  rig.recenter();
  s = clock.run();
  CHECK(forward(s.head.orientation).z == doctest::Approx(-1));
}

TEST_CASE("a hand held at a point of the screen reaches along the line of sight through it") {
  Rig rig;
  Clock clock{rig};
  rig.set_aspect(2);
  rig.set(Setting::reach, 0.8f);
  rig.hold(0, -0.5f, 0.5f);
  auto s = clock.run(60);
  const auto fov = rig.fov();
  const XrVector3f eye{0, 1.6f, 0};
  const auto hand = s.hands[0].aim.position - eye;
  CHECK(length(hand) == doctest::Approx(0.8f).epsilon(0.02));
  CHECK(hand.x / -hand.z == doctest::Approx(-0.5f * std::tan(fov.angleRight)).epsilon(0.02));
  CHECK(hand.y / -hand.z == doctest::Approx(0.5f * std::tan(fov.angleUp)).epsilon(0.02));
  // A moving finger gives the hand the speed a game throws with.
  rig.hold(0, 0.5f, 0.5f);
  s = clock.run(3);
  CHECK(s.hands[0].linear.x > 1);
  rig.release(0);
  s = clock.run(120);
  CHECK(s.hands[0].aim.position.y < 1.5f);
  CHECK(length(s.hands[0].linear) < 0.05f);
}

TEST_CASE("a tap points the right hand at its target, then pulls the trigger once") {
  Rig rig;
  Clock clock{rig};
  rig.set_aspect(2);
  rig.tap(0.5f, -0.5f);
  auto s = clock.run();
  CHECK(s.hands[1].trigger == 0);
  const auto fov = rig.fov();
  const XrVector3f target = XrVector3f{0, 1.6f, 0} +
                            XrVector3f{0.5f * std::tan(fov.angleRight), -0.5f * std::tan(fov.angleUp), -1} * 3;
  CHECK(distance_to_aim(s.hands[1].aim, target) < 0.01f);  // before it is pressed
  int presses = 0;
  bool down = false;
  for (int i = 0; i < 60; ++i) {
    s = clock.run();
    rig.buttons_read();
    const bool now = s.hands[1].trigger > 0.5f;
    if (now) CHECK(distance_to_aim(s.hands[1].aim, target) < 0.01f);
    presses += now && !down;
    down = now;
  }
  CHECK(presses == 1);
  CHECK_FALSE(down);
  CHECK(s.hands[0].trigger == 0);
}

TEST_CASE("taps reach a game whose frames take longer than they do, each once") {
  Rig rig;
  std::int64_t now = 1'000'000'000;
  rig.advance(now);
  rig.tap(0, 0);
  rig.tap(0.5f, 0);
  int presses = 0;
  bool down = false;
  for (int i = 0; i < 20; ++i) {
    const bool pressed = rig.advance(now += 250'000'000).hands[1].trigger > 0.5f;
    rig.buttons_read();
    presses += pressed && !down;
    down = pressed;
  }
  CHECK(presses == 2);
  CHECK_FALSE(down);
}

TEST_CASE("a press shorter than a frame lasts until the game has read it") {
  Rig rig;
  Clock clock{rig};
  rig.button(Source::gamepad, Button::a, 1);
  rig.button(Source::gamepad, Button::a, 0);
  CHECK(clock.run().hands[1].primary);
  CHECK(clock.run().hands[1].primary);  // asked again, not read by the game yet
  rig.buttons_read();
  CHECK_FALSE(clock.run().hands[1].primary);
  // Held, it stays; let go after being read, it ends at once.
  rig.button(Source::touch, Button::right_trigger, 1);
  CHECK(clock.run().hands[1].trigger == 1);
  rig.buttons_read();
  CHECK(clock.run().hands[1].trigger == 1);
  rig.button(Source::touch, Button::right_trigger, 0);
  CHECK(clock.run().hands[1].trigger == 0);
  // Two sources: either holds it.
  rig.button(Source::touch, Button::left_grip, 1);
  rig.button(Source::gamepad, Button::left_grip, 1);
  rig.buttons_read();
  rig.button(Source::touch, Button::left_grip, 0);
  CHECK(clock.run().hands[0].squeeze == 1);
  rig.release_all();
  CHECK(clock.run().hands[0].squeeze == 0);
}

TEST_CASE("walking moves the player where they look, in place of the left stick") {
  Rig rig;
  Clock clock{rig};
  rig.stick(Source::touch, 0, 0, 1);
  auto s = clock.run(60);
  CHECK(s.hands[0].stick.y == 1);
  CHECK(s.head.position.z == 0);
  rig.set(Setting::left_stick, float(LeftStick::walk));
  rig.look(kPi / 2, 0);  // left
  s = clock.run(60);
  CHECK(s.hands[0].stick.y == 0);
  CHECK(s.head.position.x < -1);
}

TEST_CASE("the left stick runs on the arms: a low hand always moves against the way ahead") {
  Rig rig;
  Clock clock{rig};
  rig.set(Setting::left_stick, float(LeftStick::arms));
  rig.look(-kPi / 2, -0.8f);  // facing right, looking down: down must stay down
  rig.stick(Source::touch, 0, 0, 1);
  auto before = clock.run(30);
  CHECK(before.hands[0].stick.y == 0);  // not for the game
  int pushes[2]{}, frames = 0;
  float drawn = 0;
  for (int i = 0; i < 120; ++i) {
    const auto s = clock.run();
    for (int h = 0; h < 2; ++h) {
      const auto now = s.hands[h].aim.position, old = before.hands[h].aim.position;
      if (now.y > 0.8f || old.y > 0.8f) continue;  // 0.8 m below the eyes: on the floor
      ++pushes[h];
      drawn += now.x - old.x;
    }
    ++frames;
    before = s;
  }
  CHECK(pushes[0] > frames / 4);
  CHECK(pushes[1] > frames / 4);
  CHECK(drawn < -2);  // drawn back, so the player goes right
  rig.stick(Source::touch, 0, 0, 0);
  CHECK(clock.run(60).hands[0].aim.position.y > 1);  // at rest again, looking down
}

TEST_CASE("a click of the left stick jumps: both hands go down fast, once") {
  Rig rig;
  Clock clock{rig};
  rig.set(Setting::left_stick, float(LeftStick::arms));
  clock.run(30);
  rig.button(Source::touch, Button::left_stick, 1);
  float fastest = 0, lowest = 2;
  for (int i = 0; i < 30; ++i) {
    const auto s = clock.run();
    rig.buttons_read();
    rig.button(Source::touch, Button::left_stick, 0);
    CHECK_FALSE(s.hands[0].stick_click);
    fastest = std::min(fastest, std::max(s.hands[0].linear.y, s.hands[1].linear.y));
    lowest = std::min(lowest, std::max(s.hands[0].aim.position.y, s.hands[1].aim.position.y));
  }
  CHECK(fastest < -3);
  CHECK(lowest < 0.75f);
  CHECK(clock.run(60).hands[0].aim.position.y > 1.2f);
}

TEST_CASE("the view has the screen's proportions, and settings stay within reason") {
  Rig rig;
  rig.set_aspect(2.1f);
  const auto fov = rig.fov();
  CHECK(std::tan(fov.angleRight) / std::tan(fov.angleUp) == doctest::Approx(2.1f));
  CHECK(fov.angleLeft == -fov.angleRight);
  rig.set(Setting::vertical_fov, 1000);
  CHECK(rig.get(Setting::vertical_fov) == 110);
  rig.set(Setting::refresh_rate, 0);
  CHECK(rig.get(Setting::refresh_rate) == 30);
}

TEST_CASE("a long gap between frames is one step, not a leap") {
  Rig rig;
  rig.stick(Source::touch, 0, 0, 1);
  rig.set(Setting::left_stick, float(LeftStick::walk));
  auto s = rig.advance(kFrame);
  s = rig.advance(kFrame + 3'600'000'000'000);  // an hour in a pocket
  CHECK(std::abs(s.head.position.z) < 0.2f);
}

TEST_CASE("binding paths name the inputs of a Touch controller, and of others by likeness") {
  const auto is = [](std::string_view path, int hand, Component component) {
    const auto input = parse_input(path);
    return input && input->hand == hand && input->component == component;
  };
  CHECK(is("/user/hand/left/input/trigger/value", 0, Component::trigger));
  CHECK(is("/user/hand/right/input/squeeze/value", 1, Component::squeeze));
  CHECK(is("/user/hand/right/input/a/click", 1, Component::primary));
  CHECK(is("/user/hand/left/input/y/touch", 0, Component::secondary));
  CHECK(is("/user/hand/left/input/thumbstick", 0, Component::stick));
  CHECK(is("/user/hand/left/input/thumbstick/y", 0, Component::stick_y));
  CHECK(is("/user/hand/right/input/thumbstick/click", 1, Component::stick_click));
  CHECK(is("/user/hand/right/input/thumbstick/touch", 1, Component::stick_touch));
  CHECK(is("/user/hand/left/input/grip/pose", 0, Component::grip_pose));
  CHECK(is("/user/hand/right/input/aim/pose", 1, Component::aim_pose));
  CHECK(is("/user/hand/right/output/haptic", 1, Component::haptic));
  CHECK(is("/user/hand/right/input/select/click", 1, Component::trigger));  // the simple controller
  CHECK(is("/user/hand/left/input/shoulder/click", 0, Component::absent));
  CHECK_FALSE(parse_input("/user/head/input/system/click"));
  CHECK_FALSE(parse_input("/user/gamepad/input/a/click"));
}

TEST_CASE("an arm reaches along the line of sight and stops where the game feels it") {
  Rig rig;
  Clock clock{rig};
  clock.run(60);
  rig.reach(1, 0, 0);
  const auto s = clock.run(7);  // on its way
  const float z = s.hands[1].aim.position.z;
  CHECK(z < -0.5f);
  CHECK(z > -1.1f);
  CHECK(rig.touched(1));
  CHECK_FALSE(rig.touched(1));  // once
  CHECK_FALSE(rig.touched(0));
  const auto held = clock.run(30).hands[1].aim.position;
  CHECK(held.z > -1.1f);
  CHECK(length(held - clock.run(30).hands[1].aim.position) < 1e-3f);

  // Looking about leaves it where it is.
  for (int i = 0; i < 30; ++i) {
    rig.look(0.03f, -0.01f);
    CHECK(length(clock.run().hands[1].aim.position - held) < 5e-3f);
  }
  // Pulled down in the view it began in, whatever is looked at now.
  rig.pull(1, 0, -0.5f);
  CHECK(clock.run(30).hands[1].aim.position.y == doctest::Approx(held.y - 0.5f).epsilon(0.02));
  rig.let(1);
  CHECK(length(clock.run(90).hands[1].aim.position - held) > 0.3f);  // back at the player's side
}

TEST_CASE("an arm that meets nothing stops when it is straight, and pulls from the floor ahead") {
  Rig rig;
  Clock clock{rig};
  rig.look(0, -45 * kPi / 180);
  clock.run(60);
  rig.reach(0, 0, 0);
  const auto s = clock.run(60);
  CHECK(length(s.hands[0].aim.position - s.head.position) == doctest::Approx(1.2f).epsilon(0.02));
  CHECK_FALSE(rig.touched(0));
  rig.pull(0, 0, -0.4f);  // looking down, dragging down draws the hand to the player
  CHECK(clock.run(30).hands[0].aim.position.z > s.hands[0].aim.position.z + 0.2f);
  rig.release_all();
  CHECK(length(clock.run(90).hands[0].aim.position - s.head.position) < 0.7f);
}

TEST_CASE("a hand closes only where it arrives, and a poke comes back by itself, open") {
  Rig rig;
  Clock clock{rig};
  clock.run(60);
  rig.button(Source::touch, Button::left_grip, 1);
  rig.reach(0, 0, 0);
  CHECK(clock.run(3).hands[0].squeeze == 0);
  CHECK(clock.run(40).hands[0].squeeze == 1);
  rig.poke(-0.5f, 0);  // the left hand holds on: the right one goes
  bool out = false, closed = false;
  for (int i = 0; i < 40; ++i) {
    const auto s = clock.run();
    out |= length(s.hands[1].aim.position - s.head.position) > 1.1f;
    closed |= s.hands[1].squeeze > 0;
    CHECK(s.hands[0].squeeze == 1);
  }
  CHECK(out);
  CHECK_FALSE(closed);
  const auto s = clock.run(60);
  CHECK(length(s.hands[1].aim.position - s.head.position) < 0.7f);
  rig.let(0);
  rig.button(Source::touch, Button::left_grip, 0);
  rig.buttons_read();
  CHECK(clock.run(2).hands[0].squeeze == 0);
}

namespace {
// A throw as games see it: what the hand did when it opened, and how fast it was by their different measures.
struct Throw {
  bool opened = false;
  XrVector3f told{}, frame{}, mean{};  // by the runtime; since the last frame; over a quarter of a second, as Unity's kit does
  XrVector3f place{};                  // of the hand, from the head
};
Throw throw_seen(Rig& rig, std::int64_t& now, float rate, int hand, Component by = Component::squeeze) {
  Throw out;
  std::deque<XrVector3f> places;
  for (int i = 0; i < int(rate * 1.2f); ++i) {
    const auto s = rig.advance(now += std::int64_t(1e9 / rate));
    rig.buttons_read();
    const auto& h = s.hands[std::size_t(hand)];
    places.push_front(h.grip.position);
    const bool open = (by == Component::squeeze ? h.squeeze : h.trigger) == 0;
    if (open && !out.opened) {
      const auto frames = std::size_t(std::lround(rate / 4));  // before the first of them it was at rest
      out = {true, h.linear, (places[0] - places[1]) * rate, (places[0] - places[std::min(frames, places.size() - 1)]) * (rate / float(frames)),
             h.grip.position - s.head.position};
    }
    CHECK(open == out.opened);  // it stays open
  }
  return out;
}
}  // namespace

TEST_CASE("a throw draws the hand back, then lets go at full speed where the player looks") {
  for (const float rate : {30.f, 60.f, 72.f, 90.f, 120.f}) {
    CAPTURE(rate);
    Rig rig;
    std::int64_t now = 1;
    const auto run = [&] { return rig.advance(now += std::int64_t(1e9 / rate)); };
    rig.look(kPi / 2, 0);  // left: -X is ahead
    for (int i = 0; i < 60; ++i) run();
    rig.button(Source::touch, Button::right_grip, 1);  // it holds something
    run();
    rig.buttons_read();
    rig.begin(Move::fling, 1);
    RigState s;
    for (int i = 0; i < int(rate); ++i) {
      s = run();
      CHECK(s.hands[1].squeeze == 1);
    }
    CHECK(s.hands[1].grip.position.x > 0.2f);  // behind the eyes
    CHECK(length(s.hands[1].linear) < 0.05f);
    CHECK(rig.end(Move::fling, 0, 0) == 2);
    rig.button(Source::touch, Button::right_grip, 0);  // the controls let go at once, the hand when it should
    const auto seen = throw_seen(rig, now, rate, 1);
    REQUIRE(seen.opened);
    CHECK(length(seen.frame) > 6);
    CHECK(length(seen.told) > 5);
    CHECK(length(seen.mean) * 1.5f > 5.5f);
    CHECK(length(seen.mean) * 1.5f < 9);
    for (const auto& way : {seen.told, seen.frame, seen.mean}) {
      CHECK(dot(normalized(way), {-1, 0, 0}) > 0.96f);
      CHECK(way.y > 0);
      CHECK(std::abs(way.z) < 0.6f);
    }
    CHECK(seen.place.x < -0.4f);  // in front of the player
    s = run();
    CHECK(length(s.hands[1].linear) < 0.1f);
    CHECK(s.hands[1].squeeze == 0);
  }
}

TEST_CASE("a throw is as strong as it was held and set, whichever way a game measures it") {
  const auto thrown = [](int frames, float strength, Button button) {
    Rig rig;
    Clock clock{rig};
    rig.set(Setting::throw_strength, strength);
    rig.button(Source::touch, button, 1);  // some games hold with the trigger
    clock.run(30);
    rig.buttons_read();
    rig.begin(Move::fling, 0);
    clock.run(frames);
    CHECK(rig.end(Move::fling, 0, 0) == 1);
    // The button is held down all the while: the hand does not catch again until it is pressed anew.
    const auto by = button == Button::left_grip ? Component::squeeze : Component::trigger;
    const auto out = throw_seen(rig, clock.now, 60, 0, by);
    CHECK(out.opened);
    rig.button(Source::touch, button, 0);
    rig.buttons_read();
    clock.run();
    rig.button(Source::touch, button, 1);
    const auto s = clock.run();
    CHECK((by == Component::squeeze ? s.hands[0].squeeze : s.hands[0].trigger) == 1);
    CHECK(normalized(out.mean).z < -0.9f);  // ahead, also for who looks a long time back
    return out;
  };
  for (const auto button : {Button::left_grip, Button::left_trigger}) {
    const auto touch = thrown(1, 1, button), full = thrown(60, 1, button), strong = thrown(60, 2, button), weak = thrown(60, 0.4f, button);
    CHECK(length(touch.told) > 2.5f);
    CHECK(length(full.told) > length(touch.told) * 1.4f);
    CHECK(length(strong.told) > length(full.told) * 1.5f);
    CHECK(length(full.mean) > length(touch.mean) * 1.3f);
    CHECK(length(strong.mean) > length(full.mean) * 1.1f);
    CHECK(length(weak.mean) < length(full.mean) * 0.7f);
  }
}

TEST_CASE("a throw on its way is not cut short, and takes along what the hand took meanwhile") {
  for (int next = 0; next < int(Move::count); ++next) {
    CAPTURE(next);
    Rig rig;
    Clock clock{rig};
    clock.run(30);
    rig.begin(Move::fling, 1);
    clock.run(20);
    rig.button(Source::touch, Button::right_grip, 1);  // only now does it take something
    clock.run(5);
    rig.buttons_read();
    CHECK(rig.end(Move::fling, 0, 0) == 2);
    rig.button(Source::touch, Button::right_grip, 0);
    clock.run(2);
    rig.begin(Move(next), 1);
    rig.end(Move(next), 0, 0);
    const auto seen = throw_seen(rig, clock.now, 60, 1);
    REQUIRE(seen.opened);
    CHECK(length(seen.told) > 3);
    CHECK(seen.told.z < -3);
    CHECK(seen.place.z < -0.2f);
  }
  // The next thing can be taken while the last one is still leaving.
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  rig.button(Source::touch, Button::right_grip, 1);
  clock.run(2);
  rig.buttons_read();
  rig.begin(Move::fling, 1);
  clock.run(3);
  rig.end(Move::fling, 0, 0);
  rig.button(Source::touch, Button::right_grip, 0);
  clock.run(3);
  rig.buttons_read();
  rig.button(Source::touch, Button::right_grip, 1);
  CHECK(clock.run(60).hands[1].squeeze == 1);
}

TEST_CASE("a slash swings the way it is told, and to and fro without") {
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  const auto swing = [&](float x, float y) {
    rig.begin(Move::slash, 1);
    clock.run(2);
    rig.end(Move::slash, x, y);
    XrVector3f fastest{};
    float widest = 0;
    // Only the cut: a hand told a way is first raised on that side.
    const auto first = clock.run(x == 0 && y == 0 ? 4 : 9);
    for (int i = 0; i < 12; ++i) {
      const auto s = clock.run();
      if (length(s.hands[1].linear) > length(fastest)) fastest = s.hands[1].linear;
      widest = std::max(widest, std::acos(std::clamp(dot(forward(first.hands[1].aim.orientation), forward(s.hands[1].aim.orientation)), -1.f, 1.f)));
    }
    CHECK(length(fastest) > 3);
    CHECK(widest > 100 * kPi / 180);
    clock.run(20);
    return normalized(fastest);
  };
  // Raised on another side, the blade goes round what is in front of the player.
  for (const XrVector2f way : {XrVector2f{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}}) {
    CAPTURE(way.x);
    CAPTURE(way.y);
    rig.begin(Move::slash, 1);
    clock.run(6);
    rig.end(Move::slash, way.x, way.y);
    XrVector3f tip = clock.run().hands[1].aim.position;
    for (int i = 0; i < 21; ++i) {  // raised, and through; then it comes back
      const auto s = clock.run();
      const auto& aim = s.hands[1].aim;
      const auto now = aim.position + forward(aim.orientation) * 0.8f, moved = now - tip;
      const bool ahead = now.z < -0.75f;
      if (ahead) CHECK(moved.x * way.x + moved.y * way.y > -0.02f);
      tip = now;
    }
    clock.run(90);
  }
  CHECK(swing(1, 0).x > 0.95f);
  CHECK(swing(-3, 0).x < -0.95f);
  CHECK(swing(0, -0.2f).y < -0.95f);
  CHECK(swing(0, 1).y > 0.95f);
  clock.run(120);
  const auto there = swing(0, 0), back = swing(0, 0);
  CHECK(there.x < -0.5f);  // the right hand strikes down across the player
  CHECK(there.y < -0.5f);
  CHECK(dot(there, back) < -0.9f);
}

TEST_CASE("a punch goes straight out where the player looks, at once, and comes back") {
  Rig rig;
  Clock clock{rig};
  rig.look(0, 0.4f);
  auto s = clock.run(60);
  const auto ahead = forward(s.head.orientation);
  rig.begin(Move::punch, 0);
  float furthest = 0, fastest = 0;
  for (int i = 0; i < 16; ++i) {
    s = clock.run();
    furthest = std::max(furthest, dot(s.hands[0].aim.position - s.head.position, ahead));
    if (length(s.hands[0].linear) > fastest) {
      fastest = length(s.hands[0].linear);
      CHECK(s.hands[0].squeeze == 0);  // controllers press nothing by it
    }
  }
  CHECK(furthest > 0.65f);
  CHECK(fastest > 5);
  CHECK(dot(clock.run(60).hands[0].aim.position - s.head.position, ahead) < 0.5f);
  rig.set(Setting::bare_hands, 1);
  rig.begin(Move::punch, 0);
  CHECK(clock.run(8).hands[0].squeeze == 1);  // a bare hand is a fist
}

TEST_CASE("blocking holds both hands before the face, but not one that holds on") {
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  rig.begin(Move::block, 1);
  auto s = clock.run(30);
  for (const auto& hand : s.hands) {
    const auto at = hand.aim.position - s.head.position;
    CHECK(at.z < -0.3f);
    CHECK(std::abs(at.y) < 0.15f);
    CHECK(forward(hand.aim.orientation).y > 0.8f);
  }
  rig.look(kPi / 2, 0);
  s = clock.run(30);
  CHECK(s.hands[0].aim.position.x < -0.3f);  // it goes along with the look
  rig.end(Move::block, 0, 0);
  CHECK(clock.run(60).hands[1].aim.position.y < 1.45f);

  rig.reach(0, 0, 0);
  const auto wall = clock.run(60).hands[0].aim.position;
  rig.begin(Move::block, 1);
  s = clock.run(30);
  CHECK(length(s.hands[0].aim.position - wall) < 1e-3f);
  CHECK(s.hands[0].squeeze == 1);
  CHECK(forward(s.hands[1].aim.orientation).y > 0.8f);
}

TEST_CASE("the bow: the string hand closes at the bow, draws straight back and lets go") {
  for (const bool fetches : {false, true}) {
    CAPTURE(fetches);
    Rig rig;
    Clock clock{rig};
    rig.set(Setting::takes_arrow, fetches);
    clock.run(30);
    rig.begin(Move::bow, 1);
    bool closed_behind = false, closed_at_bow = false;
    RigState s;
    for (int i = 0; i < 90; ++i) {
      s = clock.run();
      const auto apart = length(s.hands[1].aim.position - s.hands[0].aim.position);
      if (s.hands[1].trigger == 1) {
        closed_behind |= s.hands[1].aim.position.z > 0;
        closed_at_bow |= apart < 0.12f;
        CHECK(s.hands[1].squeeze == 1);
      }
    }
    CHECK(closed_behind == fetches);
    CHECK(closed_at_bow);
    CHECK(s.hands[0].squeeze == 0);  // as its own button says
    const auto line = s.hands[0].aim.position - s.hands[1].aim.position;
    CHECK(length(line) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(dot(normalized(line), forward(s.head.orientation)) > 0.999f);
    rig.look(0.5f, 0.2f);  // it aims with the look
    s = clock.run(20);
    CHECK(dot(normalized(s.hands[0].aim.position - s.hands[1].aim.position), forward(s.head.orientation)) > 0.999f);
    const auto drawn = s.hands[1].aim.position;
    rig.end(Move::bow, 0, 0);
    s = clock.run(2);
    CHECK(s.hands[1].trigger == 0);
    CHECK(s.hands[1].squeeze == 0);
    CHECK(length(s.hands[1].aim.position - drawn) < 0.01f);  // opened where it was
    s = clock.run(90);
    CHECK(length(s.hands[0].aim.position - s.hands[1].aim.position) > 0.35f);
    CHECK(s.hands[1].trigger == 0);
  }
  // Let go too soon, it still shoots.
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  rig.begin(Move::bow, 0);
  clock.run(1);
  rig.end(Move::bow, 0, 0);
  float drawn = 0;
  bool closed = false;
  for (int i = 0; i < 60; ++i) {
    const auto s = clock.run();
    if (s.hands[0].trigger == 1) {
      closed = true;
      drawn = length(s.hands[1].aim.position - s.hands[0].aim.position);
    }
  }
  CHECK(closed);
  CHECK(drawn > 0.2f);
  CHECK(clock.run(30).hands[0].trigger == 0);
}

TEST_CASE("an arm that holds on keeps what it holds through a slash, and a throw lets it go") {
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  rig.reach(1, 0.1f, 0);
  CHECK(clock.run(40).hands[1].squeeze == 1);
  rig.begin(Move::slash, 1);
  rig.end(Move::slash, 0, 0);
  for (int i = 0; i < 60; ++i) CHECK(clock.run().hands[1].squeeze == 1);
  rig.begin(Move::fling, 1);
  clock.run(20);
  CHECK(rig.end(Move::fling, 0, 0) == 2);
  const auto seen = throw_seen(rig, clock.now, 60, 1);
  CHECK(seen.opened);
  CHECK(seen.told.z < -3);
}

TEST_CASE("a tap made during a punch follows it, and one during a held move is lost") {
  Rig rig;
  Clock clock{rig};
  const auto presses = [&](int frames) {
    int out = 0;
    bool down = false;
    for (int i = 0; i < frames; ++i) {
      const bool now = clock.run().hands[1].trigger > 0.5f;
      rig.buttons_read();
      out += now && !down;
      down = now;
    }
    return out;
  };
  presses(30);
  rig.begin(Move::punch, 1);
  presses(3);
  rig.tap(0.3f, 0);
  CHECK(presses(90) == 1);
  rig.begin(Move::block, 1);
  presses(3);
  rig.tap(0.3f, 0);
  CHECK(presses(30) == 0);
  rig.end(Move::block, 0, 0);
  CHECK(presses(60) == 0);
}

TEST_CASE("moves end when the game leaves the screen, and a reach goes before them") {
  Rig rig;
  Clock clock{rig};
  clock.run(30);
  for (int move = 0; move < int(Move::count); ++move) {
    rig.begin(Move(move), 1);
    clock.run(3);
    rig.drop();
    const auto s = clock.run(60);
    CHECK(length(s.hands[1].linear) < 0.05f);
    CHECK(s.hands[1].aim.position.y < 1.45f);
    CHECK(s.hands[1].trigger == 0);
  }
  rig.begin(Move::block, 1);
  clock.run(10);
  rig.reach(1, 0, 0);
  CHECK(clock.run(60).hands[1].squeeze == 1);
  rig.end(Move::block, 0, 0);
  CHECK(clock.run(10).hands[1].squeeze == 1);  // it still holds on
  rig.begin(Move::count, 1);
  rig.begin(Move::fling, 2);
}

TEST_CASE("the wrist turns the hand where it is, and back when it is let go") {
  Rig rig;
  Clock clock{rig};
  rig.look(kPi / 2, 0);
  auto s = clock.run(60);
  const auto rest = s.hands[1];
  for (int i = 0; i < 45; ++i) rig.turn(1, 0, 0, -2 * kPi / 180);  // a key to the right, in small steps
  s = clock.run(30);
  CHECK(length(s.hands[1].grip.position - rest.grip.position) < 1e-3f);
  CHECK(dot(forward(s.hands[1].aim.orientation), forward(rest.aim.orientation)) > 0.95f);  // still pointing ahead
  const auto up = rotate(s.hands[1].aim.orientation, {0, 1, 0});
  CHECK(up.y < 0.2f);
  CHECK(up.z < -0.9f);  // looking left, right is -Z
  CHECK(length(s.hands[0].aim.position - clock.run().hands[0].aim.position) < 1e-3f);
  rig.straighten(1);
  s = clock.run(60);
  CHECK(rotate(s.hands[1].aim.orientation, {0, 1, 0}).y > 0.95f);
  rig.turn(1, 0.5f, 0, 0);
  CHECK(forward(clock.run(30).hands[1].aim.orientation).y > forward(rest.aim.orientation).y + 0.35f);
  rig.turn(1, NAN, 0, 0);
  rig.turn(7, 1, 0, 0);
  CHECK(std::isfinite(clock.run().hands[1].aim.orientation.x));
  // A tap still hits what it was meant for.
  rig.tap(0, 0);
  s = clock.run(9);
  CHECK(distance_to_aim(s.hands[1].aim, s.head.position + forward(s.head.orientation) * 3) < 0.01f);
}

TEST_CASE("a bare hand opens, pinches, closes and presses") {
  const auto span = [](const Joints& all, int a, int b) { return length(all[a].pose.position - all[b].pose.position); };
  constexpr int thumb = XR_HAND_JOINT_THUMB_TIP_EXT, index = XR_HAND_JOINT_INDEX_TIP_EXT, middle = XR_HAND_JOINT_MIDDLE_TIP_EXT,
                palm = XR_HAND_JOINT_PALM_EXT, wrist = XR_HAND_JOINT_WRIST_EXT;
  for (const int side : {0, 1}) {
    HandState state{};
    state.aim = {about_y(0.4f), {0.1f, 1.4f, -0.5f}};
    const auto open = bare_hand(state, side);
    CHECK(span(open, thumb, index) > 0.06f);
    CHECK(span(open, wrist, middle) == doctest::Approx(0.185f).epsilon(0.05));
    // The thumbs are on the inside.
    const auto across = rotate(inverse(open[wrist].pose.orientation), open[thumb].pose.position - open[wrist].pose.position);
    CHECK((side ? -across.x : across.x) > 0.04f);
    state.trigger = 1;
    const auto pinching = bare_hand(state, side);
    CHECK(pinch(state) == 1);
    CHECK(span(pinching, thumb, index) < 0.015f);
    CHECK(span(pinching, middle, palm) > 0.07f);
    state.trigger = 0;
    state.squeeze = 1;
    const auto fist = bare_hand(state, side);
    CHECK(span(fist, middle, palm) < 0.045f);
    CHECK(span(fist, thumb, index) < 0.015f);
    state.squeeze = 0;
    state.pointing = true;
    const auto pressing = bare_hand(state, side);
    CHECK(length(pressing[index].pose.position - state.aim.position) < 1e-4f);
    CHECK(dot(forward(pressing[index].pose.orientation), forward(state.aim.orientation)) > 0.98f);
    CHECK(pinch(state) == 0);
  }
}

TEST_CASE("the hand's mesh hangs on its bones, and every face looks outwards") {
  for (const int side : {0, 1}) {
    const auto& mesh = hand_mesh(side);
    const auto& joints = open_hand(side);
    CHECK(mesh.vertices.size() < 3000);
    REQUIRE(mesh.indices.size() % 3 == 0);
    int inwards = 0;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
      const auto &a = mesh.vertices[std::size_t(mesh.indices[i])], &b = mesh.vertices[std::size_t(mesh.indices[i + 1])],
                 &c = mesh.vertices[std::size_t(mesh.indices[i + 2])];
      inwards += dot(cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal) <= 0;
    }
    CHECK(inwards == 0);
    for (const auto& vertex : mesh.vertices) CHECK(length(vertex.position - joints[std::size_t(vertex.joint)].pose.position) < 0.09f);
  }
}

TEST_CASE("the player walks in the made-up room and not through its walls") {
  Rig rig;
  Clock clock{rig};
  rig.set(Setting::left_stick, float(LeftStick::walk));
  rig.stick(Source::touch, 0, 0, 1);
  CHECK(clock.run(600).head.position.z < -5);
  rig.recenter();
  rig.set(Setting::sees_room, 1);
  const auto s = clock.run(600);
  CHECK(s.head.position.z < -1.8f);
  CHECK(s.head.position.z > -2.4f);
  rig.look(kPi / 2, 0);
  CHECK(clock.run(600).head.position.x > -2.4f);
}

TEST_CASE("the made-up room stands around the player as a scanned one is described") {
  const auto parts = room_parts();
  const auto out_of = [](const Part& p) { return rotate(p.pose.orientation, {0, 0, 1}); };
  CHECK(out_of(parts[kFloor]).y == doctest::Approx(1));
  CHECK(out_of(parts[kCeiling]).y == doctest::Approx(-1));
  CHECK(parts[kCeiling].pose.position.y > 2);
  const XrVector3f middle{0, 1.3f, 0};
  float turned = 0;
  for (std::size_t i = kFirstWall; i < kFirstWall + kWalls; ++i) {
    CHECK(dot(out_of(parts[i]), middle - parts[i].pose.position) == doctest::Approx(2.5f));  // they face the player
    CHECK(rotate(parts[i].pose.orientation, {0, 1, 0}).y == doctest::Approx(1));
    // Clockwise from above: each is to the right of the one before.
    const auto next = parts[kFirstWall + (i - kFirstWall + 1) % kWalls].pose.position;
    turned += cross(parts[i].pose.position, next).y;
    CHECK(cross(parts[i].pose.position, next).y < 0);
  }
  CHECK(turned < 0);
  bool table = false;
  for (const auto& p : parts.subspan(kFirstWall + kWalls)) {
    CAPTURE(p.label);
    for (float x : {-0.5f, 0.5f})
      for (float y : {-0.5f, 0.5f})
        for (float z : {0.f, -1.f}) {
          const auto corner = compose(p.pose, {{0, 0, 0, 1}, {x * p.size.width, y * p.size.height, z * p.depth}}).position;
          CHECK(std::max(std::abs(corner.x), std::abs(corner.z)) < 2.501f);
          CHECK(corner.y > -0.001f);
          CHECK(corner.y < 2.6f);
        }
    if (p.depth != 0) CHECK(out_of(p).y == doctest::Approx(1));  // furniture is known by its top
    if (std::string_view(p.label) == "TABLE") table = p.pose.position.z < -0.8f && std::abs(p.pose.position.x) < 0.1f;
  }
  CHECK(table);  // ahead of the player: games put their boards on it
  const auto& mesh = room_mesh();
  CHECK(mesh.indices.size() % 3 == 0);
  for (const auto i : mesh.indices) REQUIRE(i < mesh.vertices.size());
}

TEST_CASE("the room is drawn wherever the player stands and looks, and looks as a game wants it") {
  const float up = 75 * kPi / 360, side = std::atan(std::tan(up) * 2);
  for (float yaw = 0; yaw < 6.2f; yaw += 0.7f)
    for (float pitch : {-1.5f, -0.4f, 0.f, 1.5f}) {
      const auto sides = on_screen(room_sides({multiply(about_y(yaw), about_x(pitch)), {0.4f, 1.6f, 0.2f}}), {-side, side, up, -up});
      CHECK(sides.size() >= 6);
      CHECK(sides.size() % 3 == 0);
      for (const auto& v : sides) REQUIRE(v.w > 0);
    }
  // Through a window one metre ahead, only what lies behind it.
  const auto all = room_sides({{0, 0, 0, 1}, {0, 1.6f, 0}});
  const XrVector3f window[]{{-0.2f, -0.1f, -1}, {0.2f, -0.1f, -1}, {0, 0.2f, -1}}, turned[]{window[0], window[2], window[1]};
  for (const auto& hole : {std::span<const XrVector3f>(window), std::span<const XrVector3f>(turned)}) {
    const auto seen = seen_through(all, hole);
    CHECK(!seen.empty());
    CHECK(seen.size() < all.size());
    for (const auto& c : seen) {
      const float x = c.at.x / -c.at.z, y = c.at.y / -c.at.z;
      CHECK(c.at.z < -1.5f);  // the wall ahead, nothing nearer
      CHECK(y > -0.1001f);
      CHECK(std::abs(x) < 0.2001f * (0.2f - y) / 0.3f + 1e-3f);
    }
  }
  CHECK(seen_through(all, {}).empty());
  std::vector<std::uint8_t> picture(4 * kRoomPicture * kRoomPicture), other = picture;
  paint_room({}, picture.data());
  RoomLook look;
  look.saturation = 0;
  CHECK_FALSE(look == RoomLook{});
  paint_room(look, other.data());
  CHECK(picture != other);
  bool grey = true;
  for (std::size_t i = 0; i < other.size(); i += 4) grey &= std::abs(other[i] - other[i + 1]) <= 1 && std::abs(other[i] - other[i + 2]) <= 1;
  CHECK(grey);
}

TEST_CASE("a place on a headset written by hand leads to the game's own folder") {
  GameHomes homes{"com.maker.game", "/out/games/com.maker.game", "/data/user/0/app/games/com.maker.game/data", "/data/user/0/app/games/com.maker.game/lib"};
  const auto led = [&](const char* path) {
    char out[128];
    return moved_path(homes, path, out, sizeof(out)) ? std::string(out) : std::string();
  };
  CHECK(led("/sdcard/Android/obb/com.maker.game/main.7.com.maker.game.obb") == "/out/games/com.maker.game/obb/main.7.com.maker.game.obb");
  CHECK(led("/sdcard//Android/obb/com.maker.game/") == "/out/games/com.maker.game/obb/");
  CHECK(led("/storage/emulated/0/Android/data/com.maker.game/files/a/b") == "/out/games/com.maker.game/files/a/b");
  CHECK(led("/storage/self/primary/Android/data/com.maker.game") == "/out/games/com.maker.game");
  CHECK(led("/mnt/sdcard/Android/media/com.maker.game/x") == "/out/games/com.maker.game/media/x");
  CHECK(led("/data/data/com.maker.game/files/save") == "/data/user/0/app/games/com.maker.game/data/files/save");
  CHECK(led("/data/user/0/com.maker.game/lib/libx.so") == "/data/user/0/app/games/com.maker.game/lib/libx.so");
  CHECK(led("/data/data/com.maker.game/library/x") == "/data/user/0/app/games/com.maker.game/data/library/x");
  // Of others, and what only looks like it, nothing is touched.
  for (const char* other : {"", "relative/com.maker.game", "/sdcard/com.maker.game/x", "/sdcard/Android/obb/com.maker.game2/x", "/sdcard/Android/obb/com.other/com.maker.game",
                            "/data/user/0/app/games/com.maker.game/data/x", "/out/games/com.maker.game/obb", "/data/local/com.maker.game", "/sdcard/Android/other/com.maker.game"})
    CHECK(led(other).empty());
  CHECK(led(nullptr).empty());
  // The folder of all of Unreal's games, when it is to lead here.
  CHECK(led("/storage/emulated/0/UE4Game/Climb/Climb/Saved/x.sav").empty());
  homes.unreal = true;
  CHECK(led("/storage/emulated/0/UE4Game/Climb/Climb/Saved/x.sav") == "/out/games/com.maker.game/files/UE4Game/Climb/Climb/Saved/x.sav");
  CHECK(led("/sdcard/UnrealGame") == "/out/games/com.maker.game/files/UnrealGame");
  CHECK(led("/sdcard/Android/obb/com.maker.game/UE4Game") == "/out/games/com.maker.game/obb/UE4Game");
  for (const char* other : {"/sdcard/UE4Games/x", "/sdcard/other/UE4Game/x", "/data/local/UE4Game", "/out/games/com.maker.game/files/UE4Game/x"}) CHECK(led(other).empty());
  CHECK(led(("/sdcard/Android/obb/com.maker.game/" + std::string(120, 'x')).c_str()).empty());  // too long for its new place
}
