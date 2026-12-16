#pragma once

#include <string>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/orbit_controller.h"

namespace panobeauty::studio {

enum class StudioMode { Panorama = 0, Beauty = 1 };

/// Platform-independent application model behind panobeauty_app.
///
/// It owns the demo 360-degree panorama and portrait assets, routes input
/// events to OrbitController, runs BeautyPipeline / PanoramaRenderer and
/// produces a tightly packed RGBA8 frame that any window backend can present.
class StudioApp {
 public:
  explicit StudioApp(int width = 1280, int height = 720);

  void resize(int width, int height);
  int width() const noexcept { return width_; }
  int height() const noexcept { return height_; }

  StudioMode mode() const noexcept { return mode_; }
  void set_mode(StudioMode mode);
  void next_mode();

  bool compare_enabled() const noexcept { return compare_; }
  void set_compare(bool enabled);
  void toggle_compare();

  // Viewport input in pixels, origin top-left, y pointing down.
  void pointer_down(double x, double y);
  void pointer_move(double x, double y, double dt_seconds);
  void pointer_up();
  void wheel(double steps);
  void set_pan_key(PanKey key, bool pressed);
  void clear_pan_keys();
  void set_camera(const Camera& camera);

  /// Selects Auto (GPU when available), Cpu or Gpu for rendering.
  void set_backend(ComputeBackend backend);
  ComputeBackend backend() const noexcept { return backend_; }

  /// Saves the most recently rendered frame. `.png` uses the built-in PNG
  /// writer, anything else goes through panobeauty::save_image (PPM).
  bool save_screenshot(const std::string& path) const;

  void update(double dt_seconds);
  /// Recomputes frame(). Cheap enough to call every GUI tick.
  void render();

  const Image& frame() const noexcept { return frame_; }
  const Camera& camera() const noexcept { return orbit_.camera(); }
  double fps() const noexcept { return fps_; }
  const std::string& status() const noexcept { return status_; }

 private:
  void regenerate_portrait();
  void refresh_status();

  int width_ = 1280;
  int height_ = 720;
  StudioMode mode_ = StudioMode::Panorama;
  bool compare_ = true;

  Image panorama_source_;
  Image portrait_source_;
  Image beauty_processed_;
  Image frame_;
  FaceGeometry face_;
  BeautyParams beauty_params_;
  ComputeBackend backend_ = ComputeBackend::Auto;
  OrbitController orbit_;

  bool beauty_dirty_ = true;
  double fps_ = 0.0;
  std::string status_;
};

}  // namespace panobeauty::studio