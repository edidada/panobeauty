#include "panobeauty/beauty/beauty_pipeline.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "accelerator/opencl_runtime.h"
#if defined(PANOBEAUTY_HAS_METAL)
#include "accelerator/metal_runtime.h"
#endif
#include "beauty/beauty_internal.h"
#include "core/parallel.h"

namespace panobeauty {

namespace detail {

WarpPlan build_warp_plan(const FaceGeometry& geometry, double slim_face, double big_eyes,
                         int width, int height) {
  WarpPlan plan;
  plan.jawline = geometry.jawline;
  const double min_dim = static_cast<double>(std::min(width, height));

  bool have_pair = geometry.left_eye.has_value() && geometry.right_eye.has_value();
  double interocular = 0.0;
  Vec2 eye_mid{};
  if (have_pair) {
    const Vec2 left = *geometry.left_eye;
    const Vec2 right = *geometry.right_eye;
    interocular = length(right - left);
    if (!(interocular > 1e-6)) {
      have_pair = false;
    } else {
      eye_mid = Vec2{(left.x + right.x) * 0.5, (left.y + right.y) * 0.5};
    }
  }
  plan.have_pair = have_pair;
  plan.interocular = interocular;

  const double scale = have_pair ? interocular : (0.30 * min_dim);
  plan.eye_radius = std::max(2.0, have_pair ? 0.30 * interocular : 0.09 * min_dim);
  plan.jaw_radius = std::max(2.0, 0.50 * scale);
  plan.jaw_max_shift = kSlimShiftPerIpd * scale;

  if (geometry.left_eye) {
    plan.eyes.push_back(*geometry.left_eye);
  }
  if (geometry.right_eye) {
    plan.eyes.push_back(*geometry.right_eye);
  }

  if (have_pair) {
    plan.face_center = Vec2{eye_mid.x, eye_mid.y + 0.35 * interocular};
    plan.have_center = true;
  } else if (!geometry.jawline.empty()) {
    Vec2 sum{};
    for (const Vec2& point : geometry.jawline) {
      sum = sum + point;
    }
    plan.face_center = sum * (1.0 / static_cast<double>(geometry.jawline.size()));
    plan.have_center = true;
  }

  plan.do_eyes = big_eyes > 0.0 && !plan.eyes.empty();
  plan.do_slim = slim_face > 0.0 && !plan.jawline.empty() && plan.have_center;
  return plan;
}

}  // namespace detail

namespace {

using detail::kEyeMagnifyStrength;
using detail::kSharpenAmount;
using detail::kWarmBlueLift;
using detail::kWarmGreenDrop;
using detail::kWarmRedLift;
using detail::kWhiteLift;

std::uint8_t to_u8(double value) noexcept {
  if (!(value > 0.0)) {
    return 0;
  }
  if (value >= 255.0) {
    return 255;
  }
  return static_cast<std::uint8_t>(value + 0.5);
}

struct SampledPixel {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
  double a = 0.0;
};

SampledPixel sample_bilinear_clamped(const Image& image, double x, double y) noexcept {
  const int w = image.width();
  const int h = image.height();
  const double cx = std::clamp(x, 0.0, static_cast<double>(w - 1));
  const double cy = std::clamp(y, 0.0, static_cast<double>(h - 1));
  const double fx_floor = std::floor(cx);
  const double fy_floor = std::floor(cy);
  const int x0 = static_cast<int>(fx_floor);
  const int y0 = static_cast<int>(fy_floor);
  const int x1 = std::min(x0 + 1, w - 1);
  const int y1 = std::min(y0 + 1, h - 1);
  const double tx = cx - fx_floor;
  const double ty = cy - fy_floor;

  const Rgba& p00 = image.pixel(x0, y0);
  const Rgba& p10 = image.pixel(x1, y0);
  const Rgba& p01 = image.pixel(x0, y1);
  const Rgba& p11 = image.pixel(x1, y1);

  const auto blend = [tx, ty](double c00, double c10, double c01, double c11) noexcept {
    const double top = c00 + (c10 - c00) * tx;
    const double bottom = c01 + (c11 - c01) * tx;
    return top + (bottom - top) * ty;
  };

  return SampledPixel{blend(p00.r, p10.r, p01.r, p11.r), blend(p00.g, p10.g, p01.g, p11.g),
                      blend(p00.b, p10.b, p01.b, p11.b), blend(p00.a, p10.a, p01.a, p11.a)};
}

void validate_landmarks(const FaceGeometry& geometry) {
  if (geometry.left_eye && !is_finite(*geometry.left_eye)) {
    throw std::invalid_argument("FaceGeometry: left_eye contains a non-finite coordinate");
  }
  if (geometry.right_eye && !is_finite(*geometry.right_eye)) {
    throw std::invalid_argument("FaceGeometry: right_eye contains a non-finite coordinate");
  }
  for (const Vec2& point : geometry.jawline) {
    if (!is_finite(point)) {
      throw std::invalid_argument("FaceGeometry: jawline contains a non-finite coordinate");
    }
  }
}

Image warp_face(const Image& src, const detail::WarpPlan& plan, double slim_face,
                double big_eyes) {
  const int w = src.width();
  const int h = src.height();
  const bool do_eyes = plan.do_eyes;
  const bool do_slim = plan.do_slim;
  if (!do_eyes && !do_slim) {
    return src;
  }

  Image dst(w, h);
  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      for (int x = 0; x < w; ++x) {
        const double px = static_cast<double>(x);
        const double py = static_cast<double>(y);
        double sx = px;
        double sy = py;

        if (do_eyes) {
          for (const Vec2& eye : plan.eyes) {
            const double dx = px - eye.x;
            const double dy = py - eye.y;
            const double r2 = (dx * dx + dy * dy) / (plan.eye_radius * plan.eye_radius);
            if (r2 < 1.0) {
              const double falloff = 1.0 - r2;
              // Sampling closer to the eye centre stretches its content outwards.
              const double k = big_eyes * kEyeMagnifyStrength * falloff * falloff;
              sx -= dx * k;
              sy -= dy * k;
            }
          }
        }

        if (do_slim) {
          const double dx = px - plan.face_center.x;
          const double dy = py - plan.face_center.y;
          const double dist = std::sqrt(dx * dx + dy * dy);
          if (dist > 1e-6) {
            double influence = 0.0;
            for (const Vec2& jaw_point : plan.jawline) {
              const double jx = px - jaw_point.x;
              const double jy = py - jaw_point.y;
              const double jr2 =
                  (jx * jx + jy * jy) / (plan.jaw_radius * plan.jaw_radius);
              if (jr2 < 1.0) {
                const double f = 1.0 - jr2;
                influence += f * f;
              }
            }
            if (influence > 0.0) {
              const double weight = std::min(influence, 1.0);
              // Sampling further away from the face centre pulls the jaw inwards.
              const double shift = slim_face * plan.jaw_max_shift * weight;
              const double inv = 1.0 / dist;
              sx += dx * inv * shift;
              sy += dy * inv * shift;
            }
          }
        }

        const SampledPixel c = sample_bilinear_clamped(src, sx, sy);
        dst.pixel(x, y) = Rgba{to_u8(c.r), to_u8(c.g), to_u8(c.b), to_u8(c.a)};
      }
    }
  });
  return dst;
}

