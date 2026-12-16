#pragma once

#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/export.h"
#include "panobeauty/image/image.h"

namespace panobeauty {

/// Deterministic CPU reference implementation of a real-time beauty pipeline.
///
/// Stage order:
///   1. Landmark warps (big_eyes, slim_face)        -- inverse-mapped bilinear sampling
///   2. Skin-masked bilateral smoothing             -- edge preserving
///   3. Skin whitening / rosy tint                  -- skin mask from YCbCr rules
///   4. Global unsharp mask                         -- all pixels
///
/// All stages are deterministic and side-effect free apart from mutating the
/// supplied image. The class is cheap to copy and thread-compatible: a
/// pipeline object never mutates shared state during process().
class PANOBEAUTY_API BeautyPipeline {
 public:
  explicit BeautyPipeline(BeautyParams params = {});

  /// Throws std::invalid_argument if params are invalid (see validate()).
  void set_params(const BeautyParams& params);

  const BeautyParams& params() const noexcept { return params_; }

  /// Applies the configured stages to `image` in place.
  ///
  /// Throws std::invalid_argument when `image` is empty, when params are
  /// invalid, or when a warp is requested and the supplied landmarks contain
  /// non-finite coordinates. Landmarks outside the image are harmless.
  /// A null `geometry` simply skips the landmark-driven warps.
  void process(Image& image, const FaceGeometry* geometry = nullptr) const;

 private:
  BeautyParams params_;
};

}  // namespace panobeauty