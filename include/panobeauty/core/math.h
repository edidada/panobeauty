#pragma once

#include <algorithm>
#include <cmath>

// Small, dependency-free vector math used by both the beauty (2D image space)
// and the panorama (3D world space) modules. Everything is double precision so
// results are stable across MSVC, AppleClang and GCC.

namespace panobeauty {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 2.0 * kPi;
inline constexpr double kHalfPi = 0.5 * kPi;

inline double deg_to_rad(double degrees) noexcept { return degrees * (kPi / 180.0); }
inline double rad_to_deg(double radians) noexcept { return radians * (180.0 / kPi); }

/// Wraps an angle in degrees into [-180, 180).
inline double wrap_degrees(double degrees) noexcept {
  double wrapped = std::fmod(degrees + 180.0, 360.0);
  if (wrapped < 0.0) {
    wrapped += 360.0;
  }
  return wrapped - 180.0;
}

inline double clamp01(double value) noexcept {
  if (value < 0.0) {
    return 0.0;
  }
  if (value > 1.0) {
    return 1.0;
  }
  return value;
}

inline bool is_finite(double value) noexcept { return std::isfinite(value) != 0; }

struct Vec2 {
  double x = 0.0;
  double y = 0.0;
};

inline Vec2 operator+(Vec2 a, Vec2 b) noexcept { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) noexcept { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 v, double s) noexcept { return {v.x * s, v.y * s}; }
inline Vec2 operator*(double s, Vec2 v) noexcept { return {v.x * s, v.y * s}; }
inline double dot(Vec2 a, Vec2 b) noexcept { return a.x * b.x + a.y * b.y; }
inline double length(Vec2 v) noexcept { return std::sqrt(dot(v, v)); }
inline bool is_finite(Vec2 v) noexcept { return is_finite(v.x) && is_finite(v.y); }

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 v, double s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
inline Vec3 operator*(double s, Vec3 v) noexcept { return {v.x * s, v.y * s, v.z * s}; }
inline double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3 cross(Vec3 a, Vec3 b) noexcept {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline double length(Vec3 v) noexcept { return std::sqrt(dot(v, v)); }

/// Returns a unit vector; a zero vector is returned unchanged.
inline Vec3 normalize(Vec3 v) noexcept {
  const double len = length(v);
  if (len <= 0.0) {
    return v;
  }
  const double inv = 1.0 / len;
  return {v.x * inv, v.y * inv, v.z * inv};
}

inline bool is_finite(Vec3 v) noexcept {
  return is_finite(v.x) && is_finite(v.y) && is_finite(v.z);
}

}  // namespace panobeauty