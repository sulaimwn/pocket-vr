// SPDX-License-Identifier: GPL-3.0-or-later
// The headset and controllers a phone stands in for (app/cpp/phone/rig.h).
#include "phone/components.h"
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/old_rules.h"
#include "phone/paths.h"
#include "phone/rig.h"
#include "phone/room.h"
#include "phone/xr.h"

#include <doctest/doctest.h>

#include <deque>
#include <sstream>
#include <string>
#include <vector>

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

namespace {
// A blade in the hand, as sword games hold it, and the way its edge looks.
XrVector3f blade(const HandState& hand, float up = 45) { return rotate(hand.aim.orientation, rotate(about_x(up * kPi / 180), {0, 0, -1})); }
XrVector3f edge(const HandState& hand, float up = 45) { return rotate(hand.aim.orientation, rotate(about_x(up * kPi / 180), {0, -1, 0})); }
}  // namespace

TEST_CASE("a slash swings the way it is told, its edge first, and to and fro without") {
  for (const float rate : {60.f, 72.f, 120.f}) for (const int hand : {0, 1}) {
    CAPTURE(rate);
    CAPTURE(hand);
    Rig rig;
    std::int64_t now = 1;
    const auto run = [&](float seconds) {
      RigState s;
      for (float t = 0; t < seconds; t += 1 / rate) s = rig.advance(now += std::int64_t(1e9 / rate));
      return s;
    };
    run(0.5f);
    const auto swing = [&](float x, float y, float raised) {
      rig.begin(Move::slash, hand);
      if (raised > 0) run(raised);
      rig.end(Move::slash, x, y);
      const bool told = x * x + y * y > 0;
      auto before = run(told ? 0.14f : 1 / rate);  // raised on that side
      XrVector3f way{};
      float from = 0, to = 0;
      for (float t = 0; t < (told ? 0.18f : 0.24f); t += 1 / rate) {  // until the hand comes back
        const auto s = run(1 / rate);
        const auto &h = s.hands[std::size_t(hand)], &old = before.hands[std::size_t(hand)];
        const auto points = blade(h), moved = (h.grip.position + points - old.grip.position - blade(old)) * rate;  // its tip
        before = s;
        if (points.z > -0.3f || h.grip.position.z > -0.25f) continue;  // still behind, or on the way back
        const float along = points.x * x + points.y * y, size = length(moved);
        if (points.z < -0.93f && size > length(way)) way = moved;
        if (size > 8 && x * x + y * y > 0) {
          CHECK((moved.x * x + moved.y * y) / size / std::hypot(x, y) > -0.1f);  // never the wrong way before the player
          if (points.z < -0.6f) CHECK(dot(normalized(moved), edge(h)) > 0.8f);
          from = std::min(from, along);
          to = std::max(to, along);
        }
      }
      CHECK(length(way) > 12);  // as fast as people swing
      if (told) CHECK((to - from) / std::hypot(x, y) > 0.85f);
      run(told ? 1.6f : 0.4f);
      return normalized(way);
    };
    for (const float raised : {0.f, 0.2f}) {
      CHECK(swing(1, 0, raised).x > 0.95f);
      CHECK(swing(-3, 0, raised).x < -0.95f);
      CHECK(swing(0, -0.2f, raised).y < -0.95f);
      CHECK(swing(0, 1, raised).y > 0.95f);
      CHECK(dot(swing(0.7f, 0.7f, raised), normalized(XrVector3f{1, 1, 0})) > 0.95f);
      CHECK(dot(swing(-0.7f, 0.7f, raised), normalized(XrVector3f{-1, 1, 0})) > 0.95f);
    }
    run(2);
    const auto there = swing(0, 0, 0.1f);
    CHECK(there.x * (hand ? -1 : 1) > 0.5f);  // down across the player
    CHECK(there.y < -0.5f);
    CHECK(dot(there, swing(0, 0, 0.1f)) < -0.85f);
  }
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
      CHECK(s.hands[0].squeeze == 1);  // a fist
      CHECK(s.hands[0].trigger == 0);
    }
  }
  CHECK(furthest > 0.65f);
  CHECK(fastest > 7);
  s = clock.run(60);
  CHECK(dot(s.hands[0].aim.position - s.head.position, ahead) < 0.5f);
  CHECK(s.hands[0].squeeze == 0);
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
        closed_behind |= s.hands[1].aim.position.z > 0.1f;
        closed_at_bow |= apart < 0.14f;
        CHECK(s.hands[1].squeeze == 1);
      }
    }
    CHECK(closed_behind == fetches);
    CHECK(closed_at_bow);
    CHECK(s.hands[0].squeeze == 0);  // as its own button says
    const auto line = s.hands[0].aim.position - s.hands[1].aim.position;
    CHECK(length(line) == doctest::Approx(0.68f).epsilon(0.02));  // all the way, for any game's bow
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
    state.pointing = false;
    state.squeeze = 1;
    state.thumb_up = true;
    const auto good = bare_hand(state, side);
    CHECK(span(good, middle, palm) < 0.045f);
    CHECK(span(good, index, palm) < 0.06f);
    CHECK(span(good, thumb, palm) > 0.06f);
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

// --- The movements of the tables (moves.cpp) --------------------------------------------------
namespace {
bool arms(Move move) { return move == Move::wall || move == Move::brake || move == Move::tag || move == Move::haul || move == Move::hang || move == Move::pinch || move == Move::corner || move == Move::swim; }
bool of_table(Move move) {
  const auto& table = movement(move);
  return move == Move::slash || !table.lead.empty() || !table.other.empty() || !table.head.empty();
}
// The touch controls keep a hand closed that a move closes, and open one that it opens (Acts.java).
void apply(Rig& rig, int change) {
  for (int hand = 0; hand < 2; ++hand) {
    const auto grip = hand ? Button::right_grip : Button::left_grip;
    if (change & 1 << hand) rig.button(Source::touch, grip, 0);
    if (change & 4 << hand) rig.button(Source::touch, grip, 1);
  }
}
struct Player {
  Rig rig;
  float rate = 72;
  std::int64_t now = 1;
  RigState s;
  RigState step() {
    s = rig.advance(now += std::int64_t(1e9 / rate));
    rig.buttons_read();
    return s;
  }
  RigState run(float seconds) {
    for (int i = 0; i < int(seconds * rate + 0.5f); ++i) step();
    return s;
  }
  void begin(Move move, int hand = 1) { apply(rig, rig.begin(move, hand)); }
  void end(Move move, float x = 0, float y = 0) { apply(rig, rig.end(move, x, y)); }
  const HandState& hand(int i = 1) const { return s.hands[std::size_t(i)]; }
  // From the eyes, upright, with x to the hand's own side.
  XrVector3f at(int i = 1) const {
    const auto look = forward(s.head.orientation);
    const auto v = rotate(inverse(about_y(std::atan2(look.x, look.z) + kPi)), hand(i).grip.position - s.head.position);
    return {i ? v.x : -v.x, v.y, v.z};
  }
  // The same from where the eyes are when they look ahead: they turn about a neck.
  XrVector3f hangs(int i = 1) const {
    const auto look = forward(s.head.orientation);
    const float down = std::asin(-look.y);
    return at(i) + XrVector3f{0, 0.075f * std::cos(down) - 0.08f * std::sin(down) - 0.075f, -0.075f * std::sin(down) - 0.08f * std::cos(down) + 0.08f};
  }
};
}  // namespace

