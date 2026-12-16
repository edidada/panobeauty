#pragma once

#include <optional>
#include <vector>

#include "panobeauty/core/math.h"

namespace panobeauty {

/// Tuning parameters for BeautyPipeline. Every field is in [0, 1]; 0 disables
/// the corresponding stage. See docs/ARCHITECTURE.md for the exact formulas.
struct BeautyParams {
  /// Edge-preserving bilateral smoothing on skin-tone pixels (0 = off).
  double skin_smoothing = 0.0;
  /// Skin-tone lift towards white.
  double whitening = 0.0;
  /// Rosy tint on skin-tone pixels (red up, green slightly down).
  double rosy = 0.0;
  /// Global unsharp mask (3x3 Gaussian based).
  double sharpen = 0.0;
  /// Landmark-driven jaw-line pinch warp. Requires FaceGeometry::jawline.
  double slim_face = 0.0;
  /// Landmark-driven eye magnification. Requires at least one eye landmark.
  double big_eyes = 0.0;

  /// Throws std::invalid_argument if a value is NaN, infinite or outside [0, 1].
  void validate() const;

  bool operator==(const BeautyParams& other) const noexcept;
  bool operator!=(const BeautyParams& other) const noexcept { return !(*this == other); }
};

/// Optional face landmarks in image pixel coordinates (pixel centers are at
/// integer coordinates). Missing parts simply disable the dependent warp.
struct FaceGeometry {
  std::optional<Vec2> left_eye;
  std::optional<Vec2> right_eye;
  /// Any number of points along the jaw line (left to right order is not
  /// required). Only used when slim_face > 0.
  std::vector<Vec2> jawline;
};

}  // namespace panobeauty