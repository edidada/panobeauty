#pragma once

#include "panobeauty/image/image.h"

namespace panobeauty::bench {

/// Sentinel returned by psnr_db when the two images are identical.
constexpr double kPerfectPsnrDb = 99.0;

/// RGB PSNR in dB between two equally sized images (peak = 255).
double psnr_db(const Image& a, const Image& b);

/// Windowed luma SSIM (8x8 blocks, C1 = 6.5025, C2 = 58.5225).
double ssim_luma(const Image& a, const Image& b);

/// Standard deviation of luma inside [x0, x0 + width) x [y0, y0 + height).
double region_luma_std(const Image& image, int x0, int y0, int width, int height);

/// Mean luma inside [x0, x0 + width) x [y0, y0 + height).
double region_luma_mean(const Image& image, int x0, int y0, int width, int height);

/// Deterministic pseudo random number in [0, 1) for synthetic test patterns.
double hash01(int x, int y, int seed);

}  // namespace panobeauty::bench