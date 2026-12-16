#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "metrics.h"
#include "panobeauty/accelerator/compute.h"
#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/core/math.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/orbit_controller.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "panobeauty/studio/demo_scene.h"
#include "panobeauty/studio/png_writer.h"
#include "panobeauty/version.h"

namespace {

using panobeauty::BeautyParams;
using panobeauty::BeautyPipeline;
using panobeauty::Compute;
using panobeauty::ComputeBackend;
using panobeauty::Camera;
using panobeauty::CameraState;
using panobeauty::FaceGeometry;
using panobeauty::Image;
using panobeauty::OrbitController;
using panobeauty::PanoramaRenderer;
using panobeauty::Rgba;
using panobeauty::Vec2;
using panobeauty::studio::DemoPortrait;
using panobeauty::studio::make_demo_panorama;
using panobeauty::studio::make_demo_portrait;
using panobeauty::studio::save_png;
namespace metrics = panobeauty::bench;

constexpr double kPi = 3.14159265358979323846;

struct Options {
  bool quick = false;
  bool check = false;
  std::filesystem::path output_dir = "benchmark-report";
  ComputeBackend backend = ComputeBackend::Auto;
};

struct Metric {
  std::string id;
  std::string name;
  std::string category;
  std::string reference;
  std::string display;
  std::string gate_text;
  double value = 0.0;
  bool has_gate = false;
  bool pass = true;
};

struct Rgb {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
};

struct DVec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

struct RayCamera {
  double yaw = 0.0;
  double pitch = 0.0;
  double roll = 0.0;
  double fov = 75.0;
};

std::uint8_t to_u8(double v) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 255.0)));
}

std::string format_number(double value, int decimals) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(decimals) << value;
  return oss.str();
}

Metric& add_metric(std::vector<Metric>& out, const std::string& id, const std::string& name,
                   const std::string& category, double value, const std::string& unit,
                   int decimals, const std::string& reference) {
  Metric m;
  m.id = id;
  m.name = name;
  m.category = category;
  m.value = value;
  m.display = format_number(value, decimals);
  if (!unit.empty()) {
    m.display += " " + unit;
  }
  m.reference = reference;
  out.push_back(std::move(m));
  return out.back();
}

void apply_gate(Metric& m, double gate, bool higher_is_better, const std::string& gate_text) {
  m.has_gate = true;
  m.gate_text = gate_text;
  m.pass = higher_is_better ? (m.value >= gate) : (m.value <= gate);
}

template <typename Fn>
double median_ms(int iterations, Fn&& fn) {
  fn();
  const int count = std::max(1, iterations);
  std::vector<double> samples;
  samples.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    const auto start = std::chrono::steady_clock::now();
    fn();
    const auto end = std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double, std::milli>(end - start).count());
  }
  std::sort(samples.begin(), samples.end());
  return samples[samples.size() / 2];
}

// ---------------------------------------------------------------------------
// Analytic equirectangular test field (periodic in longitude, smooth at poles)
// ---------------------------------------------------------------------------

Rgb analytic_equirect(double u, double v) {
  const double lon = (u * 2.0 - 1.0) * kPi;
  const double lat = (0.5 - v) * kPi;
  const double cl = std::cos(lat);
  const double sl = std::sin(lat);
  Rgb c;
  c.r = 127.5 + 86.0 * cl * std::cos(lon) + 18.0 * sl;
  c.g = 127.5 + 86.0 * cl * std::sin(lon + 0.3) + 24.0 * sl;
  c.b = 127.5 + 70.0 * sl + 30.0 * cl * std::cos(2.0 * lon + 0.7);
  return c;
}

Image make_analytic_equirect(int width, int height) {
  Image image(width, height);
  for (int y = 0; y < height; ++y) {
    const double v = (static_cast<double>(y) + 0.5) / static_cast<double>(height);
    for (int x = 0; x < width; ++x) {
      const double u = (static_cast<double>(x) + 0.5) / static_cast<double>(width);
      const Rgb c = analytic_equirect(u, v);
      Rgba& p = image.pixel(x, y);
      p.r = to_u8(c.r);
      p.g = to_u8(c.g);
      p.b = to_u8(c.b);
      p.a = 255;
    }
  }
  return image;
}

// Independent pinhole -> equirect projection used as the ground truth reference.
DVec3 reference_ray(const RayCamera& cam, double ndc_x, double ndc_y, double aspect) {
  const double yaw = cam.yaw * kPi / 180.0;
  const double pitch = cam.pitch * kPi / 180.0;
  const double roll = cam.roll * kPi / 180.0;
  const double cp = std::cos(pitch);
  const double sp = std::sin(pitch);
  const double cy = std::cos(yaw);
  const double sy = std::sin(yaw);
  const double cr = std::cos(roll);
  const double sr = std::sin(roll);

  const DVec3 forward{cp * sy, sp, cp * cy};
  const DVec3 r0{cy, 0.0, -sy};
  const DVec3 u0{forward.y * r0.z - forward.z * r0.y, forward.z * r0.x - forward.x * r0.z,
                 forward.x * r0.y - forward.y * r0.x};
  const DVec3 right{r0.x * cr + u0.x * sr, r0.y * cr + u0.y * sr, r0.z * cr + u0.z * sr};
  const DVec3 up{u0.x * cr - r0.x * sr, u0.y * cr - r0.y * sr, u0.z * cr - r0.z * sr};

  const double tan_v = std::tan(cam.fov * kPi / 360.0);
  const double tan_h = tan_v * aspect;
  DVec3 dir{forward.x + right.x * ndc_x * tan_h + up.x * ndc_y * tan_v,
            forward.y + right.y * ndc_x * tan_h + up.y * ndc_y * tan_v,
            forward.z + right.z * ndc_x * tan_h + up.z * ndc_y * tan_v};
  const double inv_len = 1.0 / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
  dir.x *= inv_len;
  dir.y *= inv_len;
  dir.z *= inv_len;
  return dir;
}

Rgb reference_color(const RayCamera& cam, double ndc_x, double ndc_y, double aspect) {
  const DVec3 dir = reference_ray(cam, ndc_x, ndc_y, aspect);
  const double lon = std::atan2(dir.x, dir.z);
  const double lat = std::asin(std::clamp(dir.y, -1.0, 1.0));
  const double u = std::clamp((lon + kPi) / (2.0 * kPi), 0.0, 1.0);
  const double v = std::clamp((kPi / 2.0 - lat) / kPi, 0.0, 1.0);
  return analytic_equirect(u, v);
}