TEST_CASE("every movement stays within an arm's reach, never jumps, ends, and gives everything back") {
  for (int i = 0; i < int(Move::count); ++i) for (const int hand : {0, 1}) for (const float rate : {45.f, 72.f, 120.f}) for (const float holds : {0.f, 1.3f}) {
    const auto move = Move(i);
    if (!of_table(move)) continue;
    CAPTURE(movement(move).name);
    CAPTURE(hand);
    CAPTURE(rate);
    CAPTURE(holds);
    Player p;
    p.rate = rate;
    p.rig.look(0.7f, move == Move::floor ? -0.9f : 0.1f);
    auto before = p.run(1);
    const auto rest = before;
    p.begin(move, hand);
    const float ends_by = std::max(ends(movement(move)) / 0.45f, 1.f) + movement(move).least + holds + 1.5f;
    bool let_go = false;
    for (float t = 0; t < ends_by; t += 1 / rate) {
      if (!let_go && t >= holds) {
        p.end(move);
        let_go = true;
      }
      const auto s = p.step();
      for (int h = 0; h < 2; ++h) {
        const auto &now = s.hands[std::size_t(h)], &old = before.hands[std::size_t(h)];
        const auto at = p.at(h);
        CHECK(length(at - XrVector3f{0.18f, -0.2f, 0.05f}) < (arms(move) ? 1.3f : move == Move::floor ? 1.05f : 0.93f));  // who bends down reaches further
        const float speed = length((now.aim.position - s.head.position) - (old.aim.position - before.head.position)) * rate;
        CHECK(speed < 17);  // some games take more for a fault of the tracking
        CHECK(std::isfinite(now.linear.x + now.angular.y));
      }
      CHECK(length(s.head.position - before.head.position) * rate < 6.5f);
      before = s;
    }
    const auto s = p.run(1);
    for (int h = 0; h < 2; ++h) {
      CHECK(length(s.hands[std::size_t(h)].aim.position - rest.hands[std::size_t(h)].aim.position) < 0.02f);
      CHECK(dot(forward(s.hands[std::size_t(h)].aim.orientation), forward(rest.hands[std::size_t(h)].aim.orientation)) > 0.999f);
      CHECK(s.hands[std::size_t(h)].trigger == 0);
    }
    CHECK(length(s.head.position - rest.head.position) < 0.005f);
    CHECK(std::abs(dot(axis_part(s.head.orientation), axis_part(rest.head.orientation)) + s.head.orientation.w * rest.head.orientation.w) > 0.9999f);
  }
}

TEST_CASE("after every movement the hands are as open or closed as it told") {
  for (int i = 0; i < int(Move::count); ++i) for (const int hand : {0, 1}) for (const int held : {0, 1, 2, 3}) {
    const auto move = Move(i);
    CAPTURE(movement(move).name);
    CAPTURE(hand);
    CAPTURE(held);
    Player p;
    for (const int h : {0, 1})
      if (held & 1 << h) p.rig.button(Source::touch, h ? Button::right_grip : Button::left_grip, 1);
    p.run(0.6f);
    std::array<bool, 2> closed{(held & 1) != 0, (held & 2) != 0};
    const auto told = [&](int change) {
      apply(p.rig, change);
      for (const int h : {0, 1}) closed[std::size_t(h)] = change & 1 << h ? false : change & 4 << h ? true : closed[std::size_t(h)];
    };
    told(p.rig.begin(move, hand));
    p.run(1);
    told(p.rig.end(move, 0, 0, hand));
    p.run(3.5f);
    for (const int h : {0, 1}) {
      CAPTURE(h);
      CHECK((p.hand(h).squeeze == 1) == closed[std::size_t(h)]);
      CHECK(p.hand(h).trigger == 0);
    }
  }
}

TEST_CASE("the hand closes and opens where things hang on the player, however they look up or down") {
  const std::pair<Move, XrVector3f> places[]{{Move::hip, {0.22f, -0.68f, 0.05f}}, {Move::other_hip, {-0.20f, -0.68f, -0.01f}}, {Move::belt, {0.03f, -0.52f, -0.10f}}, {Move::chest, {0.06f, -0.33f, -0.10f}},
                                             {Move::shoulder, {0.13f, -0.05f, 0.20f}}, {Move::other_shoulder, {-0.14f, -0.05f, 0.17f}}, {Move::back, {0.10f, -0.59f, 0.27f}}};
  for (const auto& [move, place] : places) for (const int hand : {0, 1}) for (const float pitch : {0.f, -0.9f, 0.6f}) {
    CAPTURE(movement(move).name);
    CAPTURE(hand);
    CAPTURE(pitch);
    Player p;
    p.rig.look(1, pitch);
    p.run(1);
    for (const bool puts_back : {false, true}) {
      CAPTURE(puts_back);
      CHECK((p.hand(hand).squeeze == 1) == puts_back);
      p.begin(move, hand);
      float there = 0;
      bool changed = false;
      for (float t = 0; t < 1.2f; t += 1 / p.rate) {
        p.step();
        const bool now = p.hand(hand).squeeze > 0.5f;
        if (!changed && now != puts_back) {
          changed = true;
          CHECK(there > 0.09f);  // a game that looks ten times a second has seen it there
          CHECK(length(p.hangs(hand) - place) < 0.03f);
        }
        if (changed) CHECK(now != puts_back);  // for good
        there = length(p.hangs(hand) - place) < 0.03f ? there + 1 / p.rate : 0;
      }
      CHECK(changed);
      p.run(0.5f);
    }
  }
}

TEST_CASE("what lies on the floor is picked up where the player looks") {
  for (const float pitch : {-1.2f, -0.8f, -0.2f, 0.5f}) {
    CAPTURE(pitch);
    Player p;
    p.rig.look(0, pitch);
    const float stands = p.run(1).head.position.y;
    p.begin(Move::floor);
    bool closed = false;
    for (float t = 0; t < 1.5f; t += 1 / p.rate) {
      p.step();
      if (closed || p.hand().squeeze < 0.5f) continue;
      closed = true;
      CHECK(p.hand().aim.position.y < 0.08f);
      const float ahead = -p.hand().aim.position.z, looked = pitch < -0.7f ? 1.6f / std::tan(-pitch) : 0.7f;
      CHECK(ahead == doctest::Approx(std::clamp(looked, 0.3f, 0.7f)).epsilon(0.05));
      CHECK(p.s.head.position.y < 1);
    }
    CHECK(closed);
    CHECK(p.run(1).head.position.y == doctest::Approx(stands));
    CHECK(p.hand().squeeze == 1);
  }
}

