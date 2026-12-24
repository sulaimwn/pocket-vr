// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/room.h"

#include <string_view>

namespace flat::phone {
namespace {
constexpr float kHalf = 2.5f, kHigh = 2.6f;  // metres from the middle to a wall, and from the floor to the ceiling

// Lying, with y ahead for turn 0; and upright, facing back at the player.
XrPosef lying(Vec at, float turn = 0) { return {multiply(about_y(turn), about_x(-kPi / 2)), at}; }
XrPosef upright(Vec at, float turn = 0) { return {about_y(turn), at}; }
constexpr float kQuarter = kPi / 2;

// The furniture's boxes. What a game knows of it is in room_parts().
enum Paint {  // a small square of plain colour each, in the picture's last rows
  wood_top, wood_front, wood_side, dark_top, dark_front, dark_side, cloth_top, cloth_front, cloth_side, pale_top, pale_front,
  pale_side, leaf_top, leaf_front, leaf_side, clay_top, clay_front, clay_side, black, edge, paints
};
struct Box {
  Vec low, high;
  Paint top;  // the front's and the sides' follow it
};
constexpr Box kBoxes[]{
    // the table and its legs
    {{-0.70f, 0.70f, -1.70f}, {0.70f, 0.74f, -0.90f}, wood_top},
    {{-0.66f, 0, -1.66f}, {-0.60f, 0.70f, -1.60f}, wood_top},
    {{0.60f, 0, -1.66f}, {0.66f, 0.70f, -1.60f}, wood_top},
    {{-0.66f, 0, -1.00f}, {-0.60f, 0.70f, -0.94f}, wood_top},
    {{0.60f, 0, -1.00f}, {0.66f, 0.70f, -0.94f}, wood_top},
    // the couch: its seat, back and arms
    {{1.55f, 0.06f, -0.75f}, {2.25f, 0.45f, 0.95f}, cloth_top},
    {{2.25f, 0.06f, -0.75f}, {2.48f, 0.85f, 0.95f}, cloth_top},
    {{1.55f, 0.06f, -0.95f}, {2.48f, 0.62f, -0.75f}, cloth_top},
    {{1.55f, 0.06f, 0.95f}, {2.48f, 0.62f, 1.15f}, cloth_top},
    // the cupboard
    {{-2.48f, 0.05f, -1.60f}, {-2.03f, 0.97f, -0.40f}, dark_top},
    {{-2.49f, 0.97f, -1.63f}, {-2.00f, 1.00f, -0.37f}, wood_top},
    // the lamp: its foot, pole and shade
    {{-2.30f, 0, -2.30f}, {-2.04f, 0.03f, -2.04f}, dark_top},
    {{-2.185f, 0.03f, -2.185f}, {-2.155f, 1.25f, -2.155f}, dark_top},
    {{-2.33f, 1.25f, -2.33f}, {-2.01f, 1.55f, -2.01f}, pale_top},
    // the plant: its pot, stem and leaves
    {{2.02f, 0, -2.32f}, {2.30f, 0.32f, -2.04f}, clay_top},
    {{2.145f, 0.32f, -2.195f}, {2.175f, 0.50f, -2.165f}, dark_top},
    {{1.96f, 0.50f, -2.38f}, {2.36f, 0.78f, -1.98f}, leaf_top},
    {{2.05f, 0.78f, -2.29f}, {2.27f, 1.10f, -2.07f}, leaf_top},
};

// Where things are in the picture, in points: x, y, width, height.
struct Tile { int x, y, width, height; };
constexpr Tile kPlanks{0, 0, 256, 256}, kWall{256, 0, 128, 256}, kSky{384, 0, 128, 128}, kDoor{384, 128, 64, 128}, kWindow{0, 256, 128, 128},
    kArt{128, 256, 128, 128}, kScreen{256, 256, 128, 64}, kShadow{256, 320, 64, 64}, kPaints{0, 448, 512, 16};
constexpr int kPaint = 16;  // points on each side of a paint's square

// Half a point inside, so that a neighbour does not shine through at the edge.
Rect cut(const Tile& t) {
  constexpr float size = float(kRoomPicture);
  return {(t.x + 0.5f) / size, (t.y + t.height - 0.5f) / size, (t.x + t.width - 0.5f) / size, (t.y + 0.5f) / size};
}
Rect cut(int paint) {
  constexpr float size = float(kRoomPicture);
  const float x = (kPaints.x + paint * kPaint + kPaint / 2) / size, y = (kPaints.y + kPaint / 2) / size;
  return {x, y, x, y};
}

struct Colour { float r, g, b, a = 1; };
Colour operator*(Colour c, float k) { return {c.r * k, c.g * k, c.b * k, c.a}; }
Colour mix(Colour a, Colour b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
constexpr Colour hex(std::uint32_t c) { return {((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f}; }
float smooth(float from, float to, float x) {
  const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
  return t * t * (3 - 2 * t);
}
// The same for the same place: 0 to 1.
float chance(int x, int y) {
  auto n = std::uint32_t(x) * 374761393u + std::uint32_t(y) * 668265263u;
  n = (n ^ (n >> 13)) * 1274126177u;
  return float((n ^ (n >> 16)) & 0xffff) / 65535;
}
// Darker towards the corners of a room, where less light falls.
float corners(float s, float t) { return 0.82f + 0.18f * smooth(0, 0.22f, std::min({s, 1 - s, t, 1 - t})); }

constexpr Colour kPaintColours[paints]{hex(0xb98a5e), hex(0x9a6f49), hex(0x7f5a3a), hex(0x6d5140), hex(0x584033), hex(0x463328), hex(0x7d93a6),
                                       hex(0x647a8d), hex(0x516575), hex(0xfff3d8), hex(0xffe9bd), hex(0xf4d9a4), hex(0x7fae62), hex(0x5f9150),
                                       hex(0x4a7741), hex(0xc77f5c), hex(0xa96747), hex(0x8c5439), hex(0x15171a), hex(0xf2f0ea)};

Colour planks(float s, float t) {  // 1.25 m of floor each way, in eight boards
  const float across = s * 8;
  const int board = int(across), end = int(chance(board, 7) * 4);
  const float along = t * 4 + 0.25f * end;
  const int piece = int(along);
  const float grain = 0.04f * std::sin(40 * t + 9 * chance(board, piece) + 5 * std::sin(3 * across));
  const float gap = std::min({across - board, 1 - (across - board), 8 * std::min(along - piece, 1 - (along - piece))});
  return hex(0xa9805a) * ((0.88f + 0.2f * chance(board, piece & 3) + grain) * (0.72f + 0.28f * smooth(0, 0.06f, gap)));
}
Colour door(float s, float t) {
  if (std::min({s, 1 - s, t}) < 0.06f) return hex(0xe9e4da);  // its frame
  if (std::hypot((s - 0.84f) * 0.9f, (t - 0.53f) * 2.04f) < 0.035f) return hex(0xc9a557);
  const auto panel = [&](float top, float bottom) {
    const float in = std::min({s - 0.2f, 0.8f - s, (t - top) * 2, (bottom - t) * 2});
    return in < 0 ? 1.f : 0.86f + 0.1f * smooth(0, 0.05f, in);
  };
  return hex(0xcfc4b0) * std::min(panel(0.12f, 0.46f), panel(0.58f, 0.93f));
}
Colour window(float s, float t) {
  const float bar = std::min({s, 1 - s, t, 1 - t, std::abs(s - 0.5f) + 0.045f});
  if (bar < 0.065f) return hex(0xf4f1ea);
  const float hills = 0.68f + 0.05f * std::sin(7 * s) + 0.03f * std::sin(17 * s + 1);
  if (t > hills) return mix(hex(0x86ab6c), hex(0x5f8a52), (t - hills) * 3);
  return mix(hex(0x79b1e6), hex(0xdcebf7), t / 0.7f);
}
Colour art(float s, float t) {
  if (std::min({s, 1 - s, t, 1 - t}) < 0.05f) return hex(0x3a3029);
  if (std::min({s, 1 - s, t, 1 - t}) < 0.12f) return hex(0xf3efe6);
  if (std::hypot(s - 0.6f, t - 0.42f) < 0.12f) return hex(0xf6d06f);
  if (t > 0.62f + 0.05f * std::sin(9 * s)) return hex(0x355c7d);
  return mix(hex(0xc06c84), hex(0xf8b195), t);
}
Colour glass(float s, float t) {
  if (std::min({s, 1 - s, 0.5f * t, 0.5f * (1 - t)}) < 0.015f) return hex(0x0c0d0f);
  return mix(hex(0x23272e), hex(0x15181d), smooth(0.2f, 0.9f, 0.6f * s + 0.4f * t));
}

float clamped(float v) { return std::clamp(v, 0.f, 1.f); }
Colour in_table(Colour c, const RoomTable& t) {
  struct Between { std::size_t low, high; float share; };
  const auto between = [&](float v) {
    const float at = clamped(v) * float(t.size - 1);
    const auto low = std::size_t(at);
    return Between{low, std::min<std::size_t>(low + 1, t.size - 1), at - float(low)};
  };
  const auto r = between(c.r), g = between(c.g), b = between(c.b);
  const auto entry = [&](std::size_t x, std::size_t y, std::size_t z) {
    const auto* found = &t.colours[t.channels * (x + t.size * (y + t.size * z))];
    return Colour{found[0] / 255.f, found[1] / 255.f, found[2] / 255.f, t.channels == 4 ? found[3] / 255.f : 1};
  };
  const auto line = [&](std::size_t y, std::size_t z) { return mix(entry(r.low, y, z), entry(r.high, y, z), r.share); };
  const auto face = [&](std::size_t z) { return mix(line(g.low, z), line(g.high, z), g.share); };
  auto out = mix(face(b.low), face(b.high), b.share);
  out.a *= c.a;
  return out;
}
Colour as_wanted(Colour c, const RoomLook& look) {
  if (look.table) return mix(look.other ? in_table(c, *look.other) : c, in_table(c, *look.table), clamped(look.share));
  const float light = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
  if (look.maps_colour) {
    const auto& to = look.colour[std::size_t(clamped(light) * 255 + 0.5f)];
    return {to.r, to.g, to.b, to.a * c.a};
  }
  if (look.maps_light) {
    const float to = look.light[std::size_t(clamped(light) * 255 + 0.5f)] / 255.f;
    return {to, to, to, c.a};
  }
  const auto one = [&](float v) { return ((light + (v - light) * look.saturation) - 0.5f) * look.contrast + 0.5f + look.brightness / 100; };
  return {one(c.r), one(c.g), one(c.b), c.a};
}

// Whether `a` hides nothing of `b` from the eye: something flat lies between them, with the eye on b's side of it.
bool lies_behind(const Box& a, const Box& b, Vec eye) {
  const float al[]{a.low.x, a.low.y, a.low.z}, ah[]{a.high.x, a.high.y, a.high.z}, bl[]{b.low.x, b.low.y, b.low.z},
      bh[]{b.high.x, b.high.y, b.high.z}, e[]{eye.x, eye.y, eye.z};
  for (int i = 0; i < 3; ++i)
    if ((ah[i] <= bl[i] && e[i] >= ah[i]) || (al[i] >= bh[i] && e[i] <= al[i])) return true;
  return false;
}
}  // namespace

bool RoomLook::operator==(const RoomLook& other) const {
  const auto same = [](const XrColor4f& a, const XrColor4f& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
  return table == other.table && this->other == other.other && share == other.share && brightness == other.brightness && contrast == other.contrast && saturation == other.saturation && maps_light == other.maps_light &&
         maps_colour == other.maps_colour && (!maps_light || light == other.light) &&
         (!maps_colour || std::equal(colour.begin(), colour.end(), other.colour.begin(), same));
}

std::span<const Part> room_parts() {
  static const Part parts[]{
      {"FLOOR", lying({0, 0, 0}), {2 * kHalf, 2 * kHalf}},
      {"CEILING", {about_x(kQuarter), {0, kHigh, 0}}, {2 * kHalf, 2 * kHalf}},
      {"WALL_FACE", upright({0, kHigh / 2, -kHalf}), {2 * kHalf, kHigh}},
      {"WALL_FACE", upright({kHalf, kHigh / 2, 0}, -kQuarter), {2 * kHalf, kHigh}},
      {"WALL_FACE", upright({0, kHigh / 2, kHalf}, kPi), {2 * kHalf, kHigh}},
      {"WALL_FACE", upright({-kHalf, kHigh / 2, 0}, kQuarter), {2 * kHalf, kHigh}},
      {"DOOR_FRAME", upright({-1.2f, 1.02f, kHalf}, kPi), {0.9f, 2.04f}},
      {"WINDOW_FRAME", upright({0, 1.6f, -kHalf}), {1.6f, 1.2f}},
      {"WALL_ART", upright({kHalf, 1.6f, 0.1f}, -kQuarter), {0.8f, 0.8f}},
      {"TABLE", lying({0, 0.74f, -1.3f}), {1.4f, 0.8f}, 0.74f},
      {"COUCH", lying({2.015f, 0.45f, 0.1f}, -kQuarter), {2.1f, 0.93f}, 0.45f},
      {"STORAGE", lying({-2.245f, 1, -1}, kQuarter), {1.26f, 0.49f}, 1},
      {"SCREEN", lying({-2.46f, 1.95f, -1}, kQuarter), {1.2f, 0.08f}, 0.7f},
      {"LAMP", lying({-2.17f, 1.55f, -2.17f}), {0.32f, 0.32f}, 1.55f},
      {"PLANT", lying({2.16f, 1.1f, -2.18f}), {0.4f, 0.4f}, 1.1f},
  };
  return parts;
}

const RoomMesh& room_mesh() {
  static const RoomMesh mesh = [] {
    RoomMesh out;
    const auto side = [&](Vec a, Vec b, Vec c, Vec d) {
      const auto first = std::uint32_t(out.vertices.size());
      out.vertices.insert(out.vertices.end(), {a, b, c, d});
      out.indices.insert(out.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    };
    for (std::size_t i = 0; i < kFirstWall + kWalls; ++i) {
      const auto& part = room_parts()[i];
      const auto at = [&](float x, float y) { return compose(part.pose, {{0, 0, 0, 1}, {x * part.size.width / 2, y * part.size.height / 2, 0}}).position; };
      side(at(-1, -1), at(1, -1), at(1, 1), at(-1, 1));
    }
    for (const auto& b : kBoxes) {
      const auto l = b.low, h = b.high;
      side({l.x, h.y, h.z}, {h.x, h.y, h.z}, {h.x, h.y, l.z}, {l.x, h.y, l.z});
      side({l.x, l.y, l.z}, {h.x, l.y, l.z}, {h.x, l.y, h.z}, {l.x, l.y, h.z});
      side({l.x, l.y, h.z}, {h.x, l.y, h.z}, {h.x, h.y, h.z}, {l.x, h.y, h.z});
      side({h.x, l.y, l.z}, {l.x, l.y, l.z}, {l.x, h.y, l.z}, {h.x, h.y, l.z});
      side({h.x, l.y, h.z}, {h.x, l.y, l.z}, {h.x, h.y, l.z}, {h.x, h.y, h.z});
      side({l.x, l.y, l.z}, {l.x, l.y, h.z}, {l.x, h.y, h.z}, {l.x, h.y, l.z});
    }
    return out;
  }();
  return mesh;
}

namespace {
// The picture as it is painted, its colours not yet multiplied with how opaque they are.
std::vector<std::uint8_t> painted() {
  std::vector<std::uint8_t> picture(std::size_t(kRoomPicture) * kRoomPicture * 4);
  const auto paint = [&](const Tile& tile, auto&& colour) {
    for (int y = 0; y < tile.height; ++y)
      for (int x = 0; x < tile.width; ++x) {
        const Colour c = colour((x + 0.5f) / tile.width, (y + 0.5f) / tile.height);
        auto* out = &picture[4 * (std::size_t(tile.y + y) * kRoomPicture + std::size_t(tile.x + x))];
        const float all[]{c.r, c.g, c.b, c.a};
        for (int i = 0; i < 4; ++i) out[i] = std::uint8_t(clamped(all[i]) * 255 + 0.5f);
      }
  };
  paint(kPlanks, planks);
  paint(kWall, [](float s, float t) { return t > 0.965f ? hex(0xe4dfd4) * (0.9f + 0.1f * (t - 0.965f) / 0.035f) : hex(0xcdc9bf) * (corners(s, t) * (1.02f - 0.08f * t)); });
  paint(kSky, [](float s, float t) {  // the ceiling, with a lamp in it
    return mix(hex(0xfffbea), hex(0xdedbd3) * corners(s, t), smooth(0.05f, 0.1f, std::hypot(s - 0.5f, t - 0.5f)));
  });
  paint(kDoor, door);
  paint(kWindow, window);
  paint(kArt, art);
  paint(kScreen, glass);
  paint(kShadow, [](float s, float t) {
    const float edge = std::min({s, 1 - s, t, 1 - t});
    return Colour{0, 0, 0, 0.42f * smooth(0, 0.3f, edge)};
  });
  paint(kPaints, [](float s, float) { return kPaintColours[std::min(int(s * kPaints.width) / kPaint, paints - 1)]; });
  return picture;
}
}  // namespace

void paint_room(const RoomLook& look, std::uint8_t* rgba) {
  static const auto picture = painted();
  for (std::size_t i = 0; i < picture.size(); i += 4) {
    const auto* from = &picture[i];
    const auto c = as_wanted({from[0] / 255.f, from[1] / 255.f, from[2] / 255.f, from[3] / 255.f}, look);
    const float a = clamped(c.a), all[]{clamped(c.r) * a, clamped(c.g) * a, clamped(c.b) * a, a};
    for (int j = 0; j < 4; ++j) rgba[i + std::size_t(j)] = std::uint8_t(all[j] * 255 + 0.5f);
  }
}

std::vector<Corner> room_sides(const XrPosef& eye) {
  std::vector<Corner> out;
  const auto before = inverse(eye);
  const auto seen = [&](Vec p) { return compose(before, {{0, 0, 0, 1}, p}).position; };
  // A flat piece around `pose`, unless it is seen from behind.
  const auto piece = [&](const XrPosef& pose, XrExtent2Df size, const Rect& picture, int cells = 1) {
    if (dot(rotate(pose.orientation, {0, 0, 1}), eye.position - pose.position) <= 0) return;
    for (int j = 0; j < cells; ++j)
      for (int i = 0; i < cells; ++i) {
        const auto corner = [&](int s, int t) {
          const Vec at{(float(i + s) / float(cells) - 0.5f) * size.width, (float(j + t) / float(cells) - 0.5f) * size.height, 0};
          return Corner{seen(compose(pose, {{0, 0, 0, 1}, at}).position), s ? picture.right : picture.left, t ? picture.top : picture.bottom};
        };
        const auto a = corner(0, 0), b = corner(1, 0), c = corner(1, 1), d = corner(0, 1);
        out.insert(out.end(), {a, b, c, a, c, d});
      }
  };
  const auto parts = room_parts();
  piece(parts[kFloor].pose, parts[kFloor].size, cut(kPlanks), 4);
  piece(parts[kCeiling].pose, parts[kCeiling].size, cut(kSky));
  for (std::size_t i = kFirstWall; i < kFirstWall + kWalls; ++i) piece(parts[i].pose, parts[i].size, cut(kWall));
  for (const auto& part : parts.subspan(kFirstWall + kWalls)) {
    if (part.depth == 0) {
      const std::string_view label = part.label;
      piece(part.pose, part.size, cut(label == "DOOR_FRAME" ? kDoor : label == "WINDOW_FRAME" ? kWindow : kArt));
    } else if (std::string_view(part.label) == "SCREEN") {
      const auto front = compose(part.pose, {{0, 0, 0, 1}, {0, -part.size.height / 2, -part.depth / 2}}).position;
      piece(upright(front, kQuarter), {part.size.width, part.depth}, cut(kScreen));
    } else {  // its shadow on the floor
      auto below = part.pose;
      below.position.y = 0.002f;
      piece(below, {part.size.width + 0.35f, part.size.height + 0.35f}, cut(kShadow));
    }
  }

  // One that hides another is drawn after it.
  std::vector<const Box*> left;
  for (const auto& box : kBoxes) left.push_back(&box);
  while (!left.empty()) {
    auto next = std::ranges::find_if(left, [&](const Box* a) {
      return std::ranges::all_of(left, [&](const Box* b) { return a == b || lies_behind(*a, *b, eye.position); });
    });
    if (next == left.end()) next = left.begin();
    const auto& b = **next;
    const auto middle = (b.low + b.high) * 0.5f, size = b.high - b.low;
    piece(lying({middle.x, b.high.y, middle.z}), {size.x, size.z}, cut(b.top));
    piece({about_x(kQuarter), {middle.x, b.low.y, middle.z}}, {size.x, size.z}, cut(b.top + 2));
    piece(upright({middle.x, middle.y, b.high.z}), {size.x, size.y}, cut(b.top + 1));
    piece(upright({middle.x, middle.y, b.low.z}, kPi), {size.x, size.y}, cut(b.top + 1));
    piece(upright({b.high.x, middle.y, middle.z}, kQuarter), {size.z, size.y}, cut(b.top + 2));
    piece(upright({b.low.x, middle.y, middle.z}, -kQuarter), {size.z, size.y}, cut(b.top + 2));
    left.erase(next);
  }
  return out;
}

std::vector<Corner> seen_through(std::span<const Corner> sides, std::span<const Vec> holes) {
  std::vector<Corner> out, piece, cut;
  for (std::size_t h = 0; h + 2 < holes.size(); h += 3) {
    // Three planes through the eye and the hole's edges, facing inwards.
    std::array<Vec, 3> planes{cross(holes[h], holes[h + 1]), cross(holes[h + 1], holes[h + 2]), cross(holes[h + 2], holes[h])};
    const float turn = dot(planes[0], holes[h + 2]);
    if (std::abs(turn) < 1e-9f) continue;  // seen from its edge
    if (turn < 0) for (auto& plane : planes) plane = plane * -1;
    for (std::size_t i = 0; i + 2 < sides.size(); i += 3) {
      const auto beside = [&](const Vec& plane) { return dot(plane, sides[i].at) < 0 && dot(plane, sides[i + 1].at) < 0 && dot(plane, sides[i + 2].at) < 0; };
      if (std::ranges::any_of(planes, beside)) continue;
      piece.assign(sides.begin() + std::ptrdiff_t(i), sides.begin() + std::ptrdiff_t(i) + 3);
      for (const auto& plane : planes) {
        cut.clear();
        for (std::size_t k = 0; k < piece.size(); ++k) {
          const auto &a = piece[k], &b = piece[(k + 1) % piece.size()];
          const float in = dot(plane, a.at), next = dot(plane, b.at);
          if (in >= 0) cut.push_back(a);
          if ((in >= 0) != (next >= 0)) {
            const float s = in / (in - next);
            cut.push_back({a.at + (b.at - a.at) * s, a.u + (b.u - a.u) * s, a.v + (b.v - a.v) * s});
          }
        }
        std::swap(piece, cut);
        if (piece.empty()) break;
      }
      for (std::size_t k = 2; k < piece.size(); ++k) out.insert(out.end(), {piece[0], piece[k - 1], piece[k]});
    }
  }
  return out;
}

std::vector<Vertex> on_screen(std::span<const Corner> sides, const XrFovf& fov) {
  std::vector<Vertex> out;
  const Projection project(fov);
  const auto point = [&](const Corner& c) { return project(c.at, c.u, c.v); };
  for (std::size_t i = 0; i + 2 < sides.size(); i += 3) add_triangle({point(sides[i]), point(sides[i + 1]), point(sides[i + 2])}, out);
  return out;
}
}  // namespace flat::phone
