#include "panobeauty/pano/camera.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace panobeauty {
namespace {

double require_finite(double value, const char* field) {
  if (!is_finite(value)) {
    throw std::invalid_argument(std::string("Camera: ") + field + " must be finite");
  }
  return value;
}

}  // namespace

Camera::Camera(const CameraState& state) { set_state(state); }

void Camera::set_state(const CameraState& state) {
  set_yaw_deg(state.yaw_deg);
  set_pitch_deg(state.pitch_deg);
  set_roll_deg(state.roll_deg);
  set_fov_deg(state.fov_deg);
}

void Camera::set_yaw_deg(double yaw_deg) { yaw_deg_ = wrap_degrees(require_finite(yaw_deg, "yaw_deg")); }

void Camera::set_pitch_deg(double pitch_deg) {
  pitch_deg_ = std::clamp(require_finite(pitch_deg, "pitch_deg"), -kMaxPitchDeg, kMaxPitchDeg);
}

void Camera::set_roll_deg(double roll_deg) { roll_deg_ = wrap_degrees(require_finite(roll_deg, "roll_deg")); }

void Camera::set_fov_deg(double fov_deg) {
  fov_deg_ = std::clamp(require_finite(fov_deg, "fov_deg"), kMinFovDeg, kMaxFovDeg);
}

CameraState Camera::state() const noexcept { return CameraState{yaw_deg_, pitch_deg_, roll_deg_, fov_deg_}; }

Vec3 Camera::forward() const noexcept {
  const double yaw = deg_to_rad(yaw_deg_);
  const double pitch = deg_to_rad(pitch_deg_);
  const double cp = std::cos(pitch);
  return Vec3{cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw)};
}

Vec3 Camera::right() const noexcept {
  const double yaw = deg_to_rad(yaw_deg_);
  const double roll = deg_to_rad(roll_deg_);
  const Vec3 r0{std::cos(yaw), 0.0, -std::sin(yaw)};
  const Vec3 u0 = cross(forward(), r0);
  return r0 * std::cos(roll) + u0 * std::sin(roll);
}

Vec3 Camera::up() const noexcept {
  const double yaw = deg_to_rad(yaw_deg_);
  const double roll = deg_to_rad(roll_deg_);
  const Vec3 r0{std::cos(yaw), 0.0, -std::sin(yaw)};
  const Vec3 u0 = cross(forward(), r0);
  return u0 * std::cos(roll) - r0 * std::sin(roll);
}

Vec3 Camera::ray_direction(double ndc_x, double ndc_y, double aspect) const {
  if (!is_finite(ndc_x) || !is_finite(ndc_y)) {
    throw std::invalid_argument("Camera::ray_direction: ndc coordinates must be finite");
  }
  if (!is_finite(aspect) || !(aspect > 0.0)) {
    throw std::invalid_argument("Camera::ray_direction: aspect must be positive and finite");
  }
  const double tan_v = std::tan(deg_to_rad(fov_deg_) * 0.5);
  const double tan_h = tan_v * aspect;
  const Vec3 dir = forward() + right() * (ndc_x * tan_h) + up() * (ndc_y * tan_v);
  return normalize(dir);
}

EquirectCoord direction_to_equirect(const Vec3& direction) noexcept {
  const double len = length(direction);
  if (!is_finite(len) || len <= 0.0) {
    return EquirectCoord{0.5, 0.5};
  }
  const double inv = 1.0 / len;
  const double x = direction.x * inv;
  const double y = direction.y * inv;
  const double z = direction.z * inv;

  const double lon = std::atan2(x, z);  // [-pi, pi], 0 looks towards +Z
  const double lat = std::asin(std::clamp(y, -1.0, 1.0));

  double u = (lon + kPi) / kTwoPi;
  double v = (kHalfPi - lat) / kPi;
  u = std::clamp(u, 0.0, 1.0);
  v = std::clamp(v, 0.0, 1.0);
  return EquirectCoord{u, v};
}

}  // namespace panobeauty