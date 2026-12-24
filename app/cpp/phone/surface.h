// SPDX-License-Identifier: GPL-3.0-or-later
// Pictures in front of an eye, as triangles on the screen.
#pragma once
#include "phone/math.h"

#include <array>
#include <vector>

namespace flat::phone {
struct Vertex {
  float x, y, z, w;  // clip space, y up
  float u, v;        // of the image, in its API's own origin
};
struct Rect { float left, bottom, right, top; };  // texture coordinates; bottom is the picture's

struct Projection {
  float left, right, up, down;
  explicit Projection(const XrFovf& f)
      : left(std::tan(f.angleLeft)), right(std::tan(f.angleRight)), up(std::tan(f.angleUp)), down(std::tan(f.angleDown)) {}
  // Only left to right and bottom to top matter: every layer draws over the last.
  Vertex operator()(XrVector3f p, float u, float v) const {
    const float w = -p.z;
    return {(2 * p.x - (right + left) * w) / (right - left), (2 * p.y - (up + down) * w) / (up - down), 0, w, u, v};
  }
};

using Triangle = std::array<Vertex, 3>;
// Cuts away what lies behind the eye. w is the distance in front of it.
inline void add_triangle(const Triangle& t, std::vector<Vertex>& out) {
  constexpr float near = 0.01f;
  std::array<Vertex, 4> kept;
  int count = 0;
  for (int i = 0; i < 3; ++i) {
    const auto &a = t[i], &b = t[(i + 1) % 3];
    if (a.w >= near) kept[count++] = a;
    if ((a.w >= near) != (b.w >= near)) {
      const float s = (near - a.w) / (b.w - a.w);
      const auto mix = [&](float p, float q) { return p + (q - p) * s; };
      kept[count++] = {mix(a.x, b.x), mix(a.y, b.y), 0, near, mix(a.u, b.u), mix(a.v, b.v)};
    }
  }
  for (int i = 2; i < count; ++i) out.insert(out.end(), {kept[0], kept[i - 1], kept[i]});
}
// A grid over [0, 1]²: `at` gives its points before the eye.
template <class At>
void add_grid(int columns, int rows, const Projection& project, const Rect& r, At&& at, std::vector<Vertex>& out) {
  const auto vertex = [&](int i, int j) {
    const float s = float(i) / columns, t = float(j) / rows;
    return project(at(s, t), r.left + (r.right - r.left) * s, r.bottom + (r.top - r.bottom) * t);
  };
  for (int j = 0; j < rows; ++j)
    for (int i = 0; i < columns; ++i) {
      const auto a = vertex(i, j), b = vertex(i + 1, j), c = vertex(i + 1, j + 1), d = vertex(i, j + 1);
      add_triangle({a, b, c}, out);
      add_triangle({a, c, d}, out);
    }
}
}  // namespace flat::phone