double skin_probability(const Rgba& pixel) noexcept {
  const double r = pixel.r;
  const double g = pixel.g;
  const double b = pixel.b;
  const double y = 0.299 * r + 0.587 * g + 0.114 * b;
  const double cb = 128.0 - 0.168736 * r - 0.331264 * g + 0.5 * b;
  const double cr = 128.0 + 0.5 * r - 0.418688 * g - 0.081312 * b;
  const bool skin = cr >= 135.0 && cr <= 180.0 && cb >= 85.0 && cb <= 130.0 && y >= 45.0;
  return skin ? 1.0 : 0.0;
}

/// Binary YCbCr skin mask feathered with a separable 5-tap box blur so that
/// filter strengths fade smoothly at the skin boundary.
std::vector<double> build_skin_mask(const Image& image) {
  const int w = image.width();
  const int h = image.height();
  const std::size_t count = image.pixel_count();
  std::vector<double> mask(count, 0.0);
  std::vector<double> temp(count, 0.0);
  constexpr int kRadius = 2;
  constexpr double kInvWindow = 1.0 / static_cast<double>(2 * kRadius + 1);

  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      const Rgba* row = image.row(y);
      const std::size_t row_base = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      for (int x = 0; x < w; ++x) {
        double sum = 0.0;
        for (int k = -kRadius; k <= kRadius; ++k) {
          const int xx = std::clamp(x + k, 0, w - 1);
          sum += skin_probability(row[xx]);
        }
        temp[row_base + static_cast<std::size_t>(x)] = sum * kInvWindow;
      }
    }
  });

  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      for (int x = 0; x < w; ++x) {
        double sum = 0.0;
        for (int k = -kRadius; k <= kRadius; ++k) {
          const int yy = std::clamp(y + k, 0, h - 1);
          sum += temp[static_cast<std::size_t>(yy) * static_cast<std::size_t>(w) +
                      static_cast<std::size_t>(x)];
        }
        mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
             static_cast<std::size_t>(x)] = sum * kInvWindow;
      }
    }
  });
  return mask;
}

