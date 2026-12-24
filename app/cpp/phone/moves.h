// SPDX-License-Identifier: GPL-3.0-or-later
// The movements of hands and head that a button plays, as key points a few
// tenths of a second apart (moves.cpp). The rig goes through them (rig.cpp). No
// Android here, so they are tested on any host.
#pragma once
#include <openxr/openxr.h>

#include <cstdint>
#include <span>
#include <string_view>

namespace flat::phone {
// Java knows them by their names (moves.cpp, Doing.java).
enum class Move {
  // Those whose way depends on more than time have code of their own (Rig::perform).
  fling,   // drawn back while the button is held, then thrown: what the hand holds flies off
  slash,   // raised while it is held, then swung across the view
  punch,   // at once
  block,   // both hands before the face while it is held
  bow,     // one hand holds the bow out, the other draws the string while it is held, then lets go
  wheel,   // both hands hold a steering wheel, which guide() turns
  flight,  // one hand holds the stick of a plane, which guide() tilts
  // Those that last until end().
  crouch, lie, look_back,
  // Done at once.
  about_face,
  // The rest are tables. Of the head:
  lean, duck, weave, jump, nod, shake_head,
  // Guns.
  aim, two_hands, reload, reload_vest, gun_belt, rack, bolt, pump, tip_down, grenade, shake_off,
  // Something out of its place on the body, or back into it.
  hip, other_hip, belt, chest, shoulder, other_shoulder, back, floor,
  // Fists.
  jab, hook, uppercut, body_blow, flurry,
  // Blades.
  stab, chop, spin, fend, shield,
  // Throws and strokes.
  underarm, toss, dart, disc, forehand, backhand, smash, serve, putt, golf, bat, basket, cast, reel, rod_up,
  // Magic.
  fireball, force_push, blast, circles, to_me,
  // Arms that carry the player.
  leap, launch, spring, wall, climb, pull_up, brake, tag, haul, hang, pinch, corner, swim,
  // Things.
  mouth, drink, head, ear, watch, turn_key, crank, lever, push,
  // Others.
  wave, thumb, point, clap, high_five, fist_bump, shake_hands, salute, shrug, cheer, dance, t_pose,
  count
};

// What a key point is measured from. x goes to the hand's own side, y up and z back.
enum class Anchor : std::uint8_t {
  view,    // the eyes, and turns with them
  rest,    // where the hand rests when it has nothing to do
  sights,  // the same, as far below as a gun's sights are above the hand
  body,    // the eyes, but upright: what hangs on the player stays there while they look up and down
  ground,  // where the player looked on the floor when the move began, no further than an arm reaches; y is from the floor
  partner  // the other hand, along where it points
};
enum class Hold : std::uint8_t {
  buttons,  // as the buttons say
  began,    // as it was when the move began
  open, closed,
  change,   // open if it held something when the move began, closed if not
  fist      // closed if it is a bare hand
};
struct Key {
  float time;                       // seconds from the start
  XrVector3f at;                    // metres, of the palm
  XrVector3f to{0, 0, -1};          // where the hand points
  Anchor space = Anchor::view;
  bool passes = false;              // it goes on through it; otherwise it comes to rest there
  bool even = false;                // it goes there in a straight line and at one speed, from the first moment on
  XrVector3f palm{};                // where the open palm faces; without, it is upright and faces the other hand
  Hold grip = Hold::began, trigger = Hold::began;  // from here on
  Hold small = Hold::began;         // one of the two: that which the game takes small things with
};
struct HeadKey {
  float time;
  float side = 0, up = 0, back = 0;        // metres; side: to that of the hand, 1 is as far as the player leans
  float yaw = 0, pitch = 0, roll = 0;      // degrees: left, up, and to the shoulder of the hand
  bool passes = false;
};
enum class Fingers : std::uint8_t { usual, thumb, point };

struct Movement {
  std::string_view name;
  std::span<const Key> lead{}, other{};  // of the hand that makes it, and the other one; none: that hand is free
  std::span<const HeadKey> head{};
  float waits = -1;    // there it waits while the button is held; without, it goes through at once
  float repeats = -1;  // or goes back to there
  float least = 0;     // seconds it waits at least
  float charge = 0;    // seconds of holding to its full speed; 0: it is always that fast
  bool strikes = false;  // it goes where the player looked when it was let go
  Fingers fingers = Fingers::usual;
  XrVector3f cuts{};     // of a blade: `to` is where that points, and its edge goes this way where it is straight ahead
};
const Movement& movement(Move move);
Move move_named(std::string_view name);  // Move::count for none

// Where a hand is and how it is turned: it points along -Z, its thumb's side is +Y. As a speed: the change of these numbers.
struct Spot {
  XrVector3f at{};
  XrQuaternionf turned{0, 0, 0, 1};
};
// `now` seconds after it left `from`, `seconds` before it is at `to`; it leaves and arrives at these speeds, a second.
Spot between(Spot from, Spot to, Spot leaves, Spot arrives, float seconds, float now);
HeadKey head_at(std::span<const HeadKey> keys, float time);
float ends(const Movement& move);  // the time of its last key
}  // namespace flat::phone