Image make_reference_view(const RayCamera& cam, int width, int height) {
  Image image(width, height);
  const double aspect = static_cast<double>(width) / static_cast<double>(height);
  for (int y = 0; y < height; ++y) {
    const double ndc_y = 1.0 - 2.0 * (static_cast<double>(y) + 0.5) / static_cast<double>(height);
    for (int x = 0; x < width; ++x) {
      const double ndc_x =
          2.0 * (static_cast<double>(x) + 0.5) / static_cast<double>(width) - 1.0;
      const Rgb c = reference_color(cam, ndc_x, ndc_y, aspect);
      Rgba& p = image.pixel(x, y);
      p.r = to_u8(c.r);
      p.g = to_u8(c.g);
      p.b = to_u8(c.b);
      p.a = 255;
    }
  }
  return image;
}

CameraState to_camera_state(const RayCamera& c) {
  CameraState s;
  s.yaw_deg = c.yaw;
  s.pitch_deg = c.pitch;
  s.roll_deg = c.roll;
  s.fov_deg = c.fov;
  return s;
}

double mean_luma_columns(const Image& image, int x0, int x1, int y0, int y1) {
  double sum = 0.0;
  std::size_t count = 0;
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const Rgba& p = image.pixel(x, y);
      sum += 0.299 * static_cast<double>(p.r) + 0.587 * static_cast<double>(p.g) +
             0.114 * static_cast<double>(p.b);
      ++count;
    }
  }
  return sum / static_cast<double>(count);
}

double pixel_luma(const Rgba& p) {
  return 0.299 * static_cast<double>(p.r) + 0.587 * static_cast<double>(p.g) +
         0.114 * static_cast<double>(p.b);
}

constexpr double kTestSkinLuma = 0.299 * 205.0 + 0.587 * 150.0 + 0.114 * 125.0;

// Fractional coverage of a dark test mark over the flat skin background.
double dark_coverage(const Rgba& p, double dark_luma) {
  return std::clamp((kTestSkinLuma - pixel_luma(p)) / (kTestSkinLuma - dark_luma), 0.0, 1.0);
}

double coverage_on_row(const Image& image, int y, int x0, int x1, double dark_luma) {
  double sum = 0.0;
  for (int x = x0; x <= x1; ++x) {
    sum += dark_coverage(image.pixel(x, y), dark_luma);
  }
  return sum;
}

std::pair<double, double> coverage_centroid(const Image& image, double dark_luma) {
  double sx = 0.0;
  double sy = 0.0;
  double wsum = 0.0;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const double c = dark_coverage(image.pixel(x, y), dark_luma);
      if (c > 0.0) {
        sx += c * static_cast<double>(x);
        sy += c * static_cast<double>(y);
        wsum += c;
      }
    }
  }
  if (wsum <= 0.0) {
    return {0.0, 0.0};
  }
  return {sx / wsum, sy / wsum};
}

// ---------------------------------------------------------------------------
// Beauty quality suite
// ---------------------------------------------------------------------------