TEST_CASE("the player crouches, lies down and gets up, and the hands go along") {
  Player p;
  const auto stands = p.run(1);
  p.begin(Move::crouch);
  auto s = p.run(0.6f);
  CHECK(s.head.position.y == doctest::Approx(1.6f * 0.6f).epsilon(0.01));
  CHECK(length((s.hands[1].aim.position - s.head.position) - (stands.hands[1].aim.position - stands.head.position)) < 1e-3f);
  CHECK(length(s.linear) < 0.05f);
  p.rig.set(Setting::crouch_to, 0.4f);
  CHECK(p.run(0.6f).head.position.y == doctest::Approx(0.64f).epsilon(0.01));
  p.begin(Move::lie);
  CHECK(p.run(0.6f).head.position.y == doctest::Approx(0.3f).epsilon(0.02));
  p.end(Move::lie);
  CHECK(p.run(0.6f).head.position.y == doctest::Approx(0.64f).epsilon(0.01));  // still crouching
  p.rig.drop();  // a menu opens
  CHECK(p.run(0.6f).head.position.y == doctest::Approx(0.64f).epsilon(0.01));
  p.end(Move::crouch);
  CHECK(p.run(0.8f).head.position.y == doctest::Approx(1.6f).epsilon(0.01));
  p.begin(Move::crouch);
  p.run(0.6f);
  p.rig.release_all();  // the game leaves the screen
  CHECK(p.run(0.8f).head.position.y == doctest::Approx(1.6f).epsilon(0.01));
}

TEST_CASE("a hand that holds on stays there while the player crouches, leans and looks about") {
  Player p;
  p.run(1);
  p.rig.reach(1, 0, 0);
  p.run(0.06f);
  CHECK(p.rig.touched(1));  // well within an arm's reach
  const auto wall = p.run(1).hands[1].grip.position;
  p.begin(Move::crouch);
  CHECK(length(p.run(0.6f).hands[1].grip.position - wall) < 0.005f);
  p.begin(Move::lean, 0);
  CHECK(length(p.run(0.6f).hands[1].grip.position - wall) < 0.005f);
  p.rig.look(0.4f, -0.5f);
  CHECK(length(p.run(0.6f).hands[1].grip.position - wall) < 0.005f);
  p.end(Move::lean);
  p.end(Move::crouch);
  CHECK(length(p.run(1).hands[1].grip.position - wall) < 0.005f);
}

TEST_CASE("leaning goes to the side the player asks for, by the button and by tilting, and turning round turns") {
  Player p;
  p.rig.look(kPi / 2, 0);  // left: their right is -Z
  p.run(1);
  p.begin(Move::lean, 1);
  CHECK(p.run(0.4f).head.position.z == doctest::Approx(-0.35f).epsilon(0.02));
  p.end(Move::lean);
  p.run(0.6f);
  CHECK(length(p.s.head.position - XrVector3f{0, 1.6f, 0}) < 0.005f);
  p.begin(Move::lean, 0);
  p.end(Move::lean);  // only tapped: long enough for a bullet to pass
  CHECK(p.run(0.3f).head.position.z > 0.3f);
  p.run(1);
  p.rig.lean(-0.5f);
  CHECK(p.run(0.4f).head.position.z == doctest::Approx(0.175f).epsilon(0.02));
  p.rig.lean(0);
  p.run(0.5f);
  const auto ahead = forward(p.s.head.orientation);
  p.begin(Move::about_face);
  CHECK(dot(forward(p.run(0.6f).head.orientation), ahead) < -0.999f);
  p.begin(Move::about_face);
  CHECK(dot(forward(p.run(0.6f).head.orientation), ahead) > 0.999f);
  p.begin(Move::look_back);
  CHECK(dot(forward(p.run(0.6f).head.orientation), ahead) < -0.999f);
  p.end(Move::look_back);
  p.end(Move::look_back);
  CHECK(dot(forward(p.run(0.6f).head.orientation), ahead) > 0.999f);
}

// --- Moved by the arms -----------------------------------------------------------------------
namespace {
// In some games only the hands move one, by the way Gorilla Tag's makers published: a hand that touches something stays on
// it, and the rest of the player goes the other way. Let go, one flies on. Here there is nothing but the ground.
struct Ape : Player {
  XrVector3f eyes{0, 1.1f, 0}, flies{};
  std::array<XrVector3f, 2> stuck{};
  std::array<bool, 2> touches{};
  std::deque<XrVector3f> were;
  float highest = 0;
  explicit Ape(float hertz) {
    rate = hertz;
    rig.set(Setting::left_stick, float(LeftStick::arms));
    go(1.5f);
  }
  // Metres over the ground, from where it began.
  float go(float seconds) {
    const auto from = eyes;
    highest = eyes.y;
    for (int n = 0; n < int(seconds * rate + 0.5f); ++n) {
      step();
      flies.y -= 9.81f / rate;
      eyes = eyes + flies * (1 / rate);
      if (eyes.y < 0.49f) {  // the body lies on the ground, and slides
        eyes.y = 0.49f;
        flies = {flies.x * 0.7f, 0, flies.z * 0.7f};
      }
      XrVector3f moves{};
      int on = 0;
      for (std::size_t i = 0; i < 2; ++i) {
        const auto at = eyes + (s.hands[i].aim.position - s.head.position);
        const bool down = at.y < 0.05f + 2 * 9.8f / rate / rate;
        if (down && !touches[i]) stuck[i] = {at.x, 0.05f, at.z};
        touches[i] = down;
        if (!down) continue;
        moves = moves + (stuck[i] - at);
        ++on;
      }
      if (on) eyes = eyes + moves * (1.f / float(on));
      were.push_front(eyes);
      if (were.size() > 9) were.pop_back();
      if (on && were.size() == 9) {
        const auto mean = (were.front() - were.back()) * (rate / 8);
        const float fast = length(mean);
        flies = fast > 0.4f ? mean * std::min(1.1f, 6.5f / fast) : XrVector3f{};
      }
      highest = std::max(highest, eyes.y);
    }
    return std::hypot(eyes.x - from.x, eyes.z - from.z);
  }
};
}  // namespace

