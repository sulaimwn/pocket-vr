// SPDX-License-Identifier: GPL-3.0-or-later
// The headset and the two controllers a phone stands in for: what the touch
// controls, a gamepad and the phone's gyroscope do to them. No Android here, so
// it is tested on any host.
//
// Poses are in the stage: the floor is y = 0 and the player starts at its
// centre, looking along -Z.
#pragma once
#include "phone/moves.h"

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
  sees_room,      // what the game is told of the player's room: 0 nothing, 1 that there are cameras to see it (extras.cpp), 2 its walls and furniture, too (scene.cpp), 3 and to begin there
  headset,        // which one the game is told it is on: 1, 2, 3 for these Quests, 4 for the 3S, 5 for the Pro, 6 for the Oculus Go
  remote,         // 1: instead of two controllers there is the one of Gear VR and Oculus Go (vrapi.cpp)
  throw_strength, // times the usual speed of a throw
  takes_arrow,    // 1: the bow's string hand first takes an arrow from the player's back
  crouch_to,      // how high the eyes of someone who crouches are, of their full height
  lean_by,        // metres to the side
  focus,          // metres ahead, where the lines of both resting hands meet: a gun in one of them hits what is there
  stance,         // how the hands rest: a Stance
  finger_holds,   // what a finger that holds a hand moves: a FingerHolds
  hand_tilt,      // degrees that both hands point higher than they would: games fix their guns differently to them
  sights,         // metres from the hand up to the sights of what it aims with
  main_hand,      // the player's better one: 0 left, 1 right
  blade_up,       // degrees that a blade stands above the line the hand points along
  beam_up,        // and the beam that a game's menus are clicked with
  small_by,       // what the game takes magazines, pins and the like with: 0 the trigger, 1 the grip
  marks,          // 1: the game marks places in the room, whatever it is told of that (scene.cpp)
  count
};

enum class LeftStick {
  game,  // the game reads it
  walk,  // it walks the player through the room
  arms   // the arms push the player along the floor, for games that move by the hands; a click jumps
};

enum class Stance {
  relaxed,  // before the chest, pointing ahead
  guard,    // fists before the chin
  blades,   // low, with what they hold pointing up and ahead
  gun       // the main hand closer to the middle of the view, the other one out of the way
};
enum class FingerHolds {
  hand,   // the hand: it is on the line of sight through the finger, and points along it
  blade,  // the tip of what the hand holds, from below: a blade is seen, and swings as the finger does
  swing,  // nothing: each stroke of it is one whole swing of a blade (stroke())
  spin,   // the same, but the blade goes round until it hits something
  gun     // the hand, which is there at once: a touch is a shot
};

