#pragma once

#include <string>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/image/image.h"

namespace panobeauty {
class Camera;
struct BeautyParams;
struct FaceGeometry;
}  // namespace panobeauty

namespace panobeauty::detail {

/// Returns true when a Metal GPU device is available and all compute pipelines
/// compiled successfully. The Metal runtime is created lazily and cached.
bool metal_acquire();

ComputeDevice metal_selected_device();
std::string metal_diagnostic();

/// Metal implementations. Return false on any error so callers can fall back
/// to OpenCL or the CPU path without changing observable behaviour.
bool metal_render_panorama(const Image& equirect, const Camera& camera, int viewport_width,
                           int viewport_height, Image& output);
bool metal_beauty_process(Image& image, const BeautyParams& params,
                          const FaceGeometry* geometry);

}  // namespace panobeauty::detail