TEST_CASE("the left stick runs on the hands, as fast as the thumb says and where the player looks, and stops") {
  for (const float rate : {60.f, 72.f, 90.f, 120.f}) {
    CAPTURE(rate);
    Ape a(rate);
    CHECK(a.go(2) < 0.03f);  // it stands on its hands
    CHECK((a.eyes.y > 0.65f && a.eyes.y < 0.85f));
    a.rig.look(1.2f, 0);
    CHECK(a.go(1) < 0.25f);
    a.rig.stick(Source::touch, 0, 0, 1);
    a.go(1);
    const auto from = a.eyes;
    CHECK(a.go(2) > 11);
    CHECK(dot(normalized(a.eyes - from), forward(a.s.head.orientation)) > 0.99f);
    CHECK((a.highest < 0.95f && a.eyes.y > 0.6f));
    CHECK((a.s.hands[0].stick.y == 0 && a.s.hands[1].stick.y == 0));  // not for the game
    a.rig.look(0, -0.8f);  // down stays down
    a.go(0.5f);
    CHECK(a.go(1) > 5);
    a.rig.look(0, 0.8f);
    a.rig.stick(Source::touch, 0, 0, 0);
    CHECK(a.go(1.5f) < 2);
    CHECK(a.go(1) < 0.03f);
    a.rig.stick(Source::touch, 0, 0, 0.35f);
    a.go(0.6f);
    const float slowly = a.go(2);
    CHECK((slowly > 2.5f && slowly < 6.5f));
    a.rig.stick(Source::touch, 0, 1, 0);  // and to the side
    a.go(0.6f);
    const auto here = a.eyes;
    a.go(1);
    CHECK(std::abs(dot(normalized(a.eyes - here), forward(a.s.head.orientation))) < 0.15f);
  }
}

TEST_CASE("both hands leap ahead, higher when the player looks up, jump, and stop a run") {
  for (const float rate : {60.f, 72.f, 90.f, 120.f}) {
    CAPTURE(rate);
    float level = 0;
    for (const float pitch : {0.f, 0.5f}) {
      CAPTURE(pitch);
      Ape a(rate);
      a.rig.look(0, pitch);
      a.go(0.5f);
      const auto from = a.eyes;
      a.begin(Move::leap);
      CHECK(a.go(2.2f) > (pitch > 0 ? 1.5f : 3));
      CHECK((a.eyes.z < from.z && std::abs(a.eyes.x - from.x) < 0.2f));
      CHECK(a.highest > (pitch > 0 ? level + 0.3f : 1.4f));
      level = a.highest;
      CHECK(a.go(1) < 0.05f);  // back on its hands
    }
    Ape a(rate);
    a.rig.button(Source::touch, Button::left_stick, 1);
    CHECK(a.go(2.2f) < 1.3f);
    CHECK(a.highest > 2);
    CHECK_FALSE(a.s.hands[0].stick_click);
    a.rig.button(Source::touch, Button::left_stick, 0);
    a.go(1);
    a.begin(Move::launch);
    CHECK(a.go(0.6f) < 0.6f);
    a.end(Move::launch);
    CHECK(a.go(2.2f) > 3);
    a.go(0.5f);
    a.rig.stick(Source::touch, 0, 0, 1);
    a.go(1.5f);
    a.rig.stick(Source::touch, 0, 0, 0);
    a.begin(Move::brake);
    CHECK(a.go(1) < 1.3f);
    a.end(Move::brake);
    CHECK(a.go(1) < 0.9f);  // it sits up again
  }
}

TEST_CASE("fists land as fast as boxing games want them, knuckles first") {
  // The speed at the target, which way, and how far the fist came: The Thrill of the Fight takes 10 m/s for a full cross,
  // and little of a fist that moves across its knuckles.
  struct Blow { Move move; XrVector3f way; float speed; };
  for (const auto& [move, way, speed] : {Blow{Move::punch, {-0.3f, 0.2f, -0.93f}, 7.5f}, Blow{Move::jab, {-0.25f, 0.2f, -0.94f}, 6.5f}, Blow{Move::hook, {-1, 0, -0.1f}, 9}, Blow{Move::uppercut, {-0.1f, 0.97f, -0.1f}, 7.5f}, Blow{Move::body_blow, {-1, 0, -0.1f}, 9}})
    for (const int hand : {0, 1}) for (const float rate : {72.f, 120.f}) {
      CAPTURE(movement(move).name);
      CAPTURE(hand);
      CAPTURE(rate);
      Player p;
      p.rate = rate;
      p.rig.set(Setting::stance, float(Stance::guard));
      p.run(1);
      p.begin(move, hand);
      float fastest = 0, leads = 0, came = 0;
      XrVector3f goes{}, last = p.at(hand);
      for (float t = 0; t < 0.35f; t += 1 / rate) {
        p.step();
        const auto at = p.at(hand), moved = (at - last) * rate;
        came += length(at - last);
        last = at;
        if (length(moved) <= fastest || dot(moved, way) < 0) continue;
        fastest = length(moved);
        goes = normalized(moved);
        const auto points = forward(p.hand(hand).aim.orientation);
        leads = dot(goes, {hand ? points.x : -points.x, points.y, points.z});
      }
      CHECK(fastest > speed);
      CHECK(fastest < 13);
      CHECK(dot(goes, normalized(way)) > 0.85f);
      CHECK(leads > 0.75f);
      CHECK(came > 0.6f);
      CHECK(p.hand(hand).trigger == 0);
    }
}

TEST_CASE("a stab goes along the blade, and a blow from above comes down edge first") {
  for (const float up : {0.f, 45.f, 60.f}) for (const int hand : {0, 1}) {
    CAPTURE(up);
    CAPTURE(hand);
    for (const auto move : {Move::stab, Move::chop}) {
      Player p;
      p.rig.set(Setting::blade_up, up);
      p.run(1);
      p.begin(move, hand);
      p.run(move == Move::stab ? 0.13f : 0.25f);
      p.end(move);
      float fastest = 0, right = 0;
      auto tip = p.hand(hand).grip.position + blade(p.hand(hand), up);
      for (float t = 0; t < 0.4f; t += 1 / p.rate) {
        p.step();
        const auto points = blade(p.hand(hand), up), now = p.hand(hand).grip.position + points, moved = (now - tip) * p.rate;
        tip = now;
        if (points.z > -0.8f || length(moved) < fastest) continue;
        fastest = length(moved);
        right = dot(normalized(moved), move == Move::stab ? points : edge(p.hand(hand), up));
      }
      CHECK(fastest > (move == Move::stab ? 5 : 14));
      CHECK(right > 0.9f);
    }
    // It stays raised for as long as the button is held.
    Player p;
    p.rig.set(Setting::blade_up, up);
    p.run(1);
    p.begin(Move::chop, hand);
    p.run(1);
    CHECK(p.at(hand).y > 0.2f);
    CHECK(blade(p.hand(hand), up).y > 0.7f);
  }
}

