// SPDX-License-Identifier: GPL-3.0-or-later
// Vectors, rotations and poses, on OpenXR's own types.
#pragma once
#include <openxr/openxr.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flat::phone {
using Vec = XrVector3f;
using Quat = XrQuaternionf;
inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr XrPosef kIdentity{{0, 0, 0, 1}, {0, 0, 0}};

inline Vec operator+(Vec u, Vec v) { return {u.x + v.x, u.y + v.y, u.z + v.z}; }
inline Vec operator-(Vec u, Vec v) { return {u.x - v.x, u.y - v.y, u.z - v.z}; }
inline Vec operator*(Vec v, float k) { return {k * v.x, k * v.y, k * v.z}; }
inline float dot(Vec u, Vec v) { return u.x * v.x + u.y * v.y + u.z * v.z; }
inline Vec cross(Vec u, Vec v) { return {u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x}; }
inline float length(Vec v) { return std::hypot(v.x, v.y, v.z); }
// Straight ahead for a vector too short to have a direction.
inline Vec normalized(Vec v) {
  const float size = length(v);
  return size < 1e-6f ? Vec{0, 0, -1} : v * (1 / size);
}

// A rotation is its axis times the sine of half its angle, and that angle's cosine.
inline Vec axis_part(Quat q) { return {q.x, q.y, q.z}; }
inline Quat from_parts(Vec axis, float w) { return {axis.x, axis.y, axis.z, w}; }
// First `second`, then `first`.
inline Quat multiply(Quat first, Quat second) {
  const Vec u = axis_part(first), v = axis_part(second);
  return from_parts(v * first.w + u * second.w + cross(u, v), first.w * second.w - dot(u, v));
}
inline Quat inverse(Quat q) { return from_parts(axis_part(q) * -1, q.w); }
inline Quat normalized(Quat q) {
  const float size = std::hypot(length(axis_part(q)), q.w);
  return size < 1e-6f ? kIdentity.orientation : from_parts(axis_part(q) * (1 / size), q.w / size);
}
inline Vec rotate(Quat q, Vec v) {
  const Vec twice = cross(axis_part(q), v) * 2;
  return v + twice * q.w + cross(axis_part(q), twice);
}
inline Quat about(Vec unit_axis, float angle) { return from_parts(unit_axis * std::sin(angle / 2), std::cos(angle / 2)); }
inline Quat about_x(float angle) { return about({1, 0, 0}, angle); }
inline Quat about_y(float angle) { return about({0, 1, 0}, angle); }

// `inner`, which is given relative to `outer`, in the space `outer` is in.
inline XrPosef compose(const XrPosef& outer, const XrPosef& inner) {
  XrPosef out;
  out.orientation = normalized(multiply(outer.orientation, inner.orientation));
  out.position = rotate(outer.orientation, inner.position) + outer.position;
  return out;
}
inline XrPosef inverse(const XrPosef& pose) {
  XrPosef out;
  out.orientation = inverse(pose.orientation);
  out.position = rotate(out.orientation, pose.position) * -1;
  return out;
}
// Turns straight ahead (-Z) to `direction` without tilting the horizon.
inline Quat facing(Vec direction) {
  const Vec to = normalized(direction);
  const float turn = std::atan2(-to.x, -to.z), lift = std::asin(std::clamp(to.y, -1.f, 1.f));
  return multiply(about_y(turn), about_x(lift));
}
}  // namespace flat::phone