void benchmark_beauty_quality(std::vector<Metric>& metrics,
                              const std::filesystem::path& output_dir, bool save_previews) {
  Compute::set_backend(ComputeBackend::Cpu);
  constexpr Rgba kSkin{205, 150, 125, 255};
  const std::string kCatQ = "美颜·画质";

  // 1) Skin noise reduction (bilateral smoothing on noisy skin-tone patch).
  {
    const int w = 240;
    const int h = 135;
    Image noisy(w, h);
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        Rgba& p = noisy.pixel(x, y);
        p.r = to_u8(205.0 + (metrics::hash01(x, y, 11) - 0.5) * 20.0);
        p.g = to_u8(150.0 + (metrics::hash01(x, y, 12) - 0.5) * 20.0);
        p.b = to_u8(125.0 + (metrics::hash01(x, y, 13) - 0.5) * 20.0);
        p.a = 255;
      }
    }
    const double sigma_before = metrics::region_luma_std(noisy, 8, 8, w - 16, h - 16);
    BeautyParams params;
    params.skin_smoothing = 0.8;
    BeautyPipeline(params).process(noisy);
    const double sigma_after = metrics::region_luma_std(noisy, 8, 8, w - 16, h - 16);
    const double db = 20.0 * (std::log(sigma_before / sigma_after) / std::log(10.0));
    Metric& m = add_metric(metrics, "beauty.skin_noise_reduction_db", "肤色磨皮降噪量", kCatQ, db,
                           "dB", 2,
                           "旗舰商业美颜 SDK（美图/相芯/商汤/字节级）磨皮档位：显著压低肤色高频噪声，同时保留五官边缘");
    apply_gate(m, 4.0, true, ">= 4.00 dB");
  }

  // 2) Edge preservation on a sharp skin-tone feature (bilateral edge stopping).
  {
    const int w = 160;
    const int h = 96;
    Image edge(w, h, kSkin);
    constexpr Rgba kFeature{160, 110, 90, 255};  // still classified as skin tone
    for (int y = 0; y < h; ++y) {
      for (int x = 79; x <= 81; ++x) {
        edge.pixel(x, y) = kFeature;
      }
    }
    const double before = mean_luma_columns(edge, 68, 70, 10, 86) -
                          mean_luma_columns(edge, 79, 81, 10, 86);
    BeautyParams params;
    params.skin_smoothing = 0.8;
    BeautyPipeline(params).process(edge);
    const double after = mean_luma_columns(edge, 68, 70, 10, 86) -
                         mean_luma_columns(edge, 79, 81, 10, 86);
    const double retention = after / before * 100.0;
    Metric& m = add_metric(metrics, "beauty.edge_retention_pct", "磨皮后五官轮廓对比度保留率",
                           kCatQ, retention, "%", 1,
                           "商业双边/导向滤波级磨皮：主要边缘对比度保留 >= 60%");
    apply_gate(m, 60.0, true, ">= 60.0%");
  }

  // 3) Non-skin guard: skin filters must not leak onto non-skin pixels.
  {
    const int w = 160;
    const int h = 96;
    Image guard(w, h);
    constexpr Rgba kBlue{30, 60, 200, 255};
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        guard.pixel(x, y) = (x < 80) ? kSkin : kBlue;
      }
    }
    BeautyParams params;
    params.skin_smoothing = 1.0;
    params.whitening = 0.9;
    params.rosy = 0.9;
    BeautyPipeline(params).process(guard);
    int max_diff = 0;
    for (int y = 0; y < h; ++y) {
      for (int x = 100; x < w; ++x) {
        const Rgba& p = guard.pixel(x, y);
        max_diff = std::max(max_diff, std::abs(static_cast<int>(p.r) - static_cast<int>(kBlue.r)));
        max_diff = std::max(max_diff, std::abs(static_cast<int>(p.g) - static_cast<int>(kBlue.g)));
        max_diff = std::max(max_diff, std::abs(static_cast<int>(p.b) - static_cast<int>(kBlue.b)));
      }
    }
    Metric& m = add_metric(metrics, "beauty.non_skin_leak_lsb", "非肤色区域串色最大误差", kCatQ,
                           static_cast<double>(max_diff), "LSB", 0,
                           "商业 SDK 均要求五官/背景不被肤色滤镜污染（0 串色）");
    apply_gate(m, 0.0, false, "<= 0 LSB");
  }

  // 4) Whitening / rosy tone mapping accuracy (8-bit quantization error).
  {
    constexpr Rgba kToneBase{180, 130, 110, 255};
    Image white(24, 24, kToneBase);
    BeautyParams p_white;
    p_white.whitening = 0.4;
    BeautyPipeline(p_white).process(white);
    const Rgba pw = white.pixel(12, 12);
    const double exp_wr = 180.0 + (255.0 - 180.0) * 0.2 * 0.4;
    const double exp_wg = 130.0 + (255.0 - 130.0) * 0.2 * 0.4;
    const double exp_wb = 110.0 + (255.0 - 110.0) * 0.2 * 0.4;
    const double err_white =
        std::max({std::fabs(static_cast<double>(pw.r) - exp_wr),
                  std::fabs(static_cast<double>(pw.g) - exp_wg),
                  std::fabs(static_cast<double>(pw.b) - exp_wb)});

    Image rosy(24, 24, kToneBase);
    BeautyParams p_rosy;
    p_rosy.rosy = 0.4;
    BeautyPipeline(p_rosy).process(rosy);
    const Rgba pr = rosy.pixel(12, 12);
    const double exp_rr = 180.0 + 14.0 * 0.4;
    const double exp_rg = 130.0 - 3.0 * 0.4;
    const double exp_rb = 110.0 + 4.0 * 0.4;
    const double err_rosy =
        std::max({std::fabs(static_cast<double>(pr.r) - exp_rr),
                  std::fabs(static_cast<double>(pr.g) - exp_rg),
                  std::fabs(static_cast<double>(pr.b) - exp_rb)});
    const double worst = std::max(err_white, err_rosy);
    Metric& m = add_metric(metrics, "beauty.tone_mapping_error_lsb", "美白/红润肤色映射量化误差",
                           kCatQ, worst, "LSB", 2,
                           "商业级肤色提亮/红润：8-bit 量化误差 <= 0.5 LSB");
    apply_gate(m, 0.5, false, "<= 0.50 LSB");
  }

  // 5) Eye magnification geometry accuracy.
  {
    Image eye(400, 300, kSkin);
    constexpr Rgba kDark{40, 28, 24, 255};
    for (int y = 0; y < eye.height(); ++y) {
      for (int x = 0; x < eye.width(); ++x) {
        const int dx = x - 150;
        const int dy = y - 140;
        if (dx * dx + dy * dy < 225) {  // radius 15
          eye.pixel(x, y) = kDark;
        }
      }
    }
    const Image eye_before = eye;
    const double eye_dark_luma = pixel_luma(kDark);
    const double width_before = coverage_on_row(eye, 140, 100, 200, eye_dark_luma);
    FaceGeometry geometry;
    geometry.left_eye = Vec2{150.0, 140.0};
    geometry.right_eye = Vec2{250.0, 140.0};
    BeautyParams params;
    params.big_eyes = 1.0;
    BeautyPipeline(params).process(eye, &geometry);
    const double width_after = coverage_on_row(eye, 140, 100, 200, eye_dark_luma);

    // Solve rd * (1 - 0.35 * (1 - (rd / R)^2)^2) = 15, R = 0.30 * IPD = 30.
    auto source_radius = [](double rd) {
      const double u = rd / 30.0;
      const double f = 1.0 - u * u;
      return rd * (1.0 - 0.35 * f * f);
    };
    double lo = 15.0;
    double hi = 25.0;
    for (int i = 0; i < 100; ++i) {
      const double mid = 0.5 * (lo + hi);
      if (source_radius(mid) < 15.0) {
        lo = mid;
      } else {
        hi = mid;
      }
    }
    const double rd = 0.5 * (lo + hi);
    const double expected_mag = rd / 15.0;
    const double measured_mag = width_after / width_before;
    const double err_pct = std::fabs(measured_mag / expected_mag - 1.0) * 100.0;
    Metric& m = add_metric(metrics, "beauty.eye_magnification_error_pct", "大眼几何放大误差", kCatQ,
                           err_pct, "%", 2,
                           "商业级大眼：几何放大误差 <= 2-3%，ROI 外零变形");
    apply_gate(m, 3.0, false, "<= 3.00%");

    int leak = 0;
    for (int y = 0; y < eye.height(); ++y) {
      for (int x = 0; x < eye.width(); ++x) {
        const double dl = std::hypot(static_cast<double>(x - 150), static_cast<double>(y - 140));
        const double dr = std::hypot(static_cast<double>(x - 250), static_cast<double>(y - 140));
        if (dl > 31.0 && dr > 31.0 && eye.pixel(x, y) != eye_before.pixel(x, y)) {
          ++leak;
        }
      }
    }
    Metric& m_leak = add_metric(metrics, "beauty.eye_warp_roi_leak_pixels", "大眼 ROI 外像素改动数",
                                kCatQ, static_cast<double>(leak), "px", 0,
                                "商业级大眼：作用半径之外像素保持不变（0 泄漏）");
    apply_gate(m_leak, 0.0, false, "<= 0 px");
  }

  // 6) Jaw-line slimming displacement accuracy.
  {
    Image slim(400, 300, kSkin);
    constexpr Rgba kDark{50, 32, 28, 255};
    for (int y = 0; y < slim.height(); ++y) {
      for (int x = 0; x < slim.width(); ++x) {
        const int dx = x - 100;
        const int dy = y - 220;
        if (dx * dx + dy * dy < 16) {  // radius 4
          slim.pixel(x, y) = kDark;
        }
      }
    }
    const Image slim_before = slim;
    const double slim_dark_luma = pixel_luma(kDark);
    FaceGeometry geometry;
    geometry.left_eye = Vec2{150.0, 140.0};
    geometry.right_eye = Vec2{250.0, 140.0};
    geometry.jawline.push_back(Vec2{100.0, 220.0});
    BeautyParams params;
    params.slim_face = 1.0;
    BeautyPipeline(params).process(slim, &geometry);
    const auto c_after = coverage_centroid(slim, slim_dark_luma);

    // Forward-map every source mark pixel through the documented inverse
    // displacement field: the destination q satisfies q + d(q) = source p.
    const double shift = 0.10 * 100.0;  // jaw_max_shift = 0.10 * IPD
    double exp_x = 0.0;
    double exp_y = 0.0;
    int mark_pixels = 0;
    for (int y = 0; y < 300; ++y) {
      for (int x = 0; x < 400; ++x) {
        const int idx = x - 100;
        const int idy = y - 220;
        if (idx * idx + idy * idy >= 16) {
          continue;
        }
        const double px = static_cast<double>(x);
        const double py = static_cast<double>(y);
        double qx = px;
        double qy = py;
        for (int it = 0; it < 60; ++it) {
          const double rx = qx - 200.0;
          const double ry = qy - 175.0;
          const double rlen = std::hypot(rx, ry);
          const double jx = qx - 100.0;
          const double jy = qy - 220.0;
          const double q = std::max(0.0, 1.0 - (jx * jx + jy * jy) / (50.0 * 50.0));
          const double influence = std::min(q * q, 1.0);
          const double d = shift * influence;
          qx = px - (rx / rlen) * d;
          qy = py - (ry / rlen) * d;
        }
        exp_x += qx;
        exp_y += qy;
        ++mark_pixels;
      }
    }
    exp_x /= static_cast<double>(mark_pixels);
    exp_y /= static_cast<double>(mark_pixels);
    const double err_pct = std::hypot(c_after.first - exp_x, c_after.second - exp_y) / shift * 100.0;
    Metric& m = add_metric(metrics, "beauty.slim_displacement_error_pct", "瘦脸轮廓位移误差",
                           kCatQ, err_pct, "%", 2,
                           "商业级瘦脸：轮廓位移误差 <= 5%，ROI 外零变形");
    apply_gate(m, 5.0, false, "<= 5.00%");

    const Rgba& far_after = slim.pixel(380, 10);
    int far_diff = std::max(std::abs(static_cast<int>(far_after.r) - static_cast<int>(slim_before.pixel(380, 10).r)),
                            std::abs(static_cast<int>(far_after.g) - static_cast<int>(slim_before.pixel(380, 10).g)));
    far_diff = std::max(far_diff, std::abs(static_cast<int>(far_after.b) -
                                           static_cast<int>(slim_before.pixel(380, 10).b)));
    Metric& m_far = add_metric(metrics, "beauty.slim_far_region_leak_lsb", "瘦脸远端区域改动误差",
                               kCatQ, static_cast<double>(far_diff), "LSB", 0,
                               "商业级瘦脸：面部轮廓作用区之外保持不变（0 变形）");
    apply_gate(m_far, 0.0, false, "<= 0 LSB");
  }

  // 7) Determinism and alpha preservation on the demo portrait.
  {
    DemoPortrait demo = make_demo_portrait(320, 180);
    BeautyParams params;
    params.skin_smoothing = 0.65;
    params.whitening = 0.35;
    params.rosy = 0.30;
    params.sharpen = 0.25;
    params.slim_face = 0.35;
    params.big_eyes = 0.40;
    BeautyPipeline pipeline(params);
    Image a = demo.image;
    Image b = demo.image;
    pipeline.process(a, &demo.geometry);
    pipeline.process(b, &demo.geometry);
    bool identical = (a.width() == b.width() && a.height() == b.height());
    bool alpha_ok = true;
    if (identical) {
      for (int y = 0; y < a.height() && identical; ++y) {
        for (int x = 0; x < a.width(); ++x) {
          if (a.pixel(x, y) != b.pixel(x, y)) {
            identical = false;
            break;
          }
          if (a.pixel(x, y).a != 255) {
            alpha_ok = false;
          }
        }
      }
    }
    const double score = (identical && alpha_ok) ? 1.0 : 0.0;
    Metric& m = add_metric(metrics, "beauty.determinism_and_alpha", "重复处理逐像素一致且 Alpha 不变",
                           kCatQ, score, "bool", 0,
                           "商业 SDK：确定性输出、Alpha 通道零改动");
    apply_gate(m, 1.0, true, ">= 1");
  }

  if (save_previews) {
    DemoPortrait preview = make_demo_portrait(640, 360);
    save_png((output_dir / "beauty_before.png").string(), preview.image);
    BeautyParams pp;
    pp.skin_smoothing = 0.65;
    pp.whitening = 0.35;
    pp.rosy = 0.30;
    pp.sharpen = 0.25;
    pp.slim_face = 0.35;
    pp.big_eyes = 0.40;
    Image after = preview.image;
    BeautyPipeline(pp).process(after, &preview.geometry);
    save_png((output_dir / "beauty_after.png").string(), after);
  }
}