TEST_CASE("what a movement throws flies ahead, the longer it was held the faster") {
  struct Way { Move move; float least, most, up; };
  for (const auto& [move, least, most, up] : {Way{Move::underarm, 1.8f, 7, 0.1f}, Way{Move::toss, 1.8f, 7, 0.5f}, Way{Move::dart, 1.8f, 7, 0.1f}, Way{Move::disc, 2, 8, 0}, Way{Move::basket, 2, 7, 0.6f}}) {
    CAPTURE(movement(move).name);
    float before = 0;
    for (const float held : {0.f, 1.6f}) {
      Player p;
      p.rig.button(Source::touch, Button::right_grip, 1);
      p.run(1);
      p.begin(move);
      p.run(held);
      CHECK(p.hand().squeeze == 1);
      p.end(move);
      std::deque<XrVector3f> places{p.hand().grip.position};
      bool open = false;
      for (float t = 0; t < 1.6f && !open; t += 1 / p.rate) {
        p.step();
        places.push_front(p.hand().grip.position);
        open = p.hand().squeeze == 0;
      }
      REQUIRE(open);
      const auto mean = (places[0] - places[4]) * (p.rate / 4);  // as kits measure it
      const float speed = length(mean);
      CHECK(speed > least);
      CHECK(speed < most);
      CHECK(speed > before * 1.3f);
      before = speed;
      CHECK(normalized(mean).z < (up > 0.4f ? -0.45f : -0.8f));
      CHECK(normalized(mean).y > up - 0.35f);
      p.run(1);
      CHECK(p.hand().squeeze == 0);  // the controls let go, too
    }
  }
}

TEST_CASE("a racket meets the ball with its face") {
  for (const auto move : {Move::forehand, Move::backhand, Move::smash, Move::serve}) for (const int hand : {0, 1}) {
    CAPTURE(movement(move).name);
    CAPTURE(hand);
    Player p;
    p.run(1);
    p.begin(move, hand);
    p.run(0.6f);
    p.end(move);
    float fastest = 0, square = 0;
    auto last = p.at(hand);
    for (float t = 0; t < 1.5f; t += 1 / p.rate) {
      p.step();
      const auto at = p.at(hand), moved = (at - last) * p.rate;
      last = at;
      if (at.z > -0.25f || moved.z > 0 || length(moved) < fastest) continue;
      fastest = length(moved);
      auto palm = rotate(p.hand(hand).aim.orientation, {hand ? -1.f : 1.f, 0, 0});
      if (!hand) palm.x = -palm.x;
      square = std::abs(dot(normalized(moved), palm));
    }
    CHECK(fastest > 2.5f);
    CHECK(square > 0.85f);
  }
}

TEST_CASE("one swipe is one whole swing of the blade through the lane it was drawn in, as Beat Saber counts it") {
  for (const float rate : {60.f, 72.f, 120.f}) for (const float up : {0.f, 40.f}) for (const auto way : {XrVector2f{0, -1}, {0, 1}, {1, 0}, {-0.7f, -0.7f}}) for (const float leans : {0.f, 1.f}) {
    CAPTURE(rate);
    CAPTURE(up);
    CAPTURE(way.x);
    CAPTURE(way.y);
    Player p;
    p.rate = rate;
    p.rig.set(Setting::finger_holds, float(FingerHolds::swing));
    p.rig.set(Setting::blade_up, up);
    p.rig.lean(leans);
    p.run(1);
    CHECK(std::abs(p.hand().aim.position.x) > 1);  // it waits where nothing flies
    const XrVector3f line{0.6f, 1.33f, 0.05f}, goes{way.x, way.y, 0};
    p.rig.stroke(1, line.x, line.y, way.x, way.y);
    float before = 0, after = 0, crosses = 1, least = 1e9f, most = 0, was = 0;
    bool first = true;
    XrVector3f tip{};
    for (float t = 0; t < 0.2f; t += 1 / rate) {
      p.step();
      const auto points = blade(p.hand(), up), now = p.hand().grip.position + points;
      const float angle = std::atan2(dot(points, goes), -points.z) * 180 / kPi;
      if (std::abs(p.hand().aim.position.x) > 1) continue;
      if (!first && angle > was + 1) {
        const float speed = length(now - tip) * rate;
        least = std::min(least, speed);
        most = std::max(most, speed);
        if (was < 0) before = std::max(before, -was);
        if (angle > 0) after = std::max(after, angle);
        if (was < 0 && angle >= 0) {  // where it is straight ahead it goes through the middle of the line
          const float part = -was / (angle - was);
          const auto at = tip + (now - tip) * part - line, across = XrVector3f{at.x, at.y, 0} - goes * (at.x * goes.x + at.y * goes.y);
          crosses = length(across);
        }
      }
      first = false;
      was = angle;
      tip = now;
    }
    CHECK(before >= 100);
    CHECK(after >= 60);
    CHECK(crosses < 0.06f);
    CHECK(least > 2);
    CHECK(most < 100);
    CHECK(std::abs(p.run(0.5f).hands[1].aim.position.x) > 1);  // once, and back to where it waits
  }
}

TEST_CASE("a blade that goes round stops when it hit something, and after a while when it did not") {
  Player p;
  p.rig.set(Setting::finger_holds, float(FingerHolds::spin));
  p.run(1);
  const auto swings = [&](float seconds, float hit) {
    int rounds = 0;
    float was = -1;
    for (float t = 0; t < seconds; t += 1 / p.rate) {
      p.step();
      const float z = p.hand().aim.position.x > 1 ? 1 : blade(p.hand()).z;
      if (z < -0.5f && was > -0.5f) ++rounds;
      was = z;
      if (hit >= 0 && t >= hit && z < -0.5f) {
        CHECK(!p.rig.touched(1));  // no arm reaches for anything
        hit = -1;
      }
    }
    return rounds;
  };
  p.rig.stroke(1, 0.6f, 1.3f, 0, -1);
  p.rig.rest_blade(1);
  const int alone = swings(1, -1);
  CHECK(alone >= 3);
  CHECK(alone <= 5);
  p.rig.stroke(1, 0.6f, 1.3f, 0, -1);
  p.rig.rest_blade(1);
  CHECK(swings(1, 0.05f) <= 2);
  p.rig.stroke(1, 0.6f, 1.3f, 0, -1);
  CHECK(swings(1, -1) >= 7);  // the finger stays: a long row of blocks
  p.rig.rest_blade(1);
  p.run(0.5f);
  CHECK(p.hand().aim.position.x > 1);
  p.rig.stroke(1, 0.6f, 1.3f, 0, -1);
  p.run(0.03f);
  p.rig.tap(0, 0);  // a menu is clicked with the same hand
  p.run(0.1f);
  CHECK(length(p.hand().aim.position - p.s.head.position) < 0.45f);
}

TEST_CASE("a tap points the beam of the game's menus at its target, wherever that stands on the hand") {
  for (const float up : {0.f, 40.f, -15.f}) {
    Player p;
    p.rig.set(Setting::beam_up, up);
    p.rig.set(Setting::hand_tilt, 20);  // is for guns only
    p.run(1);
    const auto fov = p.rig.fov();
    p.rig.tap(0.4f, 0.3f);
    p.run(0.15f);
    CHECK(p.hand().trigger == 1);
    const auto aim = p.hand().aim, beam = XrPosef{multiply(aim.orientation, about_x(up * kPi / 180)), aim.position};
    const auto target = XrVector3f{0.4f * std::tan(fov.angleRight), 0.3f * std::tan(fov.angleUp), -1} * 5 + XrVector3f{0, 1.6f, 0};
    CHECK(distance_to_aim(beam, target) < 0.02f);
  }
}

