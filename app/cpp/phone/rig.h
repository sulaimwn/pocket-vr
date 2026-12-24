// SPDX-License-Identifier: GPL-3.0-or-later
// The headset and the two controllers a phone stands in for: what the touch
// controls, a gamepad and the phone's gyroscope do to them. No Android here, so
// it is tested on any host.
//
// Poses are in the stage: the floor is y = 0 and the player starts at its
// centre, looking along -Z.
#pragma once
#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <deque>
#include <mutex>

namespace flat::phone {
enum class Button {
  // The Java controls (PhoneControls.java) use the same numbers.
  left_trigger, right_trigger, left_grip, right_grip, x, y, a, b, left_stick, right_stick, menu, count
};
enum class Source { touch, gamepad, count };  // the furthest press of the two counts
enum class Setting {
  // PhoneRuntime.java's numbers.
  vertical_fov,   // degrees
  eye_height,     // metres above the floor
  reach,          // metres from the eyes to a hand that follows a finger
  left_stick,     // what the left stick does: a LeftStick
  refresh_rate,   // Hz
  arm_length,     // metres from the eyes to the hand of a straight arm (reach())
  bare_hands,     // 1: the controllers are put away (hands.h)
  sees_room,      // 1: the game needs a headset's cameras, and is told there are some (extras.cpp)
  headset,        // which one the game is told it is on: 1, 2, 3 for these Quests, 4 for the 3S, 5 for the Pro, 6 for the Oculus Go
  remote,         // 1: instead of two controllers there is the one of Gear VR and Oculus Go (vrapi.cpp)
  throw_strength, // times the usual speed of a throw
  takes_arrow,    // 1: the bow's string hand first takes an arrow from the player's back
  count
};

enum class LeftStick {
  game,  // the game reads it
  walk,  // it walks the player through the room
  arms   // the arms push the player along the floor, for games that move by the hands; a click jumps
};

// Movements of a whole arm that a finger on a screen cannot make. A button begins one
// and ends it; where the player looks is where it goes.
enum class Move {
  // The Java controls (PhoneControls.java) use the same numbers.
  fling,   // drawn back while the button is held, then thrown: what the hand holds flies off
  slash,   // raised while it is held, then swung across the view
  punch,   // at once
  block,   // both hands before the face while it is held
  bow,     // one hand holds the bow out, the other draws the string while it is held, then lets go
  count
};

struct HandState {
  XrPosef grip, aim;
  XrVector3f linear{}, angular{};
  float trigger = 0, squeeze = 0;
  XrVector2f stick{};
  bool primary = false, secondary = false, stick_click = false, menu = false;  // primary: X or A
  bool pointing = false;  // it is pressing something: a bare hand stretches a finger for that
};
struct RigState {
  XrPosef head;
  XrVector3f linear{}, angular{};
  std::array<HandState, 2> hands;  // left, right
};

class Rig {
 public:
  Rig();
  // Radians: positive yaw turns left, positive pitch looks up.
  void look(float yaw, float pitch);
  void button(Source source, Button button, float value);
  void stick(Source source, int hand, float x, float y);
  // A finger holds `hand` at a point of the screen, in [-1, 1] with y up. The
  // hand reaches along the line of sight through it; released, it returns.
  void hold(int hand, float x, float y);
  void release(int hand);
  // For games of climbing and of moving by the hands. The arm stretches along the
  // line of sight through a point of the screen until the game says the hand touched
  // something (its vibration) or the arm is straight. There the hand closes and
  // stays, wherever the player looks, and is moved by pull(): metres across and up
  // the view it began in.
  void reach(int hand, float x, float y);
  // The same with an open hand, which comes back by itself: it presses what is there.
  void poke(float x, float y);
  void pull(int hand, float across, float up);
  void let(int hand);
  // `hand` makes the move, or in one of both hands leads it: throws, strikes, draws the string.
  void begin(Move move, int hand);
  // A throw that is on its way is never cut short: the hand makes no other move until it is open.
  // The button is let go. A slash goes the way (x, y) of the screen, y up, and without one
  // to and fro in turn. The hands that open by it: 1 the left, 2 the right one.
  int end(Move move, float x, float y);
  // Every move ends here and now: nothing is thrown.
  void drop();
  // Turns the wrist of `hand` by these angles (radians) about the view's axes: right, up and
  // towards the player. It stays turned until straighten().
  void turn(int hand, float x, float y, float z);
  void straighten(int hand);
  // The game made this hand vibrate. True when that ended a reach.
  bool touched(int hand);
  // The right hand points at the screen point and pulls its trigger once.
  void tap(float x, float y);
  void recenter();
  void set(Setting setting, float value);
  float get(Setting setting) const;
  // Width over height of the screen the view fills.
  void set_aspect(float aspect);
  // The view's half angles, whose tangents have the screen's proportions.
  XrFovf fov() const;
  // Lets go of everything, as when the game loses the screen.
  void release_all();

