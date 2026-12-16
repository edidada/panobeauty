#include <cmath>
#include <limits>
#include <stdexcept>

#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/orbit_controller.h"
#include "test_framework.hpp"

using panobeauty::Camera;
using panobeauty::kDefaultFovDeg;
using panobeauty::kMaxFovDeg;
using panobeauty::kMaxPitchDeg;
using panobeauty::kMinFovDeg;
using panobeauty::OrbitController;
using panobeauty::PanKey;
using panobeauty::wrap_degrees;

PB_TEST(controller, defaults_and_viewport_validation) {
  OrbitController controller;
  PB_CHECK_EQ(controller.viewport_width(), 1280);
  PB_CHECK_EQ(controller.viewport_height(), 720);
  PB_CHECK_NEAR(controller.camera().fov_deg(), kDefaultFovDeg, 1e-12);
  PB_CHECK(!controller.is_dragging());

  controller.set_viewport(800, 600);
  PB_CHECK_EQ(controller.viewport_width(), 800);
  PB_CHECK_EQ(controller.viewport_height(), 600);
  PB_CHECK_THROWS(controller.set_viewport(0, 600), std::invalid_argument);
  PB_CHECK_THROWS(controller.set_viewport(800, -1), std::invalid_argument);
  PB_CHECK_EQ(controller.viewport_width(), 800);
}

PB_TEST(controller, rejects_non_finite_and_negative_time) {
  OrbitController controller;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();

  PB_CHECK_THROWS(controller.pointer_down(nan, 0.0), std::invalid_argument);
  PB_CHECK_THROWS(controller.pointer_down(0.0, inf), std::invalid_argument);
  controller.pointer_down(0.0, 0.0);
  PB_CHECK_THROWS(controller.pointer_move(1.0, 0.0, -0.1), std::invalid_argument);
  PB_CHECK_THROWS(controller.pointer_move(nan, 0.0, 0.1), std::invalid_argument);
  PB_CHECK_THROWS(controller.pointer_move(1.0, 0.0, nan), std::invalid_argument);
  controller.pointer_up();
  PB_CHECK_THROWS(controller.wheel(nan), std::invalid_argument);
  PB_CHECK_THROWS(controller.update(-1.0), std::invalid_argument);
  PB_CHECK_THROWS(controller.update(inf), std::invalid_argument);

  controller.set_pan_key(PanKey::Left, true);
  controller.clear_pan_keys();
  PB_CHECK_NO_THROW(controller.update(0.0));
}

PB_TEST(controller, drag_pans_with_grab_world_semantics) {
  OrbitController controller;
  controller.set_viewport(1000, 500);  // fov 75 -> 0.15 degrees per pixel

  controller.pointer_down(100.0, 100.0);
  PB_CHECK(controller.is_dragging());
  controller.pointer_move(120.0, 110.0, 0.01);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-9);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), 1.5, 1e-9);

  // A zero delta changes nothing.
  controller.pointer_move(120.0, 110.0, 0.01);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-9);

  // update() is a no-op while the pointer is held.
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-9);

  controller.pointer_up();
  PB_CHECK(!controller.is_dragging());
  controller.pointer_move(500.0, 500.0, 0.01);  // ignored after release
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-9);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), 1.5, 1e-9);
}

PB_TEST(controller, drag_clamps_pitch_and_wraps_yaw) {
  OrbitController controller;
  controller.set_viewport(1000, 500);

  controller.pointer_down(0.0, 0.0);
  controller.pointer_move(0.0, 100000.0, 0.0);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), kMaxPitchDeg, 1e-12);
  controller.pointer_up();

  controller.pointer_down(0.0, 0.0);
  controller.pointer_move(0.0, -200000.0, 0.0);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), -kMaxPitchDeg, 1e-12);
  controller.pointer_up();

  OrbitController wrap;
  wrap.set_viewport(1000, 500);
  wrap.pointer_down(0.0, 0.0);
  wrap.pointer_move(100000.0, 0.0, 0.0);
  PB_CHECK_NEAR(wrap.camera().yaw_deg(), wrap_degrees(-15000.0), 1e-9);
  PB_CHECK(wrap.camera().yaw_deg() >= -180.0 && wrap.camera().yaw_deg() < 180.0);
}

PB_TEST(controller, wheel_zooms_and_clamps) {
  OrbitController controller;
  controller.wheel(1.0);
  PB_CHECK_NEAR(controller.camera().fov_deg(), 67.5, 1e-9);

  controller.wheel(2.0);
  PB_CHECK_NEAR(controller.camera().fov_deg(), 67.5 * 0.81, 1e-9);

  controller.wheel(-1.0);
  PB_CHECK_NEAR(controller.camera().fov_deg(), (67.5 * 0.81) / 0.9, 1e-9);

  controller.wheel(1e9);  // clamped to 100 notches, then fov clamps at the lower bound
  PB_CHECK_NEAR(controller.camera().fov_deg(), kMinFovDeg, 1e-12);

  controller.wheel(-1e9);
  PB_CHECK_NEAR(controller.camera().fov_deg(), kMaxFovDeg, 1e-12);
}