TEST_CASE("the gun comes up to the eye, the other hand takes hold of it, and both follow the look") {
  Player p;
  p.rig.set(Setting::stance, float(Stance::gun));
  p.rig.set(Setting::focus, 15);
  p.rig.set(Setting::sights, 0.07f);
  p.run(1);
  CHECK(distance_to_aim(p.hand().aim, {0, 1.6f, -15}) < 0.02f);  // hits what is in the middle, also far away
  p.begin(Move::two_hands);
  auto s = p.run(0.5f);
  const auto holds = [&] {
    const auto to = s.hands[0].aim.position - s.hands[1].aim.position;
    CHECK(length(to) == doctest::Approx(0.3f).epsilon(0.03));
    CHECK(dot(normalized(to), forward(s.hands[1].aim.orientation)) > 0.999f);
    CHECK(s.hands[0].squeeze == 1);
  };
  holds();
  p.begin(Move::aim);
  p.rig.look(0.5f, 0.2f);
  s = p.run(0.5f);
  holds();
  const auto eye = [&] { return rotate(inverse(s.head.orientation), s.hands[1].grip.position - s.head.position); };
  CHECK(length(eye() - XrVector3f{0, -0.11f, -0.30f}) < 0.002f);  // a long gun comes to the shoulder
  CHECK(dot(forward(s.hands[1].aim.orientation), forward(s.head.orientation)) > 0.9999f);
  p.end(Move::two_hands);
  s = p.run(0.5f);
  CHECK(length(eye() - XrVector3f{0, -0.07f, -0.42f}) < 0.002f);
  CHECK(s.hands[0].squeeze == 0);
  p.end(Move::aim);
  CHECK(p.run(0.5f).hands[1].aim.position.y < 1.6f);
}

TEST_CASE("a hand goes back to what it held still for, unless that was let go meanwhile") {
  for (const bool let_go : {false, true}) {
    CAPTURE(let_go);
    Player p;
    p.run(1);
    p.begin(Move::aim);
    p.run(0.3f);
    p.begin(Move::hip);
    p.run(0.3f);
    CHECK(p.at().y < -0.6f);
    if (let_go) p.end(Move::aim);
    p.run(1.2f);
    CHECK((std::abs(p.at().x) < 0.01f) == !let_go);
    CHECK(p.hand().squeeze == 1);
  }
}

TEST_CASE("a reload takes a magazine from its pouch into the gun, with the trigger or the grip, and the slide is pulled") {
  for (const bool by_grip : {false, true}) for (const auto move : {Move::reload, Move::reload_vest, Move::rack, Move::bolt}) {
    CAPTURE(by_grip);
    CAPTURE(movement(move).name);
    Player p;
    p.rig.set(Setting::small_by, by_grip);
    p.rig.button(Source::touch, Button::right_grip, 1);
    p.run(1);
    const bool magazine = move == Move::reload || move == Move::reload_vest;
    const auto gun = p.hand().grip.position;
    p.begin(move);
    std::vector<std::pair<bool, XrVector3f>> changes;
    bool was = false;
    for (float t = 0; t < 2.2f; t += 1 / p.rate) {
      p.step();
      CHECK(p.hand().squeeze == 1);
      CHECK(length(p.hand().grip.position - gun) < 1e-3f);
      const auto& other = p.hand(0);
      const bool now = (magazine && !by_grip ? other.trigger : other.squeeze) > 0.5f;
      CHECK((magazine && !by_grip ? other.squeeze : other.trigger) == 0);  // never both: some games then take something else
      if (now != was) changes.push_back({now, changes.empty() && magazine ? p.at(0) : rotate(inverse(p.hand().aim.orientation), other.grip.position - p.hand().grip.position)});
      was = now;
    }
    REQUIRE(changes.size() == 2);
    const XrVector3f takes = move == Move::reload ? XrVector3f{0.21f, -0.60f, -0.01f} : move == Move::reload_vest ? XrVector3f{0.03f, -0.50f, -0.08f} : move == Move::rack ? XrVector3f{0, 0.07f, 0.01f} : XrVector3f{0.07f, 0.04f, -0.17f};
    const XrVector3f lets_go = magazine ? XrVector3f{0, -0.04f, -0.08f} : move == Move::rack ? XrVector3f{0, 0.07f, 0.16f} : XrVector3f{0.07f, 0.04f, -0.02f};
    CHECK(length(changes[0].second - takes) < 0.03f);
    CHECK(length(changes[1].second - lets_go) < 0.03f);
  }
}

TEST_CASE("a grenade comes from the chest, loses its pin and flies when the button is let go") {
  Player p;
  p.run(1);
  p.begin(Move::grenade);
  bool pin = false, taken = false;
  for (float t = 0; t < 1.3f; t += 1 / p.rate) {
    p.step();
    if (!taken && p.hand().trigger == 1) {
      taken = true;
      CHECK(length(p.hangs() - XrVector3f{0.115f, -0.30f, -0.04f}) < 0.02f);
    }
    pin |= p.hand(0).trigger == 1 && length(p.hand(0).grip.position - p.hand().grip.position) < 0.13f;
  }
  CHECK(pin);
  CHECK(p.hand(0).trigger == 0);
  CHECK(p.hand().trigger == 1);
  CHECK(p.at().z > 0.1f);
  p.end(Move::grenade);
  std::deque<XrVector3f> places;
  for (float t = 0; t < 1 && p.hand().trigger == 1; t += 1 / p.rate) places.push_front(p.step().hands[1].grip.position);
  REQUIRE(places.size() > 5);
  const auto thrown = (places[0] - places[4]) * (p.rate / 4);
  CHECK(length(thrown) > 4);
  CHECK(normalized(thrown).z < -0.9f);
  CHECK(thrown.y > 0);
}

TEST_CASE("the other hand keeps off the trigger of the gun it holds while a grenade is thrown") {
  Player p;
  p.rig.button(Source::touch, Button::right_grip, 1);
  p.run(1);
  const auto gun = p.hand().grip.position;
  p.begin(Move::grenade, 0);
  bool taken = false;
  for (float t = 0; t < 1.3f; t += 1 / p.rate) {
    p.step();
    taken |= p.hand(0).trigger == 1;
    CHECK(p.hand().trigger == 0);
    CHECK(p.hand().squeeze == 1);
    CHECK(length(p.hand().grip.position - gun) < 1e-3f);
  }
  CHECK(taken);
}

