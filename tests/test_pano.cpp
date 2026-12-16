#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include "panobeauty/core/math.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "test_framework.hpp"

using panobeauty::Camera;
using panobeauty::CameraState;
using panobeauty::cross;
using panobeauty::deg_to_rad;
using panobeauty::direction_to_equirect;
using panobeauty::dot;
using panobeauty::EquirectCoord;
using panobeauty::Image;
using panobeauty::kDefaultFovDeg;
using panobeauty::kMaxFovDeg;
using panobeauty::kMaxPitchDeg;
using panobeauty::kMinFovDeg;
using panobeauty::length;
using panobeauty::PanoramaRenderer;
using panobeauty::rad_to_deg;
using panobeauty::Rgba;
using panobeauty::Vec3;

PB_TEST(pano_camera, defaults_and_normalisation) {
  Camera camera;
  PB_CHECK_EQ(camera.yaw_deg(), 0.0);
  PB_CHECK_EQ(camera.pitch_deg(), 0.0);
  PB_CHECK_EQ(camera.roll_deg(), 0.0);
  PB_CHECK_EQ(camera.fov_deg(), kDefaultFovDeg);

  CameraState state;
  state.yaw_deg = 370.0;
  state.pitch_deg = 100.0;
  state.roll_deg = 450.0;
  state.fov_deg = 500.0;
  Camera normalized(state);
  PB_CHECK_NEAR(normalized.yaw_deg(), 10.0, 1e-12);
  PB_CHECK_NEAR(normalized.pitch_deg(), kMaxPitchDeg, 1e-12);
  PB_CHECK_NEAR(normalized.roll_deg(), 90.0, 1e-12);
  PB_CHECK_NEAR(normalized.fov_deg(), kMaxFovDeg, 1e-12);

  state.yaw_deg = -190.0;
  state.pitch_deg = -100.0;
  state.roll_deg = -450.0;
  state.fov_deg = 1.0;
  Camera other(state);
  PB_CHECK_NEAR(other.yaw_deg(), 170.0, 1e-12);
  PB_CHECK_NEAR(other.pitch_deg(), -kMaxPitchDeg, 1e-12);
  PB_CHECK_NEAR(other.roll_deg(), -90.0, 1e-12);
  PB_CHECK_NEAR(other.fov_deg(), kMinFovDeg, 1e-12);

  const CameraState round_trip = other.state();
  PB_CHECK_EQ(round_trip.yaw_deg, other.yaw_deg());
  PB_CHECK_EQ(round_trip.pitch_deg, other.pitch_deg());
  PB_CHECK_EQ(round_trip.roll_deg, other.roll_deg());
  PB_CHECK_EQ(round_trip.fov_deg, other.fov_deg());
}

PB_TEST(pano_camera, rejects_non_finite_values) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  Camera camera;
  PB_CHECK_THROWS(camera.set_yaw_deg(nan), std::invalid_argument);
  PB_CHECK_THROWS(camera.set_pitch_deg(inf), std::invalid_argument);
  PB_CHECK_THROWS(camera.set_roll_deg(-inf), std::invalid_argument);
  PB_CHECK_THROWS(camera.set_fov_deg(nan), std::invalid_argument);
  CameraState bad_yaw;
  bad_yaw.yaw_deg = nan;
  PB_CHECK_THROWS(Camera(bad_yaw), std::invalid_argument);
  CameraState bad_roll;
  bad_roll.roll_deg = inf;
  PB_CHECK_THROWS(Camera(bad_roll), std::invalid_argument);
  // Failed setters leave the camera untouched.
  PB_CHECK_EQ(camera.yaw_deg(), 0.0);
  PB_CHECK_EQ(camera.fov_deg(), kDefaultFovDeg);
}