// ---------------------------------------------------------------------------
// Beauty performance suite
// ---------------------------------------------------------------------------

void benchmark_beauty_performance(std::vector<Metric>& metrics, bool quick, ComputeBackend backend) {
  const std::string kCatP = "美颜·性能";
  Compute::set_backend(backend);
  const std::string backend_label = Compute::backend_label();
  const int bw = quick ? 320 : 1920;
  const int bh = quick ? 180 : 1080;
  const int iterations = quick ? 1 : 3;
  const double megapixels = static_cast<double>(bw) * static_cast<double>(bh) / 1.0e6;

  DemoPortrait demo = make_demo_portrait(bw, bh);

  BeautyParams full_params;
  full_params.skin_smoothing = 0.65;
  full_params.whitening = 0.35;
  full_params.rosy = 0.30;
  full_params.sharpen = 0.25;
  full_params.slim_face = 0.35;
  full_params.big_eyes = 0.40;
  const BeautyPipeline full_pipeline(full_params);
  const double full_ms = median_ms(iterations, [&demo, &full_pipeline]() {
    Image work = demo.image;
    full_pipeline.process(work, &demo.geometry);
  });
  const double full_mps = megapixels / (full_ms / 1000.0);
  const std::string label = quick ? "320x180" : "1080p";

  Metric& m_full = add_metric(
      metrics, "beauty." + label + "_frame_ms",
      "美颜全流程 " + label + " 单帧耗时（" + backend_label + "，含拷贝）", kCatP, full_ms, "ms", 2,
      "对标国内外旗舰 GPU 美颜 SDK：1080p 60fps 预算 16.67 ms/帧（移动端 30fps 预算 33.3 ms）；当前后端 " + backend_label);
  if (!quick) {
    apply_gate(m_full, 1500.0, false, "<= 1500 ms（基线门槛）");
  }
  Metric& m_mps = add_metric(metrics, "beauty." + label + "_throughput_mps",
                             "美颜全流程 " + label + " 处理吞吐（" + backend_label + "）", kCatP,
                             full_mps, "MP/s", 2,
                             "GPU 旗舰管线可达数百 MP/s；当前后端 " + backend_label);
  if (!quick) {
    apply_gate(m_mps, 1.3, true, ">= 1.30 MP/s");
  }

  BeautyParams light_params;
  light_params.whitening = 0.5;
  light_params.rosy = 0.4;
  const BeautyPipeline light_pipeline(light_params);
  const double light_ms = median_ms(iterations, [&demo, &light_pipeline]() {
    Image work = demo.image;
    light_pipeline.process(work);
  });
  Metric& m_light = add_metric(metrics, "beauty." + label + "_light_ms",
                               "美颜轻量档（提亮+红润）" + label + " 单帧耗时（" + backend_label + "）", kCatP,
                               light_ms, "ms", 2,
                               "商业 SDK 轻量滤镜档：1080p 实时 60-120fps（GPU）");
  if (!quick) {
    apply_gate(m_light, 600.0, false, "<= 600 ms（基线门槛）");
  }

  if (!quick) {
    const double budget = 1000.0 / 60.0;
    Metric& m_gap = add_metric(metrics, "beauty.gpu_60fps_speedup_needed",
                               "与 1080p 60fps 预算(16.67ms)差距倍数", kCatP, full_ms / budget, "x",
                               1, "GPU 旗舰美颜：1080p >= 60fps；差距由 SIMD/多线程/GPU 着色器移植收敛");
    (void)m_gap;
  }
}

