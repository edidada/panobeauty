#include "metrics.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace panobeauty::bench {
namespace {

double luma_of(const panobeauty::Rgba& p) {
  return 0.299 * static_cast<double>(p.r) + 0.587 * static_cast<double>(p.g) +
         0.114 * static_cast<double>(p.b);
}

void require_same_size(const panobeauty::Image& a, const panobeauty::Image& b) {
  if (a.width() != b.width() || a.height() != b.height() || a.empty()) {
    throw std::invalid_argument("metrics: images must be non-empty and equally sized");
  }
}

}  // namespace

double hash01(int x, int y, int seed) {
  std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1u ^
                    static_cast<std::uint32_t>(y) * 0x85EBCA77u ^
                    static_cast<std::uint32_t>(seed) * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return static_cast<double>(h & 0x00FFFFFFu) / 16777216.0;
}

double psnr_db(const Image& a, const Image& b) {
  require_same_size(a, b);
  double sum = 0.0;
  const std::size_t count = a.pixel_count();
  for (int y = 0; y < a.height(); ++y) {
    const panobeauty::Rgba* pa = a.row(y);
    const panobeauty::Rgba* pb = b.row(y);
    for (int x = 0; x < a.width(); ++x) {
      const double dr = static_cast<double>(pa[x].r) - static_cast<double>(pb[x].r);
      const double dg = static_cast<double>(pa[x].g) - static_cast<double>(pb[x].g);
      const double db = static_cast<double>(pa[x].b) - static_cast<double>(pb[x].b);
      sum += dr * dr + dg * dg + db * db;
    }
  }
  const double mse = sum / static_cast<double>(count * 3u);
  if (mse <= 0.0) {
    return kPerfectPsnrDb;
  }
  return 10.0 * (std::log(255.0 * 255.0 / mse) / std::log(10.0));
}

double ssim_luma(const Image& a, const Image& b) {
  require_same_size(a, b);
  constexpr int kBlock = 8;
  constexpr double kC1 = 6.5025;    // (0.01 * 255)^2
  constexpr double kC2 = 58.5225;   // (0.03 * 255)^2
  const int width = a.width();
  const int height = a.height();
  if (width < kBlock || height < kBlock) {
    return 1.0;
  }
  double total = 0.0;
  int blocks = 0;
  for (int by = 0; by + kBlock <= height; by += kBlock) {
    for (int bx = 0; bx + kBlock <= width; bx += kBlock) {
      double sum_x = 0.0;
      double sum_y = 0.0;
      for (int y = by; y < by + kBlock; ++y) {
        for (int x = bx; x < bx + kBlock; ++x) {
          sum_x += luma_of(a.pixel(x, y));
          sum_y += luma_of(b.pixel(x, y));
        }
      }
      const double n = static_cast<double>(kBlock * kBlock);
      const double mu_x = sum_x / n;
      const double mu_y = sum_y / n;
      double var_x = 0.0;
      double var_y = 0.0;
      double cov = 0.0;
      for (int y = by; y < by + kBlock; ++y) {
        for (int x = bx; x < bx + kBlock; ++x) {
          const double dx = luma_of(a.pixel(x, y)) - mu_x;
          const double dy = luma_of(b.pixel(x, y)) - mu_y;
          var_x += dx * dx;
          var_y += dy * dy;
          cov += dx * dy;
        }
      }
      var_x /= n;
      var_y /= n;
      cov /= n;
      const double numerator = (2.0 * mu_x * mu_y + kC1) * (2.0 * cov + kC2);
      const double denominator =
          (mu_x * mu_x + mu_y * mu_y + kC1) * (var_x + var_y + kC2);
      total += numerator / denominator;
      ++blocks;
    }
  }
  return (blocks > 0) ? total / static_cast<double>(blocks) : 1.0;
}

double region_luma_std(const Image& image, int x0, int y0, int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("metrics: region must be positive");
  }
  double sum = 0.0;
  double sum_sq = 0.0;
  std::size_t count = 0;
  for (int y = y0; y < y0 + height; ++y) {
    for (int x = x0; x < x0 + width; ++x) {
      const double v = luma_of(image.pixel(x, y));
      sum += v;
      sum_sq += v * v;
      ++count;
    }
  }
  const double mean = sum / static_cast<double>(count);
  const double variance = std::max(0.0, sum_sq / static_cast<double>(count) - mean * mean);
  return std::sqrt(variance);
}

double region_luma_mean(const Image& image, int x0, int y0, int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("metrics: region must be positive");
  }
  double sum = 0.0;
  std::size_t count = 0;
  for (int y = y0; y < y0 + height; ++y) {
    for (int x = x0; x < x0 + width; ++x) {
      sum += luma_of(image.pixel(x, y));
      ++count;
    }
  }
  return sum / static_cast<double>(count);
}

}  // namespace panobeauty::bench