PB_TEST(pano_camera, orthonormal_basis) {
  Camera camera;
  Vec3 f = camera.forward();
  Vec3 r = camera.right();
  Vec3 u = camera.up();
  PB_CHECK_NEAR(f.x, 0.0, 1e-12);
  PB_CHECK_NEAR(f.y, 0.0, 1e-12);
  PB_CHECK_NEAR(f.z, 1.0, 1e-12);
  PB_CHECK_NEAR(r.x, 1.0, 1e-12);
  PB_CHECK_NEAR(r.y, 0.0, 1e-12);
  PB_CHECK_NEAR(r.z, 0.0, 1e-12);
  PB_CHECK_NEAR(u.x, 0.0, 1e-12);
  PB_CHECK_NEAR(u.y, 1.0, 1e-12);
  PB_CHECK_NEAR(u.z, 0.0, 1e-12);

  // yaw +90 looks along +X, its right-hand side is -Z and up stays +Y.
  camera.set_yaw_deg(90.0);
  f = camera.forward();
  r = camera.right();
  u = camera.up();
  PB_CHECK_NEAR(f.x, 1.0, 1e-12);
  PB_CHECK_NEAR(f.z, 0.0, 1e-12);
  PB_CHECK_NEAR(r.x, 0.0, 1e-12);
  PB_CHECK_NEAR(r.z, -1.0, 1e-12);
  PB_CHECK_NEAR(u.y, 1.0, 1e-12);

  // pitch +45 looks up and tilts the up vector backwards.
  camera.set_yaw_deg(0.0);
  camera.set_pitch_deg(45.0);
  f = camera.forward();
  u = camera.up();
  PB_CHECK_NEAR(f.y, std::sin(deg_to_rad(45.0)), 1e-12);
  PB_CHECK_NEAR(f.z, std::cos(deg_to_rad(45.0)), 1e-12);
  PB_CHECK_NEAR(u.y, std::cos(deg_to_rad(45.0)), 1e-12);
  PB_CHECK_NEAR(u.z, -std::sin(deg_to_rad(45.0)), 1e-12);

  // roll +90 rotates the right vector onto the old up vector.
  camera.set_pitch_deg(0.0);
  camera.set_roll_deg(90.0);
  r = camera.right();
  u = camera.up();
  PB_CHECK_NEAR(r.x, 0.0, 1e-12);
  PB_CHECK_NEAR(r.y, 1.0, 1e-12);
  PB_CHECK_NEAR(u.x, -1.0, 1e-12);
  PB_CHECK_NEAR(u.y, 0.0, 1e-12);

  // Arbitrary pose: basis stays orthonormal and right-handed.
  camera.set_state(CameraState{33.0, 21.0, -17.0, 60.0});
  f = camera.forward();
  r = camera.right();
  u = camera.up();
  PB_CHECK_NEAR(length(f), 1.0, 1e-12);
  PB_CHECK_NEAR(length(r), 1.0, 1e-12);
  PB_CHECK_NEAR(length(u), 1.0, 1e-12);
  PB_CHECK_NEAR(dot(f, r), 0.0, 1e-12);
  PB_CHECK_NEAR(dot(f, u), 0.0, 1e-12);
  PB_CHECK_NEAR(dot(r, u), 0.0, 1e-12);
  const Vec3 handed = cross(r, u);
  PB_CHECK_NEAR(handed.x, f.x, 1e-12);
  PB_CHECK_NEAR(handed.y, f.y, 1e-12);
  PB_CHECK_NEAR(handed.z, f.z, 1e-12);
}

PB_TEST(pano_camera, ray_direction_geometry) {
  Camera camera;  // fov 75, aspect 1
  const double tan_half = std::tan(deg_to_rad(kDefaultFovDeg * 0.5));

  Vec3 d = camera.ray_direction(0.0, 0.0, 1.0);
  PB_CHECK_NEAR(d.x, 0.0, 1e-12);
  PB_CHECK_NEAR(d.y, 0.0, 1e-12);
  PB_CHECK_NEAR(d.z, 1.0, 1e-12);

  d = camera.ray_direction(1.0, 0.0, 1.0);
  PB_CHECK_NEAR(d.x / d.z, tan_half, 1e-12);
  PB_CHECK_NEAR(d.y, 0.0, 1e-12);

  d = camera.ray_direction(0.0, 1.0, 1.0);
  PB_CHECK_NEAR(d.y / d.z, tan_half, 1e-12);

  const double aspect = 16.0 / 9.0;
  d = camera.ray_direction(1.0, 0.0, aspect);
  PB_CHECK_NEAR(d.x / d.z, tan_half * aspect, 1e-12);

  d = camera.ray_direction(0.5, -0.5, aspect);
  PB_CHECK_NEAR(length(d), 1.0, 1e-12);

  // +90 deg yaw: ndc (0,0) must look along +X.
  camera.set_yaw_deg(90.0);
  d = camera.ray_direction(0.0, 0.0, aspect);
  PB_CHECK_NEAR(d.x, 1.0, 1e-12);

  PB_CHECK_THROWS(camera.ray_direction(0.0, 0.0, 0.0), std::invalid_argument);
  PB_CHECK_THROWS(camera.ray_direction(0.0, 0.0, -2.0), std::invalid_argument);
  PB_CHECK_THROWS(camera.ray_direction(std::numeric_limits<double>::quiet_NaN(), 0.0, 1.0),
                  std::invalid_argument);
}

