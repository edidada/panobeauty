#include <cstdint>
#include <iostream>

#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/image/image.h"
#include "panobeauty/image/io.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "panobeauty/version.h"

// End-to-end quickstart: synthesizes an equirectangular panorama, renders two
// perspective viewports, and runs the full beauty pipeline on a synthetic
// skin-tone "portrait". All outputs are written as binary PPM files into the
// current working directory.

int main() {
  using namespace panobeauty;

  std::cout << "panobeauty " << version_string() << " quickstart\n";

  // 1) Synthetic 1024x512 equirectangular panorama: sky gradient, ground, sun.
  const int w = 1024;
  const int h = 512;
  Image equirect(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(w);
      const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(h);
      Rgba color;
      if (v < 0.5) {
        const double t = v / 0.5;  // 0 at zenith .. 1 at horizon
        color = Rgba{static_cast<std::uint8_t>(40.0 + 150.0 * t),
                     static_cast<std::uint8_t>(90.0 + 120.0 * t),
                     static_cast<std::uint8_t>(190.0 + 40.0 * t), 255};
      } else {
        const double t = (v - 0.5) / 0.5;  // 0 at horizon .. 1 at nadir
        color = Rgba{static_cast<std::uint8_t>(46.0 - 18.0 * t),
                     static_cast<std::uint8_t>(110.0 - 30.0 * t),
                     static_cast<std::uint8_t>(54.0 - 18.0 * t), 255};
      }
      // The equirect is 2:1, so longitude differences span twice the u range.
      const double du = (u - 0.56) * 2.0;
      const double dv = v - 0.22;
      if (du * du + dv * dv < 0.0008) {
        color = Rgba{255, 240, 180, 255};
      }
      equirect.pixel(x, y) = color;
    }
  }
  save_image("equirect.ppm", equirect);

  // 2) Render two perspective viewports.
  CameraState state;
  state.yaw_deg = 35.0;
  state.pitch_deg = 12.0;
  state.fov_deg = 90.0;
  save_image("view_a.ppm", PanoramaRenderer::render(equirect, Camera(state), 640, 360));

  state.yaw_deg = -120.0;
  state.pitch_deg = -15.0;
  state.fov_deg = 70.0;
  save_image("view_b.ppm", PanoramaRenderer::render(equirect, Camera(state), 640, 360));

  // 3) Beauty pipeline on a synthetic skin-tone portrait with light noise.
  const int pw = 160;
  const int ph = 160;
  Image portrait(pw, ph);
  for (int y = 0; y < ph; ++y) {
    for (int x = 0; x < pw; ++x) {
      const int noise = ((x * 37 + y * 17) % 11) - 5;
      portrait.pixel(x, y) = Rgba{static_cast<std::uint8_t>(224 + noise),
                                  static_cast<std::uint8_t>(172 + noise),
                                  static_cast<std::uint8_t>(140 + noise), 255};
    }
  }

  BeautyParams params;
  params.skin_smoothing = 0.6;
  params.whitening = 0.3;
  params.rosy = 0.2;
  params.sharpen = 0.4;
  params.slim_face = 0.5;
  params.big_eyes = 0.5;

  FaceGeometry geometry;
  geometry.left_eye = Vec2{58.0, 68.0};
  geometry.right_eye = Vec2{102.0, 68.0};
  geometry.jawline.push_back(Vec2{40.0, 112.0});
  geometry.jawline.push_back(Vec2{80.0, 128.0});
  geometry.jawline.push_back(Vec2{120.0, 112.0});

  BeautyPipeline(params).process(portrait, &geometry);
  save_image("portrait_beauty.ppm", portrait);

  std::cout << "wrote equirect.ppm, view_a.ppm, view_b.ppm, portrait_beauty.ppm\n";
  return 0;
}