  // The rig at `now` (nanoseconds, never going back).
  RigState advance(std::int64_t now);
  // The game has read the buttons advance() gave last. A press shorter than
  // the game's frame lasts until then.
  void buttons_read();

 private:
  struct Hand {
    bool held = false;
    float x = 0, y = 0;
    XrVector3f position, direction;  // from the eyes, after smoothing
    HandState state;
  };
  struct Arm {
    bool active = false, settled = false;  // settled: touching, or as far as it goes
    float length = 0;
    bool pokes = false;
    float rested = 0;                      // seconds since it settled
    XrQuaternionf view{0, 0, 0, 1};        // of the head when it began
    XrVector3f along{}, drag{};            // in the stage, from the eyes
  };
  struct Act {
    enum class Step { none, ready, strike } step = Step::none;
    Move move{};
    float time = 0;                    // seconds in this step
    bool second = false;               // the hand that holds the bow
    bool ended = false;                // the button is let go
    bool squeezed = false, pulled = false;  // grip and trigger, as the hand held on when it began
    bool opened = false;               // and has let go since
    float power = 0;                   // metres a second of a throw; metres a string is drawn
    XrVector2f way{}, by{};            // of a slash, and where the blade passes to be raised on another side
    bool swiped = false;
    XrQuaternionf view{0, 0, 0, 1};    // of the head when it struck
    XrVector3f from{}, along{};        // in that view, from the eyes
  };
  // Where a move has the hand, from the eyes and in the view, and what it does to its buttons.
  struct Pose {
    XrVector3f position, direction;
    float follow;                      // 0: exactly there
    float squeeze, trigger;            // less than 0: as the buttons say
  };
  struct Tap {
    float x, y;
    std::int64_t start = 0, pressed = 0, released = 0;
    bool press_read = false, release_read = false;  // by the game
  };
  XrVector3f ray(float x, float y) const;  // from the eyes, unit length
  XrFovf fov_locked() const;
  float pressed(Button button) const;
  void stretch(int hand, float x, float y, bool pokes);
  bool start(Move move, int hand, bool second);
  Pose perform(Act& act, int hand, float dt);
  bool closed(int hand, bool trigger) const;  // as the buttons say

  mutable std::mutex mutex_;
  float yaw_ = 0, pitch_ = 0, aspect_ = 2;
  XrVector3f feet_{};
  float height_;  // follows eye_height
  std::array<float, std::size_t(Setting::count)> settings_{};
  std::array<std::array<float, std::size_t(Button::count)>, std::size_t(Source::count)> buttons_{};
  struct Press { bool unread = false, let_go = false; };
  std::array<std::array<Press, std::size_t(Button::count)>, std::size_t(Source::count)> presses_{};
  std::array<std::array<XrVector2f, 2>, std::size_t(Source::count)> sticks_{};
  std::array<Hand, 2> hands_;
  std::array<Arm, 2> arms_;
  std::array<Act, 2> acts_;
  struct Spent { bool grip = false, trigger = false; };
  std::array<Spent, 2> spent_;  // held down still after the hand let go in a move: nothing until pressed again
  struct Wrist { XrQuaternionf wanted{0, 0, 0, 1}, now{0, 0, 0, 1}; };
  std::array<Wrist, 2> wrists_;
  float since_slash_ = 60;      // seconds
  bool slashes_back_ = false;
  std::deque<Tap> taps_;
  float stride_ = 0;    // of the running arms, in steps
  float jump_ = -1;     // seconds into a jump, or none
  std::int64_t last_ = 0;
  RigState state_;
};
}  // namespace flat::phone