PB_TEST(pano, direction_to_equirect_landmarks) {
  EquirectCoord c = direction_to_equirect(Vec3{0.0, 0.0, 1.0});
  PB_CHECK_NEAR(c.u, 0.5, 1e-15);
  PB_CHECK_NEAR(c.v, 0.5, 1e-15);

  c = direction_to_equirect(Vec3{1.0, 0.0, 0.0});
  PB_CHECK_NEAR(c.u, 0.75, 1e-15);
  PB_CHECK_NEAR(c.v, 0.5, 1e-15);

  c = direction_to_equirect(Vec3{-1.0, 0.0, 0.0});
  PB_CHECK_NEAR(c.u, 0.25, 1e-15);
  PB_CHECK_NEAR(c.v, 0.5, 1e-15);

  c = direction_to_equirect(Vec3{0.0, 1.0, 0.0});
  PB_CHECK_NEAR(c.v, 0.0, 1e-15);

  c = direction_to_equirect(Vec3{0.0, -1.0, 0.0});
  PB_CHECK_NEAR(c.v, 1.0, 1e-15);

  c = direction_to_equirect(Vec3{0.0, 0.0, -1.0});
  PB_CHECK(c.u <= 1e-12 || c.u >= 1.0 - 1e-12);
  PB_CHECK_NEAR(c.v, 0.5, 1e-15);

  // Magnitude does not matter.
  const EquirectCoord scaled = direction_to_equirect(Vec3{0.0, 0.0, 5.0});
  PB_CHECK_NEAR(scaled.u, 0.5, 1e-15);
  PB_CHECK_NEAR(scaled.v, 0.5, 1e-15);

  // Zero vector maps to the texture centre instead of producing NaN.
  const EquirectCoord zero = direction_to_equirect(Vec3{});
  PB_CHECK_NEAR(zero.u, 0.5, 1e-15);
  PB_CHECK_NEAR(zero.v, 0.5, 1e-15);

  // (1,1,1): longitude +45 deg, latitude asin(1/sqrt(3)).
  const EquirectCoord diagonal = direction_to_equirect(Vec3{1.0, 1.0, 1.0});
  PB_CHECK_NEAR(diagonal.u, 0.625, 1e-12);
  const double lat = rad_to_deg(std::asin(1.0 / std::sqrt(3.0)));
  PB_CHECK_NEAR(diagonal.v, (90.0 - lat) / 180.0, 1e-12);
}

PB_TEST(pano_renderer, validates_arguments) {
  const Image equirect(8, 4, Rgba{1, 2, 3, 255});
  Camera camera;
  const Image empty;
  PB_CHECK_THROWS(PanoramaRenderer::render(empty, camera, 4, 4), std::invalid_argument);
  PB_CHECK_THROWS(PanoramaRenderer::render(equirect, camera, 0, 4), std::invalid_argument);
  PB_CHECK_THROWS(PanoramaRenderer::render(equirect, camera, 4, -1), std::invalid_argument);
  PB_CHECK_THROWS(
      PanoramaRenderer::render(equirect, camera, PanoramaRenderer::kMaxViewportDimension + 1, 4),
      std::invalid_argument);
}

PB_TEST(pano_renderer, constant_equirect_stays_constant) {
  const Rgba color{10, 200, 30, 255};
  const Image equirect(64, 32, color);

  const Image out = PanoramaRenderer::render(equirect, Camera{}, 16, 9);
  PB_CHECK_EQ(out.width(), 16);
  PB_CHECK_EQ(out.height(), 9);
  for (int y = 0; y < out.height(); ++y) {
    for (int x = 0; x < out.width(); ++x) {
      PB_CHECK(out.pixel(x, y) == color);
    }
  }

  CameraState state;
  state.yaw_deg = 123.4;
  state.pitch_deg = -40.0;
  state.roll_deg = 17.0;
  state.fov_deg = 110.0;
  const Image out2 = PanoramaRenderer::render(equirect, Camera(state), 16, 9);
  for (int y = 0; y < out2.height(); ++y) {
    for (int x = 0; x < out2.width(); ++x) {
      PB_CHECK(out2.pixel(x, y) == color);
    }
  }
}