TEST_CASE("a trigger and a grip that a move has no use for go on as their buttons say") {
  Player p;
  p.run(1);
  p.rig.button(Source::touch, Button::right_trigger, 1);
  p.rig.button(Source::touch, Button::right_grip, 1);
  p.run(0.1f);
  p.begin(Move::aim);
  CHECK((p.run(0.4f).hands[1].trigger == 1 && p.hand().squeeze == 1));
  p.rig.button(Source::touch, Button::right_trigger, 0);
  CHECK((p.run(0.05f).hands[1].trigger == 0 && p.hand().squeeze == 1));
  p.rig.button(Source::touch, Button::right_trigger, 1);
  p.rig.button(Source::touch, Button::right_grip, 0);
  CHECK((p.run(0.05f).hands[1].trigger == 1 && p.hand().squeeze == 0));
}

TEST_CASE("a bow that is taken back is let down before the hand opens") {
  Player p;
  p.run(1);
  p.begin(Move::bow);
  p.run(1);
  const auto apart = [&] { return length(p.hand(0).aim.position - p.hand(1).aim.position); };
  CHECK(apart() > 0.65f);
  p.rig.cancel(Move::bow, 1);
  float closed = 1;
  for (float t = 0; t < 1; t += 1 / p.rate) {
    p.step();
    if (p.hand().trigger == 1) closed = apart();
  }
  CHECK(closed < 0.17f);
  CHECK(p.hand().trigger == 0);
}

TEST_CASE("nothing takes a hand away that is about to throw, and one can ask how long that is") {
  Player p;
  p.rig.button(Source::touch, Button::right_grip, 1);
  p.run(1);
  CHECK(p.rig.busy(Move::hip, 1) == 0);
  p.begin(Move::fling);
  p.run(0.5f);
  CHECK((p.rig.busy(Move::hip, 1) == 0 && !p.rig.goes(Move::fling)));  // it only waits for its button
  p.end(Move::fling);
  CHECK(p.rig.goes(Move::fling));
  const float busy = p.rig.busy(Move::hip, 1);
  CHECK((busy > 0.03f && busy < 0.6f));
  CHECK(p.rig.busy(Move::hip, 0) == 0);
  CHECK(p.rig.busy(Move::two_hands, 1) == 0);  // that needs the other one alone
  CHECK(p.rig.begin(Move::hip, 1) == 0);
  bool ahead = false;
  for (float t = 0; t < 0.6f; t += 1 / p.rate) {
    p.step();
    if (p.hand().squeeze == 0 && !ahead) {
      ahead = true;
      CHECK(p.at().z < -0.2f);  // it flew, and was not put into a pocket
      CHECK(t < busy + 0.06f);
    }
  }
  CHECK(ahead);
  CHECK((p.rig.busy(Move::hip, 1) == 0 && !p.rig.goes(Move::fling)));
  // A blow is done when it has landed, not when the hand is back.
  p.begin(Move::slash);
  p.run(0.1f);
  CHECK_FALSE(p.rig.goes(Move::slash));
  p.end(Move::slash);
  CHECK(p.rig.goes(Move::slash));
  float lasts = 0;
  while (p.rig.goes(Move::slash) && lasts < 2) {
    p.step();
    lasts += 1 / p.rate;
  }
  CHECK((lasts > 0.2f && lasts < 0.42f));
  p.run(1);
  // Blows of the tables, too: the last thing a hand does with its grip.
  p.begin(Move::hip);
  CHECK(p.rig.busy(Move::reload, 0) > 0.1f);
  p.run(1);
  CHECK(p.rig.busy(Move::reload, 0) == 0);
}

TEST_CASE("what the hand held still for goes on after a reach, a poke and a tap on the screen") {
  Player p;
  p.run(1);
  p.begin(Move::aim);
  p.run(0.5f);
  const auto aims = p.at();
  p.rig.reach(1, 0.3f, 0);
  CHECK(length(p.run(0.4f).hands[1].grip.position - p.s.head.position) > 0.7f);
  p.rig.let(1);
  p.run(0.6f);
  CHECK(length(p.at() - aims) < 0.01f);
  p.end(Move::aim);
  p.run(0.6f);
  p.begin(Move::wheel);
  const auto wheel = p.run(0.6f).hands[1].grip.position;
  p.rig.poke(0.2f, 0);
  CHECK(length(p.run(0.12f).hands[1].grip.position - wheel) > 0.1f);
  CHECK(length(p.run(1.5f).hands[1].grip.position - wheel) < 0.01f);
  p.rig.tap(0.2f, 0);
  bool clicked = false;
  for (float t = 0; t < 1; t += 1 / p.rate) clicked |= p.step().hands[1].trigger == 1;
  CHECK(clicked);
  CHECK(length(p.run(0.8f).hands[1].grip.position - wheel) < 0.01f);
}

TEST_CASE("a finger that pokes is the empty hand's") {
  Player p;
  p.rig.button(Source::touch, Button::right_grip, 1);
  p.run(1);
  p.rig.poke(0.4f, 0);
  bool left = false;
  for (float t = 0; t < 0.6f; t += 1 / p.rate) {
    p.step();
    left |= p.hand(0).pointing;
    CHECK((p.hand().squeeze == 1 && !p.hand().pointing));
  }
  CHECK(left);
  // With something in both, it keeps its hold.
  p.rig.button(Source::touch, Button::left_grip, 1);
  p.run(0.5f);
  p.rig.poke(0.4f, 0);
  for (float t = 0; t < 0.6f; t += 1 / p.rate) CHECK((p.step().hands[0].squeeze == 1 && p.hand().squeeze == 1));
}

TEST_CASE("two buttons for the head: the one that is still held counts") {
  Player p;
  p.run(1);
  p.begin(Move::lean, 0);
  p.run(0.3f);
  p.begin(Move::lean, 1);
  CHECK(p.run(0.4f).head.position.x > 0.3f);
  p.rig.end(Move::lean, 0, 0, 0);
  CHECK(p.run(0.4f).head.position.x > 0.3f);
  p.rig.end(Move::lean, 0, 0, 1);
  CHECK(std::abs(p.run(0.6f).head.position.x) < 0.01f);
  p.begin(Move::duck);
  const float low = p.run(0.5f).head.position.y;
  CHECK(low < 1.3f);
  p.begin(Move::lean, 0);
  p.run(0.5f);
  p.rig.end(Move::lean, 0, 0, 0);
  CHECK(p.run(0.8f).head.position.y == doctest::Approx(low).epsilon(0.01));
  // A blow from down there does not lift the head.
  p.begin(Move::body_blow);
  for (float t = 0; t < 1.2f; t += 1 / p.rate) CHECK(p.step().head.position.y < low + 0.02f);
  CHECK(p.run(0.3f).head.position.y == doctest::Approx(low).epsilon(0.01));
  p.end(Move::duck);
  CHECK(p.run(0.8f).head.position.y == doctest::Approx(1.6f).epsilon(0.01));
}

