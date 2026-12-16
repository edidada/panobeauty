#pragma once

#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/image/image.h"

namespace panobeauty::studio {

/// Synthetic portrait used by the studio demo and the benchmark suite.
struct DemoPortrait {
  Image image;
  FaceGeometry geometry;
};

/// Deterministic synthetic portrait (skin, eyes, brows, lips, skin texture)
/// sized `width x height`. Throws std::invalid_argument for non-positive sizes.
DemoPortrait make_demo_portrait(int width, int height);

/// Deterministic synthetic equirectangular 360-degree scene (2:1 aspect).
/// All patterns are periodic in longitude so the +/-180 degree seam is
/// continuous. Throws std::invalid_argument for non-positive sizes.
Image make_demo_panorama(int width, int height);

}  // namespace panobeauty::studio