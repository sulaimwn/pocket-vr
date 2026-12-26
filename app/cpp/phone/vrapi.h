// SPDX-License-Identifier: GPL-3.0-or-later
// Quest's VR system before OpenXR, VrApi, as games know it: the shapes of what
// they pass and the numbers they use, written down anew. None of its maker's
// code or files is here. What games do with it was learnt from Venture
// (github.com/Villagers654/Venture, GPL-3.0).
#pragma once
#include <jni.h>
#include <openxr/openxr.h>

#include <cstddef>
#include <cstdint>

namespace flat::vrapi {
struct Mobile;     // a game in VR mode; it only holds on to the pointer
struct Chain;  // the same for its images

struct Java { JavaVM* vm; JNIEnv* env; jobject activity; };
struct Vec2 { float x, y; };
struct Vec4 { float x, y, z, w; };
struct Matrix { float m[4][4]; };  // rows first
struct Rect { float x, y, width, height; };

enum Result : std::int32_t {
  kSuccess = 0, kNoBoundary = 1001, kNoEvent = 1002,
  kInvalid = -1005, kNoDevice = -1051, kUnsupported = -1052,
};

struct Init { std::int32_t type, product, major, minor, patch, graphics; Java java; };
inline constexpr std::int32_t kVulkan = 0x40100;
struct Mode { std::int32_t type; std::uint32_t flags; Java java; std::uint64_t display, window, context; };
inline constexpr std::int32_t kModeVulkan = 5;  // else 2
struct ModeVulkan { Mode mode; std::uint64_t queue; };
struct SystemVulkan { void *instance, *physical, *device; };

struct Motion {
  XrPosef pose;
  XrVector3f angular, linear, angular_change, linear_change;
  double time, ahead;
};
// The first three bits are for the head, all four for a hand.
inline constexpr std::uint32_t kTracked = 1 | 2 | 4 | 8, kWorn = 128;
struct Tracking { std::uint32_t status; Motion head; };
struct Eyes { std::uint32_t status; Motion head; struct { Matrix projection, view; } eye[2]; };

struct Create {
  std::int64_t format;
  std::int32_t width, height, levels, faces, layers, count;
  std::uint64_t flags, usage;
};
struct Sampler { std::int32_t min, mag, wrap_s, wrap_t; float border[4], anisotropy; };

// --- Layers. A ray of the eye, by the tangents of its angles (x, y, -1, 1), times
// `rays` is a point of the layer.
enum LayerType { kPicture = 1, kCylinder = 3, kCube = 4, kSphere = 5, kIcon = 6, kPlacedSphere = 10, kFlat = 17 };
inline constexpr std::uint32_t kWithHead = 4;  // it does not stay behind when the head turns
enum Blend { kZero, kOne, kAlpha, kOneMinusAlpha = 5 };
struct Layer {
  std::int32_t type;
  std::uint32_t flags;
  Vec4 color;
  std::int32_t source, destination;
  void* reserved;
};
struct Picture { Layer layer; Motion head; struct { Chain* chain; std::int32_t index; Matrix rays; Rect rect; } eye[2]; };
struct Curved { Layer layer; Motion head; struct { Chain* chain; std::int32_t index; Matrix rays; Rect rect; Matrix place; } eye[2]; };
struct Sphere { Layer layer; Motion head; Matrix rays; struct { Chain* chain; std::int32_t index; Rect rect; Matrix place; } eye[2]; };
struct Cube { Layer layer; Motion head; Matrix rays; XrVector3f offset; struct { Chain* chain; std::int32_t index; } eye[2]; };
struct Icon { Layer layer; float speed, scale; Chain* chain; std::int32_t index; };
struct Frame {
  std::uint32_t flags, interval;
  std::uint64_t index;
  double time;
  std::uint64_t fence;
  std::uint32_t count;
  const Layer* const* layers;
};
// The first form of it, which every layer was a picture in.
struct OldLayer {
  struct { Chain *chain, *depth; std::int32_t index; Matrix rays; Rect rect; Motion head; std::uint64_t fence; } eye[2];
  float speed, scale, color;
  std::uint32_t padding;
  std::int32_t source, destination, flags;
};
struct OldFrame {
  std::int32_t type;
  OldLayer layers[4];
  std::int32_t count, flags;
  std::int64_t index;
  std::int32_t interval, latency;
  Matrix reserved;
  std::uint64_t reserved1;
  std::int32_t cpu, gpu, main_thread, render_thread;
  Java java;
};

// --- Controllers
struct Device { std::uint32_t type, id; };
inline constexpr std::uint32_t kController = 4;  // the type; left is id 1, right 2
struct Capabilities {
  Device device;
  std::uint32_t can, buttons;
  std::uint16_t pad_x, pad_y;
  float pad_width, pad_height;
  std::uint32_t shake_samples, shake_milliseconds, touches, reserved[2];
};
enum : std::uint32_t {
  kTurns = 1, kMoves = 2, kLeft = 4, kRight = 8, kGoModel = 0x10, kTriggerValue = 0x40, kGripValue = 0x80, kShakes = 0x200, kShakesInSteps = 0x400,
  kHasPad = 0x1000, kHasStick = 0x2000, kTouchModel = 0x4000,
};
enum : std::uint32_t {
  kA = 1, kB = 2, kX = 0x100, kY = 0x200, kMenu = 0x100000, kBack = 0x200000, kGrip = 0x4000000, kTrigger = 0x20000000, kStick = 0x80000000,
  kRightThumb = 4, kLeftThumb = 0x400,
};
enum : std::uint32_t {
  kTouchA = 1, kTouchB = 2, kTouchX = 4, kTouchY = 8, kTouchStick = 0x20, kTouchTrigger = 0x40, kThumbUp = 0x100, kPoints = 0x200,
  kTouchRest = 0x1000, kTouchLeftRest = 0x2000, kTouchRightRest = 0x4000,
};
struct State { std::uint32_t type; double time; };
struct Controller {
  State state;
  std::uint32_t buttons, pad_touched;
  Vec2 pad;
  std::uint8_t battery, recentered;
  std::uint16_t reserved;
  float trigger, grip;
  std::uint32_t touches, reserved1;
  Vec2 stick, raw_stick;
};

// --- Bare hands
inline constexpr std::uint32_t kHand = 32;  // the type; left is id 3, right 4
inline constexpr std::uint32_t kHandVersion = 0xdf000001;
struct HandCapabilities { Device device; std::uint32_t can, fingers; };
struct HandInput {
  State state;
  float pinch[4];  // of the index to the little finger
  XrPosef pointer;
  std::uint32_t status;
};
enum : std::uint32_t { kPointerValid = 2, kIndexPinches = 4, kBetterHand = 0x80, kMenuPinched = 0x100 };
struct HandHeader { std::uint32_t version; double reserved; };
struct HandPose {
  HandHeader header;
  std::int32_t tracked;
  XrPosef root;
  XrQuaternionf turns[24];  // of the bones, each from its parent
  double wanted_time, seen_time;
  float sure, scale, fingers_sure[5];
};
struct HandCapsule { std::int16_t bone; XrVector3f ends[2]; float radius; };
struct HandSkeleton {
  std::uint32_t version, bones, capsules, reserved[5];
  XrPosef poses[24];
  std::int16_t parents[24];
  HandCapsule capsule[19];
};
struct HandSurface {
  std::uint32_t version, vertices, indices, reserved[13];
  XrVector3f position[3000];
  std::int16_t index[18000];
  XrVector3f normal[3000];
  Vec2 uv[3000];
  std::int16_t bones[3000][4];
  Vec4 weights[3000];
};

struct Shaking { double time; std::uint32_t count; bool last; const std::uint8_t* strengths; };
struct Wall { XrVector3f closest, normal; float distance; bool near; };
struct Color { std::int32_t space; std::uint32_t reserved; };
struct Event { std::int32_t type; };
enum EventType { kNothing, kVisible = 2, kHidden, kFocused, kUnfocused };

#if __LP64__
static_assert(sizeof(Init) == 48 && sizeof(Mode) == 56 && offsetof(ModeVulkan, queue) == 56);
static_assert(sizeof(Motion) == 96 && sizeof(Tracking) == 104 && sizeof(Eyes) == 360 && sizeof(Create) == 48);
static_assert(sizeof(Layer) == 40 && sizeof(Picture) == 328 && sizeof(Curved) == 456 && sizeof(Sphere) == 392 && sizeof(Cube) == 248 && sizeof(Icon) == 64);
static_assert(sizeof(Frame) == 48 && sizeof(OldLayer) == 448 && sizeof(OldFrame) == 1936 && offsetof(OldFrame, layers) == 8);
static_assert(sizeof(HandInput) == 64 && sizeof(HandPose) == 480 && sizeof(HandSkeleton) == 1360 && sizeof(HandSurface) == 204064);
static_assert(sizeof(Capabilities) == 48 && sizeof(Controller) == 72 && sizeof(Sampler) == 36);
#endif
}  // namespace flat::vrapi