// ---------------------------------------------------------------------------
// Panorama quality & performance suite
// ---------------------------------------------------------------------------

void benchmark_panorama_quality(std::vector<Metric>& metrics,
                                const std::filesystem::path& output_dir, bool save_previews) {
  Compute::set_backend(ComputeBackend::Cpu);
  const std::string kCatQ = "全景·画质";
  const int ew = 2048;
  const int eh = 1024;
  const int vw = 960;
  const int vh = 540;
  const Image equirect = make_analytic_equirect(ew, eh);

  // 1) Projection accuracy at a generic oblique camera (yaw + pitch + roll).
  {
    const RayCamera rc{37.0, 12.0, 5.0, 75.0};
    const Image rendered =
        PanoramaRenderer::render(equirect, Camera(to_camera_state(rc)), vw, vh);
    const Image reference = make_reference_view(rc, vw, vh);
    const double psnr = metrics::psnr_db(rendered, reference);
    const double ssim = metrics::ssim_luma(rendered, reference);
    Metric& m = add_metric(metrics, "panorama.projection_psnr_db",
                           "全景重投影 PSNR（对比解析参考）", kCatQ, psnr, "dB", 2,
                           "顶级全景播放器/拼接软件（YouTube VR、Quest、Insta360 Studio 级）：重投影几何误差小于 1 像素，等价 PSNR >= 38 dB");
    apply_gate(m, 38.0, true, ">= 38.00 dB");
    Metric& ms = add_metric(metrics, "panorama.projection_ssim", "全景重投影 SSIM", kCatQ, ssim,
                            "", 4, "顶级全景渲染管线：结构相似度 >= 0.98");
    apply_gate(ms, 0.98, true, ">= 0.9800");
    if (save_previews) {
      save_png((output_dir / "pano_view.png").string(), rendered);
      const Image demo_pano = make_demo_panorama(2048, 1024);
      const Image demo_view = PanoramaRenderer::render(
          demo_pano, Camera(CameraState{140.0, 8.0, 0.0, 80.0}), 960, 540);
      save_png((output_dir / "pano_demo.png").string(), demo_view);
    }
  }

  // 2) Seam continuity: yaw = 180 looks straight across the +/-180 degree wrap.
  {
    const RayCamera rc{180.0, 0.0, 0.0, 60.0};
    const Image rendered =
        PanoramaRenderer::render(equirect, Camera(to_camera_state(rc)), vw, vh);
    const Image reference = make_reference_view(rc, vw, vh);
    const double psnr = metrics::psnr_db(rendered, reference);
    Metric& m = add_metric(metrics, "panorama.seam_psnr_db", "±180° 经线接缝视角 PSNR", kCatQ, psnr,
                           "dB", 2, "顶级全景播放器：接缝处逐像素环绕混合无跳变，PSNR >= 38 dB");
    apply_gate(m, 38.0, true, ">= 38.00 dB");
    if (save_previews) {
      save_png((output_dir / "pano_seam.png").string(), rendered);
    }
  }

  // 3) Near-pole stress view: no singularity at the zenith.
  {
    const RayCamera rc{0.0, 85.0, 0.0, 60.0};
    const int pw = 320;
    const int ph = 180;
    const Image rendered =
        PanoramaRenderer::render(equirect, Camera(to_camera_state(rc)), pw, ph);
    const double aspect = static_cast<double>(pw) / static_cast<double>(ph);
    const int cx = pw / 2;
    const int cy = ph / 2;
    const double ndc_x = 2.0 * (static_cast<double>(cx) + 0.5) / static_cast<double>(pw) - 1.0;
    const double ndc_y = 1.0 - 2.0 * (static_cast<double>(cy) + 0.5) / static_cast<double>(ph);
    const Rgb expected = reference_color(rc, ndc_x, ndc_y, aspect);
    const Rgba& got = rendered.pixel(cx, cy);
    const double err = std::max({std::fabs(static_cast<double>(got.r) - expected.r),
                                 std::fabs(static_cast<double>(got.g) - expected.g),
                                 std::fabs(static_cast<double>(got.b) - expected.b)});
    Metric& m = add_metric(metrics, "panorama.pole_center_error_lsb", "天顶极区中心像素最大通道误差",
                           kCatQ, err, "LSB", 2, "顶级全景播放器：极区无奇异点、无 NaN，中心方向采样误差 <= 16 LSB");
    apply_gate(m, 16.0, false, "<= 16.00 LSB");
  }
}

