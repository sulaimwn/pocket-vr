// SPDX-License-Identifier: GPL-3.0-or-later
// The headset and controllers a phone stands in for (src/phone/rig.h).
#include "phone/components.h"
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/rig.h"

#include <doctest/doctest.h>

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
