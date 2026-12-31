#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "test_framework.hpp"

namespace {

using panobeauty::BeautyParams;
using panobeauty::BeautyPipeline;
using panobeauty::Camera;
using panobeauty::Compute;
using panobeauty::ComputeBackend;
using panobeauty::ComputeDevice;
using panobeauty::FaceGeometry;
using panobeauty::Image;
using panobeauty::PanoramaRenderer;
using panobeauty::Rgba;
using panobeauty::Vec2;

double rgb_mse(const Image& a, const Image& b) {
  PB_CHECK(a.width() == b.width() && a.height() == b.height());
  double sum = 0.0;
  for (int y = 0; y < a.height(); ++y) {
    for (int x = 0; x < a.width(); ++x) {
      const Rgba& p = a.pixel(x, y);
      const Rgba& q = b.pixel(x, y);
      const double dr = static_cast<double>(p.r) - static_cast<double>(q.r);
      const double dg = static_cast<double>(p.g) - static_cast<double>(q.g);
      const double db = static_cast<double>(p.b) - static_cast<double>(q.b);
      sum += dr * dr + dg * dg + db * db;
    }
  }
  return sum / (3.0 * static_cast<double>(a.width()) * static_cast<double>(a.height()));
}

double psnr_db(const Image& a, const Image& b) {
  const double mse = rgb_mse(a, b);
  if (mse <= 1e-12) {
    return 99.0;
  }
  return 10.0 * std::log10((255.0 * 255.0) / mse);
}

int max_channel_diff(const Image& a, const Image& b) {
  int maximum = 0;
  for (int y = 0; y < a.height(); ++y) {
    for (int x = 0; x < a.width(); ++x) {
      const Rgba& p = a.pixel(x, y);
      const Rgba& q = b.pixel(x, y);
      maximum = std::max(maximum, std::abs(static_cast<int>(p.r) - static_cast<int>(q.r)));
      maximum = std::max(maximum, std::abs(static_cast<int>(p.g) - static_cast<int>(q.g)));
      maximum = std::max(maximum, std::abs(static_cast<int>(p.b) - static_cast<int>(q.b)));
      maximum = std::max(maximum, std::abs(static_cast<int>(p.a) - static_cast<int>(q.a)));
    }
  }
  return maximum;
}

Image make_portrait(int w, int h) {
  Image image(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double nx = (static_cast<double>(x) / w - 0.5) * 2.0;
      const double ny = (static_cast<double>(y) / h - 0.5) * 2.0;
      const bool inside_face = (nx * nx * 1.4 + ny * ny) < 0.45;
      const bool inside_eye_l = ((nx + 0.28) * (nx + 0.28) + (ny + 0.18) * (ny + 0.18)) < 0.008;
      const bool inside_eye_r = ((nx - 0.28) * (nx - 0.28) + (ny + 0.18) * (ny + 0.18)) < 0.008;
      if (inside_eye_l || inside_eye_r) {
        image.pixel(x, y) = Rgba{30, 26, 24, 255};
      } else if (inside_face) {
        const int jitter = ((x * 7 + y * 13) % 11) - 5;
        image.pixel(x, y) = Rgba{static_cast<std::uint8_t>(214 + jitter),
                                 static_cast<std::uint8_t>(166 + jitter),
                                 static_cast<std::uint8_t>(140 + jitter), 255};
      } else {
        image.pixel(x, y) = Rgba{40, 70, 100, 255};
      }
    }
  }
  return image;
}

FaceGeometry make_geometry(int w, int h) {
  const double cx = w * 0.5;
  const double cy = h * 0.5;
  const double scale = std::min(w, h);
  FaceGeometry geometry;
  geometry.left_eye = Vec2{cx - 0.14 * scale, cy - 0.09 * scale};
  geometry.right_eye = Vec2{cx + 0.14 * scale, cy - 0.09 * scale};
  geometry.jawline = {Vec2{cx - 0.30 * scale, cy + 0.02 * scale},
                      Vec2{cx - 0.22 * scale, cy + 0.26 * scale},
                      Vec2{cx, cy + 0.34 * scale},
                      Vec2{cx + 0.22 * scale, cy + 0.26 * scale},
                      Vec2{cx + 0.30 * scale, cy + 0.02 * scale}};
  return geometry;
}

Image make_equirect(int w, int h) {
  Image image(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const double u = (static_cast<double>(x) + 0.5) / w;
      const double v = (static_cast<double>(y) + 0.5) / h;
      image.pixel(x, y) = Rgba{static_cast<std::uint8_t>(u * 255.0),
                               static_cast<std::uint8_t>(v * 255.0),
                               static_cast<std::uint8_t>((0.5 + 0.5 * std::sin(u * 12.0)) * 255.0),
                               255};
    }
  }
  return image;
}

bool gpu_is_active() {
  Compute::set_backend(ComputeBackend::Gpu);
  return Compute::active_backend() == ComputeBackend::Gpu;
}

void restore_backend(ComputeBackend previous) { Compute::set_backend(previous); }

}  // namespace