Image bilateral_smooth(const Image& image, double strength, const std::vector<double>& mask) {
  const int w = image.width();
  const int h = image.height();
  const int radius = std::clamp(static_cast<int>(std::lround(1.0 + 2.0 * strength)), 1, 3);
  const double sigma_space = std::max(1.0, static_cast<double>(radius));
  const double sigma_color = 30.0;
  const double inv_space = 1.0 / (2.0 * sigma_space * sigma_space);
  const double inv_color = 1.0 / (2.0 * sigma_color * sigma_color);

  Image out(w, h);
  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      for (int x = 0; x < w; ++x) {
        const std::size_t idx =
            static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
        const Rgba& center = image.pixel(x, y);
        const double mask_weight = mask[idx];
        if (mask_weight <= 0.0) {
          out.pixel(x, y) = center;
          continue;
        }

        double sum_r = 0.0;
        double sum_g = 0.0;
        double sum_b = 0.0;
        double weight_sum = 0.0;
        for (int dy = -radius; dy <= radius; ++dy) {
          const int yy = std::clamp(y + dy, 0, h - 1);
          for (int dx = -radius; dx <= radius; ++dx) {
            const int xx = std::clamp(x + dx, 0, w - 1);
            const Rgba& q = image.pixel(xx, yy);
            const double dr = static_cast<double>(q.r) - static_cast<double>(center.r);
            const double dg = static_cast<double>(q.g) - static_cast<double>(center.g);
            const double db = static_cast<double>(q.b) - static_cast<double>(center.b);
            const double color_d2 = dr * dr + dg * dg + db * db;
            const double spatial_d2 = static_cast<double>(dx * dx + dy * dy);
            const double weight = std::exp(-spatial_d2 * inv_space - color_d2 * inv_color);
            sum_r += weight * static_cast<double>(q.r);
            sum_g += weight * static_cast<double>(q.g);
            sum_b += weight * static_cast<double>(q.b);
            weight_sum += weight;
          }
        }

        if (weight_sum <= 0.0) {
          out.pixel(x, y) = center;
          continue;
        }
        const double blend = clamp01(strength * mask_weight);
        const double filtered_r = sum_r / weight_sum;
        const double filtered_g = sum_g / weight_sum;
        const double filtered_b = sum_b / weight_sum;
        const double orig_r = static_cast<double>(center.r);
        const double orig_g = static_cast<double>(center.g);
        const double orig_b = static_cast<double>(center.b);
        out.pixel(x, y) =
            Rgba{to_u8(orig_r + (filtered_r - orig_r) * blend),
                 to_u8(orig_g + (filtered_g - orig_g) * blend),
                 to_u8(orig_b + (filtered_b - orig_b) * blend), center.a};
      }
    }
  });
  return out;
}

void apply_skin_tone(Image& image, const std::vector<double>& mask, double whitening, double rosy) {
  const int w = image.width();
  const int h = image.height();
  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      for (int x = 0; x < w; ++x) {
        const std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                static_cast<std::size_t>(x);
        const double m = mask[idx];
        if (m <= 0.0) {
          continue;
        }
        Rgba& pixel = image.pixel(x, y);
        double r = static_cast<double>(pixel.r);
        double g = static_cast<double>(pixel.g);
        double b = static_cast<double>(pixel.b);
        if (whitening > 0.0) {
          const double wgt = whitening * m * kWhiteLift;
          r += (255.0 - r) * wgt;
          g += (255.0 - g) * wgt;
          b += (255.0 - b) * wgt;
        }
        if (rosy > 0.0) {
          const double wgt = rosy * m;
          r += kWarmRedLift * wgt;
          g -= kWarmGreenDrop * wgt;
          b += kWarmBlueLift * wgt;
        }
        pixel = Rgba{to_u8(r), to_u8(g), to_u8(b), pixel.a};
      }
    }
  });
}

