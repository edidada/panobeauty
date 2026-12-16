#pragma once

#include <string>
#include <vector>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/image/image.h"

namespace panobeauty {
class Camera;
struct BeautyParams;
struct FaceGeometry;
}  // namespace panobeauty

namespace panobeauty::detail {

/// Enumerates OpenCL devices through the runtime-loaded ICD loader.
std::vector<ComputeDevice> opencl_enumerate_devices();

/// Returns true when the OpenCL path is usable for the requested mode.
/// Auto only accepts real GPU devices; Gpu also accepts OpenCL CPU devices.
bool opencl_acquire_for_request(ComputeBackend requested);

ComputeDevice opencl_selected_device();
std::string opencl_diagnostic();

/// GPU implementations. Return false on any OpenCL error so callers can fall
/// back to the CPU path without changing observable behaviour.
bool opencl_render_panorama(const Image& equirect, const Camera& camera, int viewport_width,
                            int viewport_height, Image& output);
bool opencl_beauty_process(Image& image, const BeautyParams& params,
                           const FaceGeometry* geometry);

}  // namespace panobeauty::detail