PB_TEST(compute, enumeration_and_backend_contract) {
  const ComputeBackend previous = Compute::requested_backend();
  const std::vector<ComputeDevice> devices = Compute::enumerate_devices();
  for (const ComputeDevice& device : devices) {
    PB_CHECK(!device.name.empty());
    PB_CHECK(!device.api.empty());
    if (device.is_gpu) {
      PB_CHECK(device.is_opencl || device.is_metal);
    }
    if (device.is_metal) {
      PB_CHECK(device.api == "Metal");
    }
  }
  const std::string diag = Compute::diagnostic();
  // Diagnostics may legitimately be empty when discovery succeeded cleanly.
  (void)diag.size();

  Compute::set_backend(ComputeBackend::Cpu);
  PB_CHECK(Compute::requested_backend() == ComputeBackend::Cpu);
  PB_CHECK(Compute::active_backend() == ComputeBackend::Cpu);
  PB_CHECK(Compute::backend_label().find("CPU") != std::string::npos);

  Compute::set_backend(ComputeBackend::Auto);
  PB_CHECK(Compute::requested_backend() == ComputeBackend::Auto);
  const ComputeBackend auto_backend = Compute::active_backend();
  PB_CHECK(auto_backend == ComputeBackend::Cpu || auto_backend == ComputeBackend::Gpu);
  if (Compute::gpu_available()) {
    PB_CHECK(auto_backend == ComputeBackend::Gpu);
  } else {
    PB_CHECK(auto_backend == ComputeBackend::Cpu);
  }

  ComputeBackend parsed = ComputeBackend::Cpu;
  PB_CHECK(Compute::parse_backend("auto", parsed) && parsed == ComputeBackend::Auto);
  PB_CHECK(Compute::parse_backend("CPU", parsed) == false);
  PB_CHECK(Compute::parse_backend("cpu", parsed) && parsed == ComputeBackend::Cpu);
  PB_CHECK(Compute::parse_backend("gpu", parsed) && parsed == ComputeBackend::Gpu);
  PB_CHECK(std::string(Compute::backend_name(ComputeBackend::Gpu)) == "gpu");
  restore_backend(previous);
}

PB_TEST(compute, gpu_beauty_matches_cpu) {
  const ComputeBackend previous = Compute::requested_backend();
  if (!gpu_is_active()) {
    restore_backend(previous);
    return;
  }

  BeautyParams params;
  params.skin_smoothing = 0.70;
  params.whitening = 0.40;
  params.rosy = 0.30;
  params.slim_face = 0.40;
  params.big_eyes = 0.45;
  params.sharpen = 0.30;

  const int w = 192;
  const int h = 144;
  const Image source = make_portrait(w, h);
  const FaceGeometry geometry = make_geometry(w, h);

  Image cpu_image = source;
  BeautyPipeline cpu_pipeline(params, ComputeBackend::Cpu);
  cpu_pipeline.process(cpu_image, &geometry);

  Image gpu_image = source;
  BeautyPipeline gpu_pipeline(params, ComputeBackend::Gpu);
  gpu_pipeline.process(gpu_image, &geometry);

  Image gpu_second = source;
  gpu_pipeline.process(gpu_second, &geometry);
  PB_CHECK(max_channel_diff(gpu_image, gpu_second) == 0);

  const double psnr = psnr_db(cpu_image, gpu_image);
  const int max_diff = max_channel_diff(cpu_image, gpu_image);
  PB_CHECK(psnr >= 30.0);
  PB_CHECK(max_diff <= 64);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      PB_CHECK(gpu_image.pixel(x, y).a == source.pixel(x, y).a);
    }
  }

  // Also exercise the mask-only path (no landmarks at all).
  BeautyParams tone_only;
  tone_only.skin_smoothing = 0.50;
  tone_only.whitening = 0.25;
  Image cpu_tone = source;
  Image gpu_tone = source;
  BeautyPipeline(tone_only, ComputeBackend::Cpu).process(cpu_tone, nullptr);
  gpu_pipeline.set_params(tone_only);
  gpu_pipeline.process(gpu_tone, nullptr);
  PB_CHECK(psnr_db(cpu_tone, gpu_tone) >= 34.0);

  restore_backend(previous);
}

PB_TEST(compute, gpu_panorama_matches_cpu) {
  const ComputeBackend previous = Compute::requested_backend();
  if (!gpu_is_active()) {
    restore_backend(previous);
    return;
  }

  const Image equirect = make_equirect(320, 160);
  Camera camera;
  camera.set_yaw_deg(35.0);
  camera.set_pitch_deg(10.0);
  camera.set_roll_deg(-5.0);
  camera.set_fov_deg(80.0);

  const Image cpu_image =
      PanoramaRenderer::render(equirect, camera, 200, 112, ComputeBackend::Cpu);
  const Image gpu_image =
      PanoramaRenderer::render(equirect, camera, 200, 112, ComputeBackend::Gpu);
  const Image gpu_second =
      PanoramaRenderer::render(equirect, camera, 200, 112, ComputeBackend::Gpu);

  PB_CHECK(max_channel_diff(gpu_image, gpu_second) == 0);
  const double psnr = psnr_db(cpu_image, gpu_image);
  PB_CHECK(psnr >= 28.0);
  PB_CHECK(max_channel_diff(cpu_image, gpu_image) <= 96);
  restore_backend(previous);
}

PB_TEST(compute, explicit_gpu_request_falls_back_or_reports_cpu_device) {
  const ComputeBackend previous = Compute::requested_backend();
  Compute::set_backend(ComputeBackend::Gpu);
  const ComputeBackend active = Compute::active_backend();
  const ComputeDevice device = Compute::active_device();
  if (active == ComputeBackend::Gpu) {
    PB_CHECK(device.is_opencl || device.is_metal);
    PB_CHECK(!Compute::backend_label().empty());
  } else {
    PB_CHECK(active == ComputeBackend::Cpu);
    PB_CHECK(!device.is_opencl);
    PB_CHECK(Compute::backend_label().find("CPU") != std::string::npos);
  }
  restore_backend(previous);
}