void apply_sharpen(Image& image, double sharpen) {
  const int w = image.width();
  const int h = image.height();
  const double amount = sharpen * kSharpenAmount;
  Image out(w, h);
  detail::parallel_for_rows(h, static_cast<std::size_t>(w), [&](int y_begin, int y_end) {
    for (int y = y_begin; y < y_end; ++y) {
      for (int x = 0; x < w; ++x) {
        double sum_r = 0.0;
        double sum_g = 0.0;
        double sum_b = 0.0;
        for (int dy = -1; dy <= 1; ++dy) {
          const int yy = std::clamp(y + dy, 0, h - 1);
          const int wy = (dy == 0) ? 2 : 1;
          for (int dx = -1; dx <= 1; ++dx) {
            const int xx = std::clamp(x + dx, 0, w - 1);
            const int wx = (dx == 0) ? 2 : 1;
            const double weight = static_cast<double>(wx * wy);
            const Rgba& q = image.pixel(xx, yy);
            sum_r += weight * static_cast<double>(q.r);
            sum_g += weight * static_cast<double>(q.g);
            sum_b += weight * static_cast<double>(q.b);
          }
        }
        const Rgba& pixel = image.pixel(x, y);
        const double low_r = static_cast<double>(to_u8(sum_r / 16.0));
        const double low_g = static_cast<double>(to_u8(sum_g / 16.0));
        const double low_b = static_cast<double>(to_u8(sum_b / 16.0));
        const double r = static_cast<double>(pixel.r);
        const double g = static_cast<double>(pixel.g);
        const double b = static_cast<double>(pixel.b);
        out.pixel(x, y) = Rgba{to_u8(r + (r - low_r) * amount),
                               to_u8(g + (g - low_g) * amount),
                               to_u8(b + (b - low_b) * amount), pixel.a};
      }
    }
  });
  image = std::move(out);
}

}  // namespace

BeautyPipeline::BeautyPipeline(BeautyParams params, ComputeBackend backend)
    : params_(params), backend_(backend) {
  params_.validate();
}

void BeautyPipeline::set_params(const BeautyParams& params) {
  params.validate();
  params_ = params;
}

void BeautyPipeline::process(Image& image, const FaceGeometry* geometry) const {
  params_.validate();
  if (image.empty()) {
    throw std::invalid_argument("BeautyPipeline::process: image must not be empty");
  }

  const bool want_warp =
      (params_.big_eyes > 0.0 || params_.slim_face > 0.0) && geometry != nullptr;
  detail::WarpPlan plan;
  if (want_warp) {
    validate_landmarks(*geometry);
    plan = detail::build_warp_plan(*geometry, params_.slim_face, params_.big_eyes,
                                   image.width(), image.height());
  }

  const bool needs_mask =
      params_.skin_smoothing > 0.0 || params_.whitening > 0.0 || params_.rosy > 0.0;
  const bool has_work = (want_warp && (plan.do_eyes || plan.do_slim)) || needs_mask ||
                        params_.sharpen > 0.0;
  if (!has_work) {
    return;
  }

  ComputeBackend active = backend_;
  if (active == ComputeBackend::Auto) {
    active = Compute::active_backend();
  }
  if (active == ComputeBackend::Gpu) {
#if defined(PANOBEAUTY_HAS_METAL)
    if (detail::metal_beauty_process(image, params_, geometry)) {
      return;
    }
#endif
    if (detail::opencl_beauty_process(image, params_, geometry)) {
      return;
    }
  }

  if (want_warp && (plan.do_eyes || plan.do_slim)) {
    image = warp_face(image, plan, params_.slim_face, params_.big_eyes);
  }

  std::vector<double> mask;
  if (needs_mask) {
    mask = build_skin_mask(image);
  }

  if (params_.skin_smoothing > 0.0) {
    image = bilateral_smooth(image, params_.skin_smoothing, mask);
  }
  if (params_.whitening > 0.0 || params_.rosy > 0.0) {
    apply_skin_tone(image, mask, params_.whitening, params_.rosy);
  }
  if (params_.sharpen > 0.0) {
    apply_sharpen(image, params_.sharpen);
  }
}

}  // namespace panobeauty