void benchmark_panorama_performance(std::vector<Metric>& metrics, bool quick,
                                    ComputeBackend backend) {
  const std::string kCatP = "全景·性能";
  Compute::set_backend(backend);
  const std::string backend_label = Compute::backend_label();
  const int pw = quick ? 1024 : 4096;
  const int ph = pw / 2;
  const int vw = quick ? 480 : 1920;
  const int vh = quick ? 270 : 1080;
  const int iterations = quick ? 1 : 3;
  const Image pano = make_analytic_equirect(pw, ph);
  const Camera camera(CameraState{25.0, 8.0, 0.0, 80.0});
  const double ms = median_ms(iterations, [&pano, &camera, vw, vh]() {
    Image view = PanoramaRenderer::render(pano, camera, vw, vh);
    (void)view;
  });
  const double mps = (static_cast<double>(vw) * static_cast<double>(vh) / 1.0e6) /
                     (ms / 1000.0);
  const std::string res = std::to_string(pw) + "x" + std::to_string(ph) + " -> " +
                          std::to_string(vw) + "x" + std::to_string(vh);
  Metric& m = add_metric(metrics, "panorama." + std::to_string(pw) + "_frame_ms",
                         "全景 " + res + " 单帧耗时（" + backend_label + "）", kCatP, ms, "ms", 2,
                         "对标国内外旗舰 GPU 全景播放器：8K 等距柱状 -> 1080p 60fps 预算 16.67 ms/帧（120fps 预算 8.33 ms）；当前后端 " + backend_label);
  if (!quick) {
    apply_gate(m, 1200.0, false, "<= 1200 ms（基线门槛）");
  }
  Metric& mt = add_metric(metrics, "panorama." + std::to_string(pw) + "_throughput_mps",
                          "全景 " + res + " 输出吞吐（" + backend_label + "）", kCatP, mps,
                          "MP/s", 2,
                          "GPU 旗舰全景管线：8K 输入 1080p60 输出，吞吐数百 MP/s；当前后端 " + backend_label);
  if (!quick) {
    apply_gate(mt, 1.5, true, ">= 1.50 MP/s");
  }

  if (!quick) {
    const int pw8 = 8192;
    const int ph8 = 4096;
    const Image pano8 = make_analytic_equirect(pw8, ph8);
    const double ms8 = median_ms(1, [&pano8, &camera]() {
      Image view = PanoramaRenderer::render(pano8, camera, 1920, 1080);
      (void)view;
    });
    Metric& m8 = add_metric(metrics, "panorama.8192_frame_ms",
                            "全景 8192x4096 -> 1920x1080 单帧耗时（" + backend_label + "）", kCatP,
                            ms8, "ms", 2,
                            "对标旗舰 GPU 全景播放器：8K -> 1080p 60fps 预算 16.67 ms/帧");
    apply_gate(m8, 2000.0, false, "<= 2000 ms（基线门槛）");
    const double budget = 1000.0 / 60.0;
    Metric& gap = add_metric(metrics, "panorama.gpu_60fps_speedup_needed",
                             "4K->1080p 与 60fps 预算(16.67ms)差距倍数", kCatP, ms / budget, "x", 1,
                             "GPU 旗舰全景播放器：>= 60fps；差距由 GPU 着色器/多线程移植收敛");
    (void)gap;
  }
}

void benchmark_interaction(std::vector<Metric>& metrics) {
  const std::string kCatI = "交互";
  {
    OrbitController controller;
    controller.set_viewport(1280, 720);
    controller.set_camera(Camera(CameraState{}));
    controller.pointer_down(640.0, 360.0);
    // delta_x = -(360 * 720 / 75) = -3456 px gives exactly +360 degrees yaw.
    controller.pointer_move(640.0 - 3456.0, 360.0, 0.0);
    controller.pointer_up();
    double yaw = controller.camera().yaw_deg();
    yaw = std::fmod(yaw + 180.0, 360.0);
    if (yaw < 0.0) {
      yaw += 360.0;
    }
    yaw -= 180.0;
    const double err = std::fabs(yaw);
    Metric& m = add_metric(metrics, "interaction.full_turn_error_deg", "360° 整圈拖拽回中误差",
                           kCatI, err, "deg", 8,
                           "商业全景播放器：整圈拖拽回中误差 < 0.001°（角度环绕归一化无累积误差）");
    apply_gate(m, 1.0e-6, false, "<= 0.000001 deg");
  }
  {
    OrbitController controller;
    controller.set_viewport(1280, 720);
    controller.set_camera(Camera(CameraState{}));
    controller.pointer_down(640.0, 360.0);
    controller.pointer_move(600.0, 360.0, 0.016);
    controller.pointer_up();
    double stop_time = -1.0;
    int stable = 0;
    const double dt = 1.0 / 60.0;
    for (int step = 1; step <= 600; ++step) {
      const CameraState before = controller.camera().state();
      controller.update(dt);
      const CameraState after = controller.camera().state();
      if (after.yaw_deg == before.yaw_deg && after.pitch_deg == before.pitch_deg) {
        ++stable;
      } else {
        stable = 0;
      }
      if (stable >= 30) {
        stop_time = static_cast<double>(step - 29) * dt;
        break;
      }
    }
    if (stop_time < 0.0) {
      stop_time = 10.0;
    }
    Metric& m = add_metric(metrics, "interaction.inertia_stop_time_s", "惯性滑动自然停止时间", kCatI,
                           stop_time, "s", 2, "商业全景播放器：松手惯性平滑减速并在 1.5-3 s 内自然停稳");
    apply_gate(m, 5.0, false, "<= 5.00 s");
  }
}

// ---------------------------------------------------------------------------
// Reporting
// ---------------------------------------------------------------------------

std::string json_escape(const std::string& text) {
  std::string out;
  out.reserve(text.size() + 8);
  for (char ch : text) {
    switch (ch) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out.push_back(ch);
        break;
    }
  }
  return out;
}

std::string html_escape(const std::string& text) {
  std::string out;
  out.reserve(text.size() + 8);
  for (char ch : text) {
    switch (ch) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      default:
        out.push_back(ch);
        break;
    }
  }
  return out;
}

std::string platform_label() {
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#elif defined(__linux__)
  return "linux";
#else
  return "unknown";
#endif
}

struct Summary {
  int total = 0;
  int gated = 0;
  int passed = 0;
  int failed = 0;
};

Summary summarize(const std::vector<Metric>& metrics) {
  Summary s;
  for (const Metric& m : metrics) {
    ++s.total;
    if (m.has_gate) {
      ++s.gated;
      if (m.pass) {
        ++s.passed;
      } else {
        ++s.failed;
      }
    }
  }
  return s;
}