TEST_CASE("a throw that is taken back throws nothing, and a wheel and a stick turn as they are told") {
  Player p;
  p.rig.button(Source::touch, Button::right_grip, 1);
  p.run(1);
  p.begin(Move::fling);
  p.run(0.6f);
  p.rig.cancel(Move::fling);
  for (float t = 0; t < 1; t += 1 / p.rate) CHECK(p.step().hands[1].squeeze == 1);
  CHECK(p.at().z < -0.3f);

  Player q;
  q.run(1);
  q.begin(Move::wheel);
  auto s = q.run(0.5f);
  CHECK(s.hands[1].aim.position.x - s.hands[0].aim.position.x == doctest::Approx(0.34f).epsilon(0.02));
  CHECK(std::abs(s.hands[1].aim.position.y - s.hands[0].aim.position.y) < 0.01f);
  CHECK((s.hands[0].squeeze == 1 && s.hands[1].squeeze == 1));
  q.rig.guide(0.5f, 0);  // to the right: the right hand goes down
  s = q.run(0.4f);
  CHECK(s.hands[1].aim.position.y < s.hands[0].aim.position.y - 0.2f);
  q.end(Move::wheel);
  q.run(0.6f);
  CHECK(q.hand().squeeze == 0);
  q.rig.guide(0, 0);
  q.begin(Move::flight);
  const auto upright = q.run(0.5f).hands[1];
  q.rig.guide(0, 1);
  const auto ahead = q.run(0.5f).hands[1];
  CHECK(ahead.aim.position.z < upright.aim.position.z - 0.15f);
  CHECK(forward(ahead.aim.orientation).y < forward(upright.aim.orientation).y - 0.5f);
}

TEST_CASE("what a finger holds: the hand, a blade by its tip, or a gun that is there at once") {
  Player p;
  p.rig.set(Setting::finger_holds, float(FingerHolds::blade));
  p.rig.set(Setting::blade_up, 40);
  p.run(1);
  const auto fov = p.rig.fov();
  for (const auto at : {XrVector2f{0.5f, 0.4f}, {-0.6f, -0.5f}, {0, 0.8f}}) {
    p.rig.hold(1, at.x, at.y);
    p.run(0.4f);
    const auto points = blade(p.hand(), 40);
    const auto target = XrVector3f{at.x * std::tan(fov.angleRight), at.y * std::tan(fov.angleUp), -1} * 1.15f + p.s.head.position;
    const auto to = target - p.hand().aim.position;
    CHECK(length(to - points * dot(to, points)) < 0.02f);  // the finger is on the blade
    if (at.y > 0) CHECK(p.hand().aim.position.y < target.y);  // which is seen from its side
  }
  p.rig.set(Setting::finger_holds, float(FingerHolds::gun));
  p.rig.release(1);
  p.run(0.5f);
  p.rig.hold(1, 0.5f, 0.2f);
  p.run(0.03f);
  CHECK(distance_to_aim(p.hand().aim, XrVector3f{0.5f * std::tan(fov.angleRight), 0.2f * std::tan(fov.angleUp), -1} * 20 + p.s.head.position) < 0.3f);
}

TEST_CASE("the player walks in the made-up room and not through its walls") {
  Rig rig;
  Clock clock{rig};
  rig.set(Setting::left_stick, float(LeftStick::walk));
  rig.stick(Source::touch, 0, 0, 1);
  CHECK(clock.run(600).head.position.z < -5);
  rig.recenter();
  rig.set(Setting::sees_room, 2);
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

TEST_CASE("OpenSSL goes without its vector unit only where addresses are signed") {
  constexpr unsigned long kSigned = 1UL << 30, kAes = 1 << 3, kPmull = 1 << 4, kSha1 = 1 << 5, kSha256 = 1 << 6, kSha512 = 1 << 21, kVectors = 1 << 1;
  CHECK(openssl_capabilities(kVectors | kAes | kPmull | kSha1 | kSha256 | kSha512).empty());
  CHECK(openssl_capabilities(kSigned | kVectors | kAes | kPmull | kSha1 | kSha256 | kSha512) == "0x7c");
  CHECK(openssl_capabilities(kSigned | kVectors | kAes | kPmull | kSha1 | kSha256) == "0x3c");
  CHECK(openssl_capabilities(kSigned | kVectors) == "0x0");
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

TEST_CASE("a list of structures ends where a pointer leads nowhere") {
  const XrSpaceVelocity last{XR_TYPE_SPACE_VELOCITY, nullptr, 0, {}, {}};
  CHECK(leads_on(&last));
  CHECK(leads_on(reinterpret_cast<const void*>(0xb400'0073'1234'5670)));  // as Android marks what it hands out on ARM
  for (const std::uintptr_t nowhere : {0ull, 1ull, 0x3c5ull, 0xfff8ull, 0x7312'3456'71ull, 0x3f80'0000'3f80'0000ull, 0xffff'ffff'ffff'fff8ull}) CHECK_FALSE(leads_on(reinterpret_cast<const void*>(nowhere)));
}

TEST_CASE("files in the app's own folders are told from others") {
  const GameHomes homes{"com.maker.game", "/out/games/com.maker.game", "/data/user/0/app/games/com.maker.game/data", "/data/user/0/app/games/com.maker.game/lib"};
  for (const char* own : {"/data/user/0/app/games/com.maker.game/data/cache/app_resources_lib.jar", "/data/data/app/games/com.maker.game/data/files/x.dex", "/data/data/app/made123.dex",
                          "/out/games/com.maker.game/files/mod.dex"})
    CHECK(is_own(homes, own));
  for (const char* other : {"/data/user/10/app/games/com.maker.game/data/files/x.dex", "/data/user/0/app2/x.jar", "/data/user/0", "/data/user/", "/data/data/", "/data/local/tmp/x.dex",
                            "/out/games/com.maker.game2/files/x.jar", "/out/games/com.maker.game", "x.jar", ""})
    CHECK_FALSE(is_own(homes, other));
  CHECK_FALSE(is_own(homes, nullptr));
  CHECK_FALSE(is_own({}, "/x.jar"));
  CHECK_FALSE(is_own({}, "/data/data/app/x.jar"));
  // A phone's second user has a folder of its own.
  CHECK(is_own({"com.maker.game", "", "/data/user/150/app/games/com.maker.game/data", ""}, "/data/user/150/app/x.dex"));

  // How busy the processors are, as the phone's own page says it: the sum first, then each.
  std::istringstream load(processors_load(12'345, 8));
  long long sums[9]{}, idle[9]{};
  std::string line;
  for (int i = 0; i < 9; ++i) {
    std::string name;
    long long part[10];
    CHECK((load >> name && name == (i ? "cpu" + std::to_string(i - 1) : "cpu")));
    for (auto& one : part) load >> one, sums[i] += one;
    idle[i] = part[3];
  }
  CHECK(sums[0] == 8 * 12'345LL);
  CHECK((sums[1] == 12'345 && sums[8] == 12'345 && idle[1] > sums[1] / 2));
  CHECK((load >> line && line == "intr"));
}