struct HandState {
  XrPosef grip, aim;
  XrVector3f linear{}, angular{};
  float trigger = 0, squeeze = 0;
  XrVector2f stick{};
  bool primary = false, secondary = false, stick_click = false, menu = false;  // primary: X or A
  bool pointing = false;  // it is pressing something: a bare hand stretches a finger for that
  bool thumb_up = false;  // the thumb rests on nothing though the hand is closed
};
struct RigState {
  XrPosef head;
  XrVector3f linear{}, angular{};
  std::array<HandState, 2> hands;  // left, right
  XrVector3f feet{};               // where the player stands, whatever the head leans to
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
  // Movements a finger on a screen cannot make (moves.h). A button begins one and ends it; where
  // the player looks is where it goes. `hand` makes the move, or in one of both hands leads it:
  // throws, strikes, draws the string. For the head it is the side to go to.
  // Both return which hands are open after it and closed after it that were not: 1 and 2 for
  // the left and the right one that opens, 4 and 8 for those that close.
  int begin(Move move, int hand);
  // A throw of something is never cut short: the hand makes no other move until it is open.
  // The button is let go. A slash goes the way (x, y) of the screen, y up, and without one
  // to and fro in turn. Without a hand, whichever began it.
  int end(Move move, float x, float y, int hand = -1);
  // As if it had not begun: nothing is thrown, and the hands keep what they hold. A bow is let down first.
  void cancel(Move move, int hand = -1);
  // Seconds until a hand that this move needs (or this hand alone, without one) has done what it is at: an object thrown,
  // a magazine put in. Until then nothing else may have it.
  float busy(Move move, int hand) const;
  // Whether this move, which was let go or ends by itself, is not done yet. On the way back to its rest the hand is.
  bool goes(Move move) const;
  // Seconds of holding it until it is as strong as it gets; 0 for those that are always the same.
  float charges(Move move) const;
  // Every move ends here and now: nothing is thrown. Who crouches stays down.
  void drop();
  // Turns the steering wheel both hands hold: from -1, all the way left, to 1. Or tilts the stick
  // that one holds, with y forward.
  void guide(float x, float y);
  // A finger drew a stroke for the blade in this hand, (way_x, way_y) with y up: it swings that way
  // through the point x metres to the right of where the player stands and y above the floor. It
  // goes on for as long as the finger stays there, until rest().
  void stroke(int hand, float x, float y, float way_x, float way_y);
  void rest_blade(int hand);
  // Leans to a side as far as the phone is tilted, from -1 to 1.
  void lean(float side);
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
    XrVector3f position;              // from the eyes, after smoothing
    XrQuaternionf turned{0, 0, 0, 1};  // as of a Spot, in the view
    float lower = 0;                   // degrees that it points below what it holds
    float long_gun = 0;                // 1: the other hand holds it, too, so its sights are further from the hand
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
    float time = 0;                    // seconds in this step; in a table's move, since it began
    float held = 0, waited = 0;        // of a table's move: until the button was let go, and at the point where it waits
    float pace = 1;
    int leader = 0;                    // the hand that begin() was given
    bool second = false;               // the hand that holds the bow, or is the other one of a table
    bool lets_down = false;            // a bow that is not shot after all
    bool ended = false;                // the button is let go
    bool squeezed = false, pulled = false;  // grip and trigger, as the hand held on when it began
    bool opened = false;               // and has let go since
    float power = 0;                   // metres a second of a throw; metres a string is drawn
    XrVector2f way{};                  // of a slash
    bool planted = false;              // it began with the hand on the ground
    float heading = 0;                 // radians: where the player looked when it struck, seen from above
    float far = 0;                     // metres to the point of the floor the player looked at; how far a string is drawn now
    XrQuaternionf view{0, 0, 0, 1};    // of the head when it struck
    XrVector3f from{}, along{};        // in that view, from the eyes
    XrQuaternionf turned{0, 0, 0, 1};  // the hand when it began
  };
  struct HeadAct {
    bool active = false;
    Move move{};
    float time = 0, waited = 0, side = 1;
    bool ended = false;
  };
  // Where a move has the hand, from the eyes and in the view, and what it does to its buttons.
  struct Pose {
    XrVector3f position;
    XrQuaternionf turned;
    float follow;                      // 0: exactly there
    float squeeze, trigger;            // less than 0: as the buttons say
    Fingers fingers = Fingers::usual;
  };
  // A blade that a stroke swings: it turns round the hand, which goes along.
  struct Swing {
    bool on = false, held = false, hit = false;
    XrVector2f at{}, way{};
    float angle = 0, shown = 0, time = 0;  // degrees from straight ahead: next, and as the game saw it last; seconds
  };
  struct Tap {
    float x, y;
    std::int64_t start = 0, pressed = 0, released = 0;
    bool press_read = false, release_read = false;  // by the game
  };
  XrVector3f ray(float x, float y) const;  // from the eyes, unit length
  Spot rest(int hand) const;
  Spot in_view(XrVector3f from_eyes, XrVector3f points, XrVector3f up) const;  // of the stage's axes
  XrFovf fov_locked() const;
  float pressed(Button button) const;
  void stretch(int hand, float x, float y, bool pokes);
  bool start(Move move, int hand, bool second);
  Pose perform(Act& act, int hand, float dt);
  Pose follow(Act& act, int hand, float dt);              // through its table
  std::span<const Key> push(const Act& act, int hand);    // off the ground, away from where the player shall go
  bool by_arms() const { return LeftStick(int(settings_[std::size_t(Setting::left_stick)])) == LeftStick::arms; }
  Spot spot(const Key& key, const Act& act, int hand) const;  // from the eyes, along the stage's axes
  int after(const Act& act, int hand);                    // what the hand is at the end of its table, as begin() tells it
  float left(const Act& act, int hand) const;             // seconds until it opens or closes its hand for the last time
  void aside(int hand);                                   // what is held on goes on when the hand is free again
  std::span<const Key> keys(const Act& act, int hand) const;  // of its table, or those made for it
  HeadKey sway(float dt);
  bool closed(int hand, bool trigger) const;  // as the buttons say

  mutable std::mutex mutex_;
  float yaw_ = 0, pitch_ = 0, aspect_ = 2;
  XrVector3f feet_{};
  float height_;  // follows eye_height, or what is left of it
  bool crouches_ = false, lies_ = false, looks_back_ = false;
  float turning_ = 0;     // radians of a turn that is still to come
  float tilt_ = 0;
  XrVector2f guide_{};
  HeadAct head_act_, head_under_;  // the second was held before, and goes on under the first
  HeadKey sway_{};        // where the head is out of its place
  std::array<float, std::size_t(Setting::count)> settings_{};
  std::array<std::array<float, std::size_t(Button::count)>, std::size_t(Source::count)> buttons_{};
  struct Press { bool unread = false, let_go = false; };
  std::array<std::array<Press, std::size_t(Button::count)>, std::size_t(Source::count)> presses_{};
  std::array<std::array<XrVector2f, 2>, std::size_t(Source::count)> sticks_{};
  std::array<Hand, 2> hands_;
  std::array<Arm, 2> arms_;
  std::array<Swing, 2> swings_;
  std::array<Act, 2> acts_, under_;  // under_: what a hand was holding still for when another move came, and goes back to
  struct Spent { bool grip = false, trigger = false; };
  std::array<Spent, 2> spent_;  // held down still after the hand let go in a move: nothing until pressed again
  struct Wrist { XrQuaternionf wanted{0, 0, 0, 1}, now{0, 0, 0, 1}; };
  std::array<Wrist, 2> wrists_;
  float since_slash_ = 60;      // seconds
  bool slashes_back_ = false;
  std::array<std::array<Key, 6>, 2> made_{};  // the points of a move whose way depends on more than time
  std::deque<Tap> taps_;
  float stride_ = 0, ran_ = 0;  // of the running arms: where in their round they are, and for how many seconds
  bool leapt_ = false;          // the stick that jumps is still down
  std::int64_t last_ = 0;
  RigState state_;
};
}  // namespace flat::phone
