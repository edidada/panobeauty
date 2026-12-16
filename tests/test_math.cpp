#include <cmath>
#include <limits>

#include "panobeauty/core/math.h"
#include "test_framework.hpp"

using panobeauty::cross;
using panobeauty::deg_to_rad;
using panobeauty::dot;
using panobeauty::length;
using panobeauty::normalize;
using panobeauty::rad_to_deg;
using panobeauty::Vec2;
using panobeauty::Vec3;
using panobeauty::wrap_degrees;

PB_TEST(math, wrap_degrees) {
  PB_CHECK_NEAR(wrap_degrees(0.0), 0.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(180.0), -180.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(-180.0), -180.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(359.0), -1.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(361.0), 1.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(-181.0), 179.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(540.0), -180.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(-540.0), -180.0, 1e-12);
  PB_CHECK_NEAR(wrap_degrees(720.0 + 30.0), 30.0, 1e-9);
}

PB_TEST(math, angle_conversion) {
  PB_CHECK_NEAR(rad_to_deg(deg_to_rad(123.456)), 123.456, 1e-12);
  PB_CHECK_NEAR(deg_to_rad(180.0), panobeauty::kPi, 1e-15);
}

PB_TEST(math, vec2_ops) {
  const Vec2 a{3.0, 4.0};
  const Vec2 b{1.0, -2.0};
  PB_CHECK_NEAR(length(a), 5.0, 1e-15);
  PB_CHECK_NEAR(dot(a, b), -5.0, 1e-15);
  const Vec2 sum = a + b;
  PB_CHECK_NEAR(sum.x, 4.0, 1e-15);
  PB_CHECK_NEAR(sum.y, 2.0, 1e-15);
  const Vec2 diff = a - b;
  PB_CHECK_NEAR(diff.x, 2.0, 1e-15);
  PB_CHECK_NEAR(diff.y, 6.0, 1e-15);
  const Vec2 scaled = a * 2.0;
  PB_CHECK_NEAR(scaled.x, 6.0, 1e-15);
  PB_CHECK_NEAR(scaled.y, 8.0, 1e-15);
}

PB_TEST(math, vec3_ops_and_normalize) {
  const Vec3 x{1.0, 0.0, 0.0};
  const Vec3 y{0.0, 1.0, 0.0};
  const Vec3 z = cross(x, y);
  PB_CHECK_NEAR(z.x, 0.0, 1e-15);
  PB_CHECK_NEAR(z.y, 0.0, 1e-15);
  PB_CHECK_NEAR(z.z, 1.0, 1e-15);
  PB_CHECK_NEAR(dot(x, y), 0.0, 1e-15);

  const Vec3 n = normalize(Vec3{0.0, 3.0, 4.0});
  PB_CHECK_NEAR(length(n), 1.0, 1e-15);
  PB_CHECK_NEAR(n.y, 0.6, 1e-15);
  PB_CHECK_NEAR(n.z, 0.8, 1e-15);

  const Vec3 zero = normalize(Vec3{});
  PB_CHECK_NEAR(zero.x, 0.0, 1e-15);
  PB_CHECK_NEAR(zero.y, 0.0, 1e-15);
  PB_CHECK_NEAR(zero.z, 0.0, 1e-15);
}

PB_TEST(math, clamp01_and_finite) {
  PB_CHECK_NEAR(panobeauty::clamp01(-1.0), 0.0, 1e-15);
  PB_CHECK_NEAR(panobeauty::clamp01(0.25), 0.25, 1e-15);
  PB_CHECK_NEAR(panobeauty::clamp01(2.0), 1.0, 1e-15);
  PB_CHECK(panobeauty::is_finite(1.0));
  PB_CHECK(!panobeauty::is_finite(std::numeric_limits<double>::quiet_NaN()));
  PB_CHECK(!panobeauty::is_finite(std::numeric_limits<double>::infinity()));
}