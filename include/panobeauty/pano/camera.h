#pragma once

#include "panobeauty/core/math.h"
#include "panobeauty/export.h"

namespace panobeauty {

inline constexpr double kDefaultFovDeg = 75.0;
inline constexpr double kMinFovDeg = 20.0;
inline constexpr double kMaxFovDeg = 120.0;
inline constexpr double kMaxPitchDeg = 85.0;

/// Complete camera pose for the pinhole viewport used to look into an
/// equirectangular panorama.
///
/// Coordinate system: right-handed, +X right, +Y up, +Z forward; yaw = 0,
/// pitch = 0 looks along +Z. Units are degrees.
///   * yaw   : wrapped into [-180, 180); positive turns right.
///   * pitch : clamped to [-kMaxPitchDeg, +kMaxPitchDeg]; positive looks up.
///   * roll  : wrapped into [-180, 180); positive rolls the camera clockwise
///             around its forward axis.
///   * fov   : vertical field of view in degrees, clamped to
///             [kMinFovDeg, kMaxFovDeg].
struct CameraState {
  double yaw_deg = 0.0;
  double pitch_deg = 0.0;
  double roll_deg = 0.0;
  double fov_deg = kDefaultFovDeg;

  bool operator==(const CameraState& other) const noexcept {
    return yaw_deg == other.yaw_deg && pitch_deg == other.pitch_deg &&
           roll_deg == other.roll_deg && fov_deg == other.fov_deg;
  }
  bool operator!=(const CameraState& other) const noexcept { return !(*this == other); }
};

/// Normalised equirectangular texture coordinate.
///   u in [0, 1]: left edge = 0 (longitude -180 deg), centre = 0.5 (0 deg),
///                right edge = 1 (longitude +180 deg). Wraps horizontally.
///   v in [0, 1]: top = 0 (zenith, +90 deg latitude), bottom = 1 (nadir).
struct EquirectCoord {
  double u = 0.5;
  double v = 0.5;
};

/// Pinhole camera looking into an equirectangular sphere.
///
/// Setters validate finiteness (throwing std::invalid_argument on NaN/inf)
/// and then normalise (wrap yaw/roll, clamp pitch/fov) so a Camera instance
/// always holds a valid state.
class PANOBEAUTY_API Camera {
 public:
  Camera() = default;

  /// Throws std::invalid_argument when a field is non-finite.
  explicit Camera(const CameraState& state);

  double yaw_deg() const noexcept { return yaw_deg_; }
  double pitch_deg() const noexcept { return pitch_deg_; }
  double roll_deg() const noexcept { return roll_deg_; }
  double fov_deg() const noexcept { return fov_deg_; }

  void set_yaw_deg(double yaw_deg);
  void set_pitch_deg(double pitch_deg);
  void set_roll_deg(double roll_deg);
  void set_fov_deg(double fov_deg);

  /// Applies all four setters with their normalisation rules.
  void set_state(const CameraState& state);

  CameraState state() const noexcept;

  /// Orthonormal camera basis in world space.
  Vec3 forward() const noexcept;
  Vec3 right() const noexcept;
  Vec3 up() const noexcept;

  /// Direction of the view ray through a normalised device coordinate
  /// (ndc_x, ndc_y): both in [-1, 1]; (-1, -1) is the bottom-left corner,
  /// (+1, +1) the top-right corner. `aspect` = viewport width / height (> 0).
  /// The vertical FOV is fov_deg(); horizontal FOV follows from aspect.
  /// Throws std::invalid_argument for non-finite input or non-positive aspect.
  Vec3 ray_direction(double ndc_x, double ndc_y, double aspect) const;

 private:
  double yaw_deg_ = 0.0;
  double pitch_deg_ = 0.0;
  double roll_deg_ = 0.0;
  double fov_deg_ = kDefaultFovDeg;
};

/// Maps a world-space direction to equirectangular texture coordinates.
/// The direction does not need to be normalised; a zero vector maps to the
/// centre of the texture (u = 0.5, v = 0.5).
PANOBEAUTY_API EquirectCoord direction_to_equirect(const Vec3& direction) noexcept;

}  // namespace panobeauty