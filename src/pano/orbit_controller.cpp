#include "panobeauty/pano/orbit_controller.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace panobeauty {
namespace {

constexpr double kKeyPanDegPerSec = 60.0;
constexpr double kInertiaDampingPerSec = 3.5;
constexpr double kVelocitySmoothing = 0.35;
constexpr double kMaxVelocityDegPerSec = 720.0;
constexpr double kStopVelocityDegPerSec = 0.05;
constexpr double kMaxWheelSteps = 100.0;
constexpr double kMaxVelocitySampleDt = 0.25;

void require_finite(double value, const char* field) {
  if (!is_finite(value)) {
    throw std::invalid_argument(std::string("OrbitController: ") + field + " must be finite");
  }
}

std::size_t to_index(PanKey key) {
  const auto index = static_cast<std::size_t>(key);
  if (index >= 4U) {
    throw std::invalid_argument("OrbitController: invalid PanKey value");
  }
  return index;
}

}  // namespace

OrbitController::OrbitController() = default;

OrbitController::OrbitController(const Camera& camera) : camera_(camera) {}

void OrbitController::set_viewport(int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("OrbitController::set_viewport: dimensions must be positive");
  }
  viewport_width_ = width;
  viewport_height_ = height;
}

void OrbitController::set_camera(const Camera& camera) {
  camera_ = camera;
  dragging_ = false;
  last_x_ = 0.0;
  last_y_ = 0.0;
  yaw_velocity_ = 0.0;
  pitch_velocity_ = 0.0;
  keys_.fill(false);
}

void OrbitController::apply_rotation(double yaw_delta_deg, double pitch_delta_deg) noexcept {
  camera_.set_yaw_deg(camera_.yaw_deg() + yaw_delta_deg);
  const double target_pitch = camera_.pitch_deg() + pitch_delta_deg;
  camera_.set_pitch_deg(target_pitch);
  if (camera_.pitch_deg() != target_pitch) {
    // The pitch clamp absorbed part of the motion; drop the angular velocity so
    // the controller does not "stick" against the limit.
    pitch_velocity_ = 0.0;
  }
}

void OrbitController::pointer_down(double x, double y) {
  require_finite(x, "pointer x");
  require_finite(y, "pointer y");
  dragging_ = true;
  last_x_ = x;
  last_y_ = y;
  yaw_velocity_ = 0.0;
  pitch_velocity_ = 0.0;
}

void OrbitController::pointer_move(double x, double y, double dt_seconds) {
  require_finite(x, "pointer x");
  require_finite(y, "pointer y");
  require_finite(dt_seconds, "dt_seconds");
  if (dt_seconds < 0.0) {
    throw std::invalid_argument("OrbitController::pointer_move: dt_seconds must be non-negative");
  }
  if (!dragging_) {
    return;
  }

  const double dx = x - last_x_;
  const double dy = y - last_y_;
  last_x_ = x;
  last_y_ = y;

  const double deg_per_pixel = camera_.fov_deg() / static_cast<double>(viewport_height_);
  const double yaw_delta = -dx * deg_per_pixel;
  const double pitch_delta = dy * deg_per_pixel;
  apply_rotation(yaw_delta, pitch_delta);

  if (dt_seconds > 0.0 && dt_seconds <= kMaxVelocitySampleDt) {
    const double inv_dt = 1.0 / dt_seconds;
    const double inst_yaw = std::clamp(yaw_delta * inv_dt, -kMaxVelocityDegPerSec, kMaxVelocityDegPerSec);
    const double inst_pitch = std::clamp(pitch_delta * inv_dt, -kMaxVelocityDegPerSec, kMaxVelocityDegPerSec);
    yaw_velocity_ = yaw_velocity_ * (1.0 - kVelocitySmoothing) + inst_yaw * kVelocitySmoothing;
    pitch_velocity_ = pitch_velocity_ * (1.0 - kVelocitySmoothing) + inst_pitch * kVelocitySmoothing;
  }
}

void OrbitController::pointer_up() { dragging_ = false; }

void OrbitController::wheel(double delta_steps) {
  require_finite(delta_steps, "delta_steps");
  const double steps = std::clamp(delta_steps, -kMaxWheelSteps, kMaxWheelSteps);
  // A positive notch zooms in, i.e. narrows the field of view for the same
  // output viewport.
  camera_.set_fov_deg(camera_.fov_deg() * std::pow(0.9, steps));
}

void OrbitController::set_pan_key(PanKey key, bool pressed) { keys_[to_index(key)] = pressed; }

void OrbitController::clear_pan_keys() noexcept { keys_.fill(false); }

void OrbitController::update(double dt_seconds) {
  require_finite(dt_seconds, "dt_seconds");
  if (dt_seconds < 0.0) {
    throw std::invalid_argument("OrbitController::update: dt_seconds must be non-negative");
  }
  if (dt_seconds == 0.0 || dragging_) {
    return;
  }

  double yaw_delta = yaw_velocity_ * dt_seconds;
  double pitch_delta = pitch_velocity_ * dt_seconds;

  const double key_step = kKeyPanDegPerSec * dt_seconds;
  if (keys_[static_cast<std::size_t>(PanKey::Left)]) {
    yaw_delta -= key_step;
  }
  if (keys_[static_cast<std::size_t>(PanKey::Right)]) {
    yaw_delta += key_step;
  }
  if (keys_[static_cast<std::size_t>(PanKey::Up)]) {
    pitch_delta += key_step;
  }
  if (keys_[static_cast<std::size_t>(PanKey::Down)]) {
    pitch_delta -= key_step;
  }

  if (yaw_delta != 0.0 || pitch_delta != 0.0) {
    apply_rotation(yaw_delta, pitch_delta);
  }

  const double decay = std::exp(-kInertiaDampingPerSec * dt_seconds);
  yaw_velocity_ *= decay;
  pitch_velocity_ *= decay;
  if (std::fabs(yaw_velocity_) < kStopVelocityDegPerSec) {
    yaw_velocity_ = 0.0;
  }
  if (std::fabs(pitch_velocity_) < kStopVelocityDegPerSec) {
    pitch_velocity_ = 0.0;
  }
}

}  // namespace panobeauty