void write_json(const std::filesystem::path& path, const Options& options,
                const std::vector<Metric>& metrics, const Summary& summary) {
  std::ofstream out(path, std::ios::binary);
  out << "{\n";
  out << "  \"project\": \"panobeauty\",\n";
  out << "  \"version\": \"" << json_escape(panobeauty::version_string()) << "\",\n";
  out << "  \"mode\": \"" << (options.quick ? "quick" : "full") << "\",\n";
  out << "  \"platform\": \"" << platform_label() << "\",\n";
  out << "  \"build\": \""
      <<
#ifdef NDEBUG
      "Release"
#else
      "Debug"
#endif
      << "\",\n";
  out << "  \"logical_cores\": " << std::thread::hardware_concurrency() << ",\n";
  out << "  \"requested_backend\": \"" << json_escape(Compute::backend_name(options.backend))
      << "\",\n";
  out << "  \"active_backend\": \"" << json_escape(Compute::backend_name(Compute::active_backend()))
      << "\",\n";
  out << "  \"backend_label\": \"" << json_escape(Compute::backend_label()) << "\",\n";
  out << "  \"gpu_available\": " << (Compute::gpu_available() ? "true" : "false") << ",\n";
  out << "  \"active_device\": {\"api\": \"" << json_escape(Compute::active_device().api)
      << "\", \"name\": \"" << json_escape(Compute::active_device().name)
      << "\", \"is_gpu\": " << (Compute::active_device().is_gpu ? "true" : "false") << "},\n";
  out << "  \"summary\": {\"total\": " << summary.total << ", \"gated\": " << summary.gated
      << ", \"passed\": " << summary.passed << ", \"failed\": " << summary.failed
      << ", \"result\": \"" << (summary.failed == 0 ? "PASS" : "FAIL") << "\"},\n";
  out << "  \"metrics\": [\n";
  for (std::size_t i = 0; i < metrics.size(); ++i) {
    const Metric& m = metrics[i];
    out << "    {\"id\": \"" << json_escape(m.id) << "\", \"name\": \"" << json_escape(m.name)
        << "\", \"category\": \"" << json_escape(m.category) << "\", \"value\": " << std::setprecision(10)
        << m.value << ", \"display\": \"" << json_escape(m.display) << "\", \"gated\": "
        << (m.has_gate ? "true" : "false") << ", \"gate\": \"" << json_escape(m.gate_text)
        << "\", \"pass\": " << (m.pass ? "true" : "false") << ", \"industry_reference\": \""
        << json_escape(m.reference) << "\"}";
    out << (i + 1 < metrics.size() ? ",\n" : "\n");
  }
  out << "  ]\n}\n";
}

void write_markdown(const std::filesystem::path& path, const Options& options,
                    const std::vector<Metric>& metrics, const Summary& summary,
                    bool has_previews) {
  std::ofstream out(path, std::ios::binary);
  out << "# panobeauty 应用效果与性能基准报告\n\n";
  out << "- 版本：" << panobeauty::version_string() << "\n";
  out << "- 模式：" << (options.quick ? "quick（冒烟）" : "full（完整）") << "\n";
  out << "- 平台：" << platform_label() << " / 逻辑核心数 "
      << std::thread::hardware_concurrency() << "\n";
  out << "- 计算后端：" << Compute::backend_label() << "（请求 "
      << Compute::backend_name(options.backend) << "，GPU 可用："
      << (Compute::gpu_available() ? "是" : "否") << "）\n";
  out << "- 构建类型："
      <<
#ifdef NDEBUG
      "Release"
#else
      "Debug"
#endif
      << "\n";
  out << "- 验收门禁：通过 " << summary.passed << " / " << summary.gated << "，失败 "
      << summary.failed << "，结论 " << (summary.failed == 0 ? "PASS" : "FAIL") << "\n\n";
  out << "> 画质指标在确定性 CPU 路径上测量；性能列为当前计算后端（" << Compute::backend_label()
      << "）实测值。运行时动态检测 OpenCL GPU，无 GPU 时回退多线程 CPU；行业顶级指标为 GPU 商用管线公开规格/目标档位。\n\n";

  std::string current_cat;
  for (const Metric& m : metrics) {
    if (m.category != current_cat) {
      current_cat = m.category;
      out << "## " << current_cat << "\n\n";
      out << "| 指标 | 实测 | 验收目标 | 行业顶级参考 | 结论 |\n";
      out << "|---|---:|---|---|---|\n";
    }
    const std::string verdict = m.has_gate ? (m.pass ? "达标" : "未达标") : "记录";
    const std::string gate = m.has_gate ? m.gate_text : "仅记录";
    out << "| " << m.name << " | " << m.display << " | " << gate << " | " << m.reference << " | "
        << verdict << " |\n";
  }

  if (has_previews) {
    out << "\n## 预览图\n\n";
    out << "![应用全景演示](pano_demo.png)\n\n";
    out << "![全景解析参考视图](pano_view.png)\n\n";
    out << "![接缝视角](pano_seam.png)\n\n";
    out << "![美颜前](beauty_before.png) ![美颜后](beauty_after.png)\n";
  }
}

