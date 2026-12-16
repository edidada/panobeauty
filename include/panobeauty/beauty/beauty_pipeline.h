#pragma once

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/export.h"
#include "panobeauty/image/image.h"

namespace panobeauty {

/// Beauty pipeline with a deterministic algorithm and a runtime-selectable
/// compute backend.
///
/// Stage order:
///   1. Landmark warps (big_eyes, slim_face)        -- inverse-mapped bilinear sampling
///   2. Skin-masked bilateral smoothing             -- edge preserving
///   3. Skin whitening / rosy tint                  -- skin mask from YCbCr rules
///   4. Global unsharp mask                         -- all pixels
///
/// With ComputeBackend::Auto (the default) an OpenCL GPU is used when present
/// at runtime and a multi-threaded CPU implementation otherwise. With
/// ComputeBackend::Gpu an OpenCL device is required and an OpenCL CPU device
/// (e.g. POCL) is accepted; if no OpenCL runtime is usable the CPU path runs.
/// ComputeBackend::Cpu always runs the deterministic CPU reference path.
///
/// All paths produce the same visual result up to floating point rounding.
/// The class is cheap to copy and thread-compatible: a pipeline object never
/// mutates shared state during process().
class PANOBEAUTY_API BeautyPipeline {
 public:
  explicit BeautyPipeline(BeautyParams params = {},
                          ComputeBackend backend = ComputeBackend::Auto);

  /// Throws std::invalid_argument if params are invalid (see validate()).
  void set_params(const BeautyParams& params);

  const BeautyParams& params() const noexcept { return params_; }

  ComputeBackend backend() const noexcept { return backend_; }

  /// Applies the configured stages to `image` in place.
  ///
  /// Throws std::invalid_argument when `image` is empty, when params are
  /// invalid, or when a warp is requested and the supplied landmarks contain
  /// non-finite coordinates. Landmarks outside the image are harmless.
  /// A null `geometry` simply skips the landmark-driven warps.
  void process(Image& image, const FaceGeometry* geometry = nullptr) const;

 private:
  BeautyParams params_;
  ComputeBackend backend_ = ComputeBackend::Auto;
};

}  // namespace panobeauty