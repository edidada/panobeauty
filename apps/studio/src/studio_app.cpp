#include "panobeauty/studio/studio_app.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/image/io.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "panobeauty/studio/demo_scene.h"
#include "panobeauty/studio/png_writer.h"

namespace panobeauty::studio {
namespace {

void validate_size(int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("StudioApp: viewport dimensions must be positive");
  }
}

bool ends_with_png(const std::string& path) {
  if (path.size() < 4) {
    return false;
  }
  std::string tail = path.substr(path.size() - 4);
  std::transform(tail.begin(), tail.end(), tail.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return tail == ".png";
}

}  // namespace

StudioApp::StudioApp(int width, int height) {
  validate_size(width, height);
  width_ = width;
  height_ = height;
  orbit_.set_viewport(width_, height_);
  beauty_params_.skin_smoothing = 0.65;
  beauty_params_.whitening = 0.35;
  beauty_params_.rosy = 0.30;
  beauty_params_.sharpen = 0.25;
  beauty_params_.slim_face = 0.35;
  beauty_params_.big_eyes = 0.40;

  const int pano_width = (width_ >= 1600 || height_ >= 900) ? 4096 : 2048;
  panorama_source_ = make_demo_panorama(pano_width, pano_width / 2);
  regenerate_portrait();
  frame_ = Image(width_, height_);
  refresh_status();
}

void StudioApp::regenerate_portrait() {
  DemoPortrait demo = make_demo_portrait(width_, height_);
  portrait_source_ = std::move(demo.image);
  face_ = std::move(demo.geometry);
  beauty_dirty_ = true;
}

void StudioApp::resize(int width, int height) {
  validate_size(width, height);
  if (width == width_ && height == height_) {
    return;
  }
  width_ = width;
  height_ = height;
  orbit_.set_viewport(width_, height_);
  regenerate_portrait();
  frame_ = Image(width_, height_);
}

void StudioApp::set_mode(StudioMode mode) {
  if (mode_ == mode) {
    return;
  }
  mode_ = mode;
  orbit_.clear_pan_keys();
  orbit_.pointer_up();
  refresh_status();
}

void StudioApp::next_mode() {
  set_mode(mode_ == StudioMode::Panorama ? StudioMode::Beauty : StudioMode::Panorama);
}

void StudioApp::set_compare(bool enabled) {
  compare_ = enabled;
  refresh_status();
}

void StudioApp::toggle_compare() {
  compare_ = !compare_;
  refresh_status();
}

void StudioApp::pointer_down(double x, double y) {
  if (mode_ == StudioMode::Panorama) {
    orbit_.pointer_down(x, y);
  }
}

void StudioApp::pointer_move(double x, double y, double dt_seconds) {
  if (mode_ == StudioMode::Panorama) {
    orbit_.pointer_move(x, y, dt_seconds);
  }
}

void StudioApp::pointer_up() {
  if (mode_ == StudioMode::Panorama) {
    orbit_.pointer_up();
  }
}

void StudioApp::wheel(double steps) {
  if (mode_ == StudioMode::Panorama) {
    orbit_.wheel(steps);
  }
}

void StudioApp::set_pan_key(PanKey key, bool pressed) {
  if (mode_ == StudioMode::Panorama) {
    orbit_.set_pan_key(key, pressed);
  }
}

void StudioApp::clear_pan_keys() { orbit_.clear_pan_keys(); }

void StudioApp::set_camera(const Camera& camera) { orbit_.set_camera(camera); }

void StudioApp::set_backend(ComputeBackend backend) {
  backend_ = backend;
  beauty_dirty_ = true;
  refresh_status();
}

void StudioApp::update(double dt_seconds) {
  if (mode_ == StudioMode::Panorama && dt_seconds >= 0.0 && std::isfinite(dt_seconds)) {
    orbit_.update(dt_seconds);
  }
  if (dt_seconds > 1e-4 && std::isfinite(dt_seconds)) {
    const double instant = 1.0 / dt_seconds;
    fps_ = (fps_ <= 0.0) ? instant : (0.9 * fps_ + 0.1 * instant);
  }
  refresh_status();
}

void StudioApp::render() {
  if (frame_.width() != width_ || frame_.height() != height_) {
    frame_ = Image(width_, height_);
  }
  if (mode_ == StudioMode::Panorama) {
    frame_ = PanoramaRenderer::render(panorama_source_, orbit_.camera(), width_, height_,
                                      backend_);
  } else {
    if (beauty_dirty_ || beauty_processed_.width() != width_ ||
        beauty_processed_.height() != height_) {
      beauty_processed_ = portrait_source_;
      const BeautyPipeline pipeline(beauty_params_, backend_);
      pipeline.process(beauty_processed_, &face_);
      beauty_dirty_ = false;
    }
    if (!compare_) {
      frame_ = beauty_processed_;
    } else {
      const int split = width_ / 2;
      constexpr Rgba kDivider{250, 250, 250, 255};
      for (int y = 0; y < height_; ++y) {
        Rgba* dst_row = frame_.row(y);
        const Rgba* before_row = portrait_source_.row(y);
        const Rgba* after_row = beauty_processed_.row(y);
        for (int x = 0; x < width_; ++x) {
          dst_row[x] = (x < split) ? before_row[x] : after_row[x];
        }
        for (int d = -1; d <= 0; ++d) {
          const int dx = split + d;
          if (dx >= 0 && dx < width_) {
            dst_row[dx] = kDivider;
          }
        }
      }
    }
  }
  refresh_status();
}

void StudioApp::refresh_status() {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(1);
  if (mode_ == StudioMode::Panorama) {
    const Camera& cam = orbit_.camera();
    oss << "Panorama | yaw " << cam.yaw_deg() << "  pitch " << cam.pitch_deg() << "  fov "
        << cam.fov_deg() << " | " << fps_ << " FPS";
  } else {
    oss << "Beauty | " << (compare_ ? "BEFORE (left) | AFTER (right)" : "AFTER (full frame)")
        << " | " << fps_ << " FPS";
  }
  oss << " | " << Compute::backend_label();
  oss << " | [1] Panorama  [2] Beauty  [Space] Compare  [S] Save PNG";
  status_ = oss.str();
}

bool StudioApp::save_screenshot(const std::string& path) const {
  if (frame_.empty()) {
    return false;
  }
  try {
    if (ends_with_png(path)) {
      return save_png(path, frame_);
    }
    save_image(path, frame_);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

}  // namespace panobeauty::studio