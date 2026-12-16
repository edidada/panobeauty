#pragma once

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/export.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"

namespace panobeauty {

/// Equirectangular-to-perspective renderer using bilinear sampling (wrap in
/// u, clamp in v). By default (ComputeBackend::Auto) an OpenCL GPU is used
/// when detected at runtime, otherwise the multi-threaded CPU path runs.
class PANOBEAUTY_API PanoramaRenderer {
 public:
  /// Renders `viewport_width x viewport_height` pixels of `equirect` as seen
  /// from `camera`.
  ///
  /// Throws std::invalid_argument when `equirect` is empty or either viewport
  /// dimension is not positive (also rejects viewports larger than
  /// kMaxViewportDimension to avoid accidental gigapixel allocations).
  static Image render(const Image& equirect, const Camera& camera, int viewport_width,
                      int viewport_height, ComputeBackend backend = ComputeBackend::Auto);

  static constexpr int kMaxViewportDimension = 16384;
};

}  // namespace panobeauty