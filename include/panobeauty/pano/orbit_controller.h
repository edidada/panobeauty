#pragma once

#include <array>

#include "panobeauty/export.h"
#include "panobeauty/pano/camera.h"

namespace panobeauty {

/// Directional pan keys; the mapping from physical keys / gamepad axes to these
/// values is the platform adapter's job.
enum class PanKey { Left = 0, Right = 1, Up = 2, Down = 3 };

/// Platform-independent orbit controller for a 360-degree panorama viewport.
///
/// Input model (all in viewport pixels, origin top-left, y pointing down):
///   * pointer_down / pointer_move / pointer_up : click-drag panning with
///     velocity tracking; releasing the pointer while moving leaves inertia
///     that decays exponentially in update().
///   * wheel(delta_steps) : positive values zoom in (fov shrinks by 0.9^delta).
///   * set_pan_key / clear_pan_keys : held keys pan at 60 deg/s in update().
///
/// The drag sensitivity scales with the current vertical FOV so one pixel of
/// motion always rotates the view by the same angle as the content under the
/// cursor. Dragging right pans the view left (grab-the-world semantics).
class PANOBEAUTY_API OrbitController {
 public:
  OrbitController();
  explicit OrbitController(const Camera& camera);

  /// Throws std::invalid_argument for non-positive dimensions.
  void set_viewport(int width, int height);
  int viewport_width() const noexcept { return viewport_width_; }
  int viewport_height() const noexcept { return viewport_height_; }

  /// Replaces the camera pose and cancels pending inertia / drag state.
  void set_camera(const Camera& camera);
  const Camera& camera() const noexcept { return camera_; }

  /// Begins a drag. Throws std::invalid_argument for non-finite coordinates.
  void pointer_down(double x, double y);
  /// Continues a drag. `dt_seconds` is the time since the previous pointer
  /// event and is used to estimate the release velocity; pass 0 when unknown
  /// (then no velocity is accumulated). Ignored when no drag is active.
  void pointer_move(double x, double y, double dt_seconds);
  /// Ends a drag; the last estimated velocity becomes inertia.
  void pointer_up();
  bool is_dragging() const noexcept { return dragging_; }

  /// Zoom by `delta_steps` wheel notches (positive = zoom in). Non-finite
  /// values throw std::invalid_argument.
  void wheel(double delta_steps);

  /// Presses or releases a pan key. Takes effect on the next update().
  void set_pan_key(PanKey key, bool pressed);
  void clear_pan_keys() noexcept;

  /// Advances inertia, damping and held-key panning by `dt_seconds`.
  /// Throws std::invalid_argument for negative or non-finite values.
  void update(double dt_seconds);

 private:
  enum KeyIndex { kLeft = 0, kRight = 1, kUp = 2, kDown = 3, kKeyCount = 4 };

  void apply_rotation(double yaw_delta_deg, double pitch_delta_deg) noexcept;

  Camera camera_;
  int viewport_width_ = 1280;
  int viewport_height_ = 720;
  bool dragging_ = false;
  double last_x_ = 0.0;
  double last_y_ = 0.0;
  double yaw_velocity_ = 0.0;    // degrees / second
  double pitch_velocity_ = 0.0;  // degrees / second
  std::array<bool, kKeyCount> keys_{{false, false, false, false}};
};

}  // namespace panobeauty