PB_TEST(pano_renderer, looks_in_camera_directions) {
  // Equirect split into red (u < 0.5, the -X..? western hemisphere) and blue.
  Image horizontal(100, 50);
  for (int y = 0; y < horizontal.height(); ++y) {
    for (int x = 0; x < horizontal.width(); ++x) {
      horizontal.pixel(x, y) = x < 50 ? Rgba{255, 0, 0, 255} : Rgba{0, 0, 255, 255};
    }
  }

  Camera camera;
  camera.set_fov_deg(90.0);

  // yaw -90 looks left (u = 0.25): the whole viewport is red.
  camera.set_yaw_deg(-90.0);
  Image left_view = PanoramaRenderer::render(horizontal, camera, 9, 9);
  for (int y = 0; y < left_view.height(); ++y) {
    for (int x = 0; x < left_view.width(); ++x) {
      PB_CHECK(left_view.pixel(x, y) == (Rgba{255, 0, 0, 255}));
    }
  }

  // yaw +90 looks right (u = 0.75): the whole viewport is blue.
  camera.set_yaw_deg(90.0);
  Image right_view = PanoramaRenderer::render(horizontal, camera, 9, 9);
  for (int y = 0; y < right_view.height(); ++y) {
    for (int x = 0; x < right_view.width(); ++x) {
      PB_CHECK(right_view.pixel(x, y) == (Rgba{0, 0, 255, 255}));
    }
  }

  // Equirect split into green top half (north) and yellow bottom half (south).
  Image vertical(50, 100);
  const Rgba green{0, 255, 0, 255};
  const Rgba yellow{255, 255, 0, 255};
  for (int y = 0; y < vertical.height(); ++y) {
    for (int x = 0; x < vertical.width(); ++x) {
      vertical.pixel(x, y) = y < 50 ? green : yellow;
    }
  }

  Camera up;
  up.set_fov_deg(90.0);
  up.set_pitch_deg(45.0);
  Image up_view = PanoramaRenderer::render(vertical, up, 9, 9);
  for (int y = 0; y < up_view.height(); ++y) {
    for (int x = 0; x < up_view.width(); ++x) {
      PB_CHECK(up_view.pixel(x, y) == green);
    }
  }

  Camera down;
  down.set_fov_deg(90.0);
  down.set_pitch_deg(-45.0);
  Image down_view = PanoramaRenderer::render(vertical, down, 9, 9);
  for (int y = 0; y < down_view.height(); ++y) {
    for (int x = 0; x < down_view.width(); ++x) {
      PB_CHECK(down_view.pixel(x, y) == yellow);
    }
  }
}

PB_TEST(pano_renderer, wraps_seam_at_longitude_180) {
  Image horizontal(100, 50);
  for (int y = 0; y < horizontal.height(); ++y) {
    for (int x = 0; x < horizontal.width(); ++x) {
      horizontal.pixel(x, y) = x < 50 ? Rgba{255, 0, 0, 255} : Rgba{0, 0, 255, 255};
    }
  }

  Camera camera;
  camera.set_yaw_deg(180.0);  // look exactly at the wrap seam
  const Image seam = PanoramaRenderer::render(horizontal, camera, 9, 9);
  const Rgba center = seam.pixel(4, 4);
  // The centre ray hits the boundary between the last (blue) and first (red)
  // texel column, so the bilinear sample must blend both neighbours.
  PB_CHECK_NEAR(static_cast<double>(center.r), 127.5, 1.5);
  PB_CHECK_NEAR(static_cast<double>(center.b), 127.5, 1.5);
  PB_CHECK_EQ(static_cast<int>(center.g), 0);
  PB_CHECK_EQ(static_cast<int>(center.a), 255);

  // Pixels to the left of centre are on the blue side of the seam.
  PB_CHECK(seam.pixel(2, 4).b > seam.pixel(2, 4).r);
}

PB_TEST(pano_renderer, bilinear_texel_centre_mapping) {
  Image two(2, 1);
  two.pixel(0, 0) = Rgba{255, 0, 0, 255};
  two.pixel(1, 0) = Rgba{0, 0, 255, 255};

  const Image out = PanoramaRenderer::render(two, Camera{}, 1, 1);
  const Rgba p = out.pixel(0, 0);
  // Centre ray: u = 0.5 -> fx = 0.5 * 2 - 0.5 = 0.5 -> exact 50/50 blend.
  PB_CHECK(p.r >= 127 && p.r <= 128);
  PB_CHECK(p.b >= 127 && p.b <= 128);
  PB_CHECK_EQ(static_cast<int>(p.g), 0);
  PB_CHECK_EQ(static_cast<int>(p.a), 255);
}

PB_TEST(pano_renderer, equivalent_yaw_angles_match_exactly) {
  Image equirect(36, 18);
  for (int y = 0; y < equirect.height(); ++y) {
    for (int x = 0; x < equirect.width(); ++x) {
      equirect.pixel(x, y) = Rgba{static_cast<std::uint8_t>((x * 7) % 256),
                                  static_cast<std::uint8_t>((y * 14) % 256),
                                  static_cast<std::uint8_t>((x * 3 + y * 5) % 256), 255};
    }
  }

  Camera zero;
  Camera full_turn;
  full_turn.set_yaw_deg(360.0);
  Camera negative_turns;
  negative_turns.set_yaw_deg(-720.0);

  const Image a = PanoramaRenderer::render(equirect, zero, 12, 8);
  const Image b = PanoramaRenderer::render(equirect, full_turn, 12, 8);
  const Image c = PanoramaRenderer::render(equirect, negative_turns, 12, 8);
  for (int y = 0; y < a.height(); ++y) {
    for (int x = 0; x < a.width(); ++x) {
      PB_CHECK(a.pixel(x, y) == b.pixel(x, y));
      PB_CHECK(a.pixel(x, y) == c.pixel(x, y));
    }
  }
}