PB_TEST(controller, held_keys_pan_at_fixed_speed) {
  OrbitController controller;
  controller.set_pan_key(PanKey::Right, true);
  controller.update(0.5);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), 30.0, 1e-9);
  controller.update(0.5);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), 60.0, 1e-9);

  controller.clear_pan_keys();
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), 60.0, 1e-9);

  controller.set_pan_key(PanKey::Left, true);
  controller.update(0.5);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), 30.0, 1e-9);
  controller.clear_pan_keys();

  controller.set_pan_key(PanKey::Up, true);
  controller.update(0.5);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), 30.0, 1e-9);
  controller.clear_pan_keys();

  controller.set_pan_key(PanKey::Down, true);
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), -30.0, 1e-9);
  controller.clear_pan_keys();

  // Conflicting keys cancel each other out.
  controller.set_pan_key(PanKey::Up, true);
  controller.set_pan_key(PanKey::Down, true);
  controller.set_pan_key(PanKey::Left, true);
  controller.set_pan_key(PanKey::Right, true);
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), -30.0, 1e-9);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), 30.0, 1e-9);

  // Keys clamp at the pitch limit and do not drift past it.
  controller.clear_pan_keys();
  controller.set_pan_key(PanKey::Up, true);
  controller.update(10.0);
  PB_CHECK_NEAR(controller.camera().pitch_deg(), kMaxPitchDeg, 1e-12);
}

PB_TEST(controller, release_inertia_decays_to_stop) {
  OrbitController controller;
  controller.set_viewport(1000, 500);

  controller.pointer_down(100.0, 100.0);
  controller.pointer_move(120.0, 100.0, 0.01);
  // dx = 20 px -> dyaw = -3 deg over 10 ms -> inst velocity -300 deg/s
  // -> smoothed velocity 0.35 * -300 = -105 deg/s.
  const double yaw_at_release = controller.camera().yaw_deg();
  PB_CHECK_NEAR(yaw_at_release, -3.0, 1e-9);
  controller.pointer_up();

  controller.update(0.016);
  const double yaw_after_one_frame = controller.camera().yaw_deg();
  PB_CHECK(yaw_after_one_frame < yaw_at_release);
  PB_CHECK_NEAR(yaw_at_release - yaw_after_one_frame, 105.0 * 0.016, 0.05);

  // After a few seconds the inertia must have decayed to an exact stop.
  for (int i = 0; i < 1000; ++i) {
    controller.update(0.016);
  }
  const double yaw_settled = controller.camera().yaw_deg();
  for (int i = 0; i < 10; ++i) {
    controller.update(0.016);
  }
  PB_CHECK_NEAR(controller.camera().yaw_deg(), yaw_settled, 1e-12);
  PB_CHECK(yaw_settled < yaw_at_release);
  PB_CHECK(yaw_settled > yaw_at_release - 60.0);
}

PB_TEST(controller, new_drag_and_set_camera_cancel_inertia) {
  OrbitController controller;
  controller.set_viewport(1000, 500);
  controller.pointer_down(100.0, 100.0);
  controller.pointer_move(120.0, 100.0, 0.01);
  controller.pointer_up();

  // A fresh press with no movement clears the stored velocity.
  controller.pointer_down(200.0, 200.0);
  controller.pointer_up();
  const double frozen_yaw = controller.camera().yaw_deg();
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), frozen_yaw, 1e-12);

  OrbitController other;
  other.set_viewport(1000, 500);
  other.pointer_down(0.0, 0.0);
  other.pointer_move(20.0, 0.0, 0.01);
  other.pointer_up();
  other.set_camera(Camera{});
  other.update(1.0);
  PB_CHECK_NEAR(other.camera().yaw_deg(), 0.0, 1e-12);
  PB_CHECK_NEAR(other.camera().pitch_deg(), 0.0, 1e-12);
}

PB_TEST(controller, long_frame_gap_does_not_create_inertia) {
  OrbitController controller;
  controller.set_viewport(1000, 500);
  controller.pointer_down(0.0, 0.0);
  controller.pointer_move(20.0, 0.0, 5.0);  // dt > 0.25 s: velocity sample ignored
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-9);
  controller.pointer_up();
  controller.update(1.0);
  PB_CHECK_NEAR(controller.camera().yaw_deg(), -3.0, 1e-12);
}