void write_html(const std::filesystem::path& path, const Options& options,
                const std::vector<Metric>& metrics, const Summary& summary, bool has_previews) {
  std::ofstream out(path, std::ios::binary);
  out << "<!doctype html>\n<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n"
         "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
         "<title>panobeauty 应用效果与性能基准报告</title>\n<style>\n"
         "body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI','PingFang SC','Microsoft YaHei',sans-serif;"
         "background:#0d1117;color:#e6edf3;margin:0;padding:32px;line-height:1.55}\n"
         "h1{font-size:26px;margin:0 0 8px}h2{font-size:18px;margin:28px 0 10px;color:#79c0ff}\n"
         ".meta{color:#8b949e;font-size:14px;margin-bottom:18px}\n"
         ".banner{padding:12px 16px;border-radius:8px;font-weight:600;margin:16px 0 24px}\n"
         ".banner.pass{background:#12261e;color:#3fb950;border:1px solid #238636}\n"
         ".banner.fail{background:#2d1214;color:#ff7b72;border:1px solid #da3633}\n"
         "table{border-collapse:collapse;width:100%;margin:8px 0 22px;font-size:14px}\n"
         "th,td{border:1px solid #30363d;padding:8px 10px;text-align:left;vertical-align:top}\n"
         "th{background:#161b22;color:#c9d1d9}td.num{white-space:nowrap;font-variant-numeric:tabular-nums}\n"
         ".ok{color:#3fb950;font-weight:600}.bad{color:#f85149;font-weight:600}.info{color:#8b949e}\n"
         ".preview{display:flex;gap:14px;flex-wrap:wrap}.preview figure{margin:0;max-width:48%}\n"
         ".preview img{width:100%;border-radius:8px;border:1px solid #30363d;display:block}\n"
         "figcaption{color:#8b949e;font-size:13px;margin-top:6px}\n"
         "</style>\n</head>\n<body>\n";
  out << "<h1>panobeauty 应用效果与性能基准报告</h1>\n";
  out << "<div class=\"meta\">版本 " << html_escape(panobeauty::version_string()) << " · "
      << (options.quick ? "quick" : "full") << " · " << platform_label()
      << " · 计算后端 " << html_escape(Compute::backend_label()) << " · 逻辑核心数 "
      << std::thread::hardware_concurrency() << " · 构建 "
      <<
#ifdef NDEBUG
      "Release"
#else
      "Debug"
#endif
      << "</div>\n";
  out << "<div class=\"banner " << (summary.failed == 0 ? "pass" : "fail") << "\">验收门禁：通过 "
      << summary.passed << " / " << summary.gated << "，失败 " << summary.failed << "，结论 "
      << (summary.failed == 0 ? "PASS" : "FAIL") << "</div>\n";
  out << "<p class=\"meta\">画质指标在确定性 CPU 路径上测量；性能列为当前计算后端（"
      << html_escape(Compute::backend_label())
      << "）实测值。运行时动态加载 OpenCL，有 GPU 用 GPU，无 GPU 自动回退原生多线程 CPU。</p>\n";

  std::string current_cat;
  bool table_open = false;
  for (const Metric& m : metrics) {
    if (m.category != current_cat) {
      if (table_open) {
        out << "</tbody></table>\n";
      }
      current_cat = m.category;
      table_open = true;
      out << "<h2>" << html_escape(current_cat) << "</h2>\n";
      out << "<table><thead><tr><th>指标</th><th>实测</th><th>验收目标</th><th>行业顶级参考</th>"
             "<th>结论</th></tr></thead><tbody>\n";
    }
    const std::string cls = m.has_gate ? (m.pass ? "ok" : "bad") : "info";
    const std::string verdict = m.has_gate ? (m.pass ? "达标" : "未达标") : "记录";
    const std::string gate = m.has_gate ? m.gate_text : "仅记录";
    out << "<tr><td>" << html_escape(m.name) << "</td><td class=\"num\">"
        << html_escape(m.display) << "</td><td>" << html_escape(gate) << "</td><td>"
        << html_escape(m.reference) << "</td><td class=\"" << cls << "\">" << verdict
        << "</td></tr>\n";
  }
  if (table_open) {
    out << "</tbody></table>\n";
  }

  if (has_previews) {
    out << "<h2>预览图</h2>\n<div class=\"preview\">\n"
           "<figure><img src=\"pano_demo.png\" alt=\"应用全景演示\"><figcaption>panobeauty 应用内置全景演示（yaw 140°, pitch 8°）</figcaption></figure>\n"
           "<figure><img src=\"pano_view.png\" alt=\"全景解析参考视图\"><figcaption>解析参考场重投影（yaw 37°, pitch 12°, roll 5°）</figcaption></figure>\n"
           "<figure><img src=\"pano_seam.png\" alt=\"接缝视角\"><figcaption>±180° 经线接缝视角（yaw 180°）</figcaption></figure>\n"
           "<figure><img src=\"beauty_before.png\" alt=\"美颜前\"><figcaption>美颜前</figcaption></figure>\n"
           "<figure><img src=\"beauty_after.png\" alt=\"美颜后\"><figcaption>美颜后（大眼/瘦脸/磨皮/美白/红润/锐化）</figcaption></figure>\n"
           "</div>\n";
  }
  out << "</body>\n</html>\n";
}

Options parse_options(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--quick") {
      options.quick = true;
    } else if (arg == "--check") {
      options.check = true;
    } else if (arg == "--output-dir") {
      if (i + 1 >= argc) {
        throw std::invalid_argument("missing value for --output-dir");
      }
      options.output_dir = argv[++i];
    } else if (arg == "--backend") {
      if (i + 1 >= argc) {
        throw std::invalid_argument("missing value for --backend");
      }
      const std::string value = argv[++i];
      if (value == "auto") {
        options.backend = ComputeBackend::Auto;
      } else if (value == "cpu") {
        options.backend = ComputeBackend::Cpu;
      } else if (value == "gpu") {
        options.backend = ComputeBackend::Gpu;
      } else {
        throw std::invalid_argument("invalid --backend value: " + value +
                                    " (expected auto|cpu|gpu)");
      }
    } else if (arg == "--help" || arg == "-h") {
      std::cout << "panobeauty_bench [--quick] [--check] [--backend auto|cpu|gpu] "
                   "[--output-dir <dir>]\n";
      std::exit(0);
    } else {
      throw std::invalid_argument("unknown argument: " + arg);
    }
  }
  return options;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const Options options = parse_options(argc, argv);
    std::filesystem::create_directories(options.output_dir);
    const bool save_previews = !options.quick;

    std::vector<Metric> metrics;
    benchmark_beauty_quality(metrics, options.output_dir, save_previews);
    benchmark_beauty_performance(metrics, options.quick, options.backend);
    benchmark_panorama_quality(metrics, options.output_dir, save_previews);
    benchmark_panorama_performance(metrics, options.quick, options.backend);
    benchmark_interaction(metrics);

    const Summary summary = summarize(metrics);
    // Quality suites forced CPU; leave the process-wide backend reflecting the
    // requested production setting for report metadata.
    Compute::set_backend(options.backend);
    write_json(options.output_dir / "benchmark.json", options, metrics, summary);
    write_markdown(options.output_dir / "benchmark.md", options, metrics, summary, save_previews);
    write_html(options.output_dir / "index.html", options, metrics, summary, save_previews);

    std::cout << "panobeauty " << panobeauty::version_string() << " benchmark ("
              << (options.quick ? "quick" : "full") << ", " << platform_label() << ", "
              << Compute::backend_label() << ", "
              <<
#ifdef NDEBUG
              "Release"
#else
              "Debug"
#endif
              << ")\n";
    for (const Metric& m : metrics) {
      const char* tag = !m.has_gate ? "INFO" : (m.pass ? "PASS" : "FAIL");
      std::cout << "[" << tag << "] " << m.id << " = " << m.display;
      if (m.has_gate) {
        std::cout << "  (gate " << m.gate_text << ")";
      }
      std::cout << '\n';
    }
    std::cout << "summary: " << summary.passed << "/" << summary.gated << " gates passed, "
              << summary.failed << " failed -> " << (summary.failed == 0 ? "PASS" : "FAIL") << '\n';
    std::cout << "report: " << (options.output_dir / "index.html").string() << '\n';

    if (options.check && summary.failed > 0) {
      return 1;
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 2;
  }
}