#pragma once

#include <vector>

#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/core/math.h"

namespace panobeauty::detail {

// Shared algorithm constants (must match between CPU and OpenCL kernels).
inline constexpr double kEyeMagnifyStrength = 0.35;
inline constexpr double kSlimShiftPerIpd = 0.10;
inline constexpr double kWhiteLift = 0.20;
inline constexpr double kWarmRedLift = 14.0;
inline constexpr double kWarmGreenDrop = 3.0;
inline constexpr double kWarmBlueLift = 4.0;
inline constexpr double kSharpenAmount = 0.80;

/// Precomputed landmark warp description shared by CPU and GPU stages.
struct WarpPlan {
  bool do_eyes = false;
  bool do_slim = false;
  bool have_pair = false;
  bool have_center = false;
  double interocular = 0.0;
  double eye_radius = 0.0;
  double jaw_radius = 0.0;
  double jaw_max_shift = 0.0;
  Vec2 face_center{};
  std::vector<Vec2> eyes;
  std::vector<Vec2> jawline;
};

WarpPlan build_warp_plan(const FaceGeometry& geometry, double slim_face, double big_eyes,
                         int width, int height);

}  // namespace panobeauty::detail