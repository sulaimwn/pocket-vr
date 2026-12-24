// SPDX-License-Identifier: GPL-3.0-or-later
// The room a phone makes up where a headset would show the player's own and know
// what stands in it: five metres square, with a table in front of the player.
// No Android here, so it is tested on any host.
#pragma once
#include "phone/surface.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace flat::phone {
// A part of the room as Meta's Scene describes one: a flat piece, whose x runs across it, whose y
// runs up it and whose z points out of it into the room. A piece of furniture is its top side, with
// y towards its back, and reaches down from there.
struct Part {
  const char* label;    // Meta's word for it
  XrPosef pose;         // of the piece's middle, in the stage
  XrExtent2Df size;     // across and up
  float depth = 0;      // how far it reaches behind the piece: 0 for a wall and what is in one
};
// The floor, the ceiling, then the walls, clockwise as seen from above.
inline constexpr std::size_t kFloor = 0, kCeiling = 1, kFirstWall = 2, kWalls = 4;
std::span<const Part> room_parts();

// All of it as one surface, in the stage: what a headset's scan would give.
struct RoomMesh {
  std::vector<XrVector3f> vertices;
  std::vector<std::uint32_t> indices;  // three a triangle, counted against the clock from where it is seen
};
const RoomMesh& room_mesh();

// A game's own table of colours: `size` steps of red, then of green, then of blue, with three or four bytes each.
struct RoomTable {
  std::uint32_t size = 0, channels = 3;
  std::vector<std::uint8_t> colours;
};
// What a game changes about the look of the player's room (XR_FB_passthrough).
struct RoomLook {
  float brightness = 0, contrast = 1, saturation = 1;  // -100 to 100, and from 0
  // By how light a point is: another lightness, or a colour with its opacity. At most one of them is used.
  bool maps_light = false, maps_colour = false;
  std::array<std::uint8_t, 256> light{};
  std::array<XrColor4f, 256> colour{};
  // By a table instead: `share` of it, and the rest of the room's own colours or of a second table's.
  std::shared_ptr<const RoomTable> table, other;
  float share = 1;
  bool operator==(const RoomLook& other) const;
};

inline constexpr std::uint32_t kRoomPicture = 512;  // points on each side
// The picture that all the room's sides are cut from, four bytes a point.
void paint_room(const RoomLook& look, std::uint8_t* rgba);
// The room's sides as an eye at `eye` in the stage sees them, those further away first: three corners each.
struct Corner {
  Vec at;  // before the eye
  float u, v;
};
std::vector<Corner> room_sides(const XrPosef& eye);
// What is left of them when they are seen only through `holes`, triangles before the eye.
std::vector<Corner> seen_through(std::span<const Corner> sides, std::span<const Vec> holes);
std::vector<Vertex> on_screen(std::span<const Corner> sides, const XrFovf& fov);
}  // namespace flat::phone
