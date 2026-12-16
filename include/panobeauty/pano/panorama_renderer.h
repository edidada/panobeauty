#pragma once

#include "panobeauty/export.h"
#include "panobeauty/image/image.h"
#include "panobeauty/pano/camera.h"

namespace panobeauty {

/// CPU reference renderer: turns an equirectangular RGBA image into a
/// perspective viewport image using bilinear sampling (wrap in u, clamp in v).
class PANOBEAUTY_API PanoramaRenderer {
 public:
  /// Renders `viewport_width x viewport_height` pixels of `equirect` as seen
  /// from `camera`.
  ///
  /// Throws std::invalid_argument when `equirect` is empty or either viewport
  /// dimension is not positive (also rejects viewports larger than
  /// kMaxViewportDimension to avoid accidental gigapixel allocations).
  static Image render(const Image& equirect, const Camera& camera, int viewport_width,
                      int viewport_height);

  static constexpr int kMaxViewportDimension = 16384;
};

}  // namespace panobeauty