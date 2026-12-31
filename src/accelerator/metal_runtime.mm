#include "accelerator/metal_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "accelerator/metal_kernels.h"
#include "beauty/beauty_internal.h"
#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/core/math.h"
#include "panobeauty/pano/camera.h"

// Objective-C runtime holder. Properties are strongly retained under ARC.
@interface PBMetalRuntime : NSObject
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@property(nonatomic, strong) id<MTLLibrary> library;
@property(nonatomic, strong) id<MTLComputePipelineState> panoPipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> warpPipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> maskHPipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> maskVPipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> bilateralPipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> tonePipeline;
@property(nonatomic, strong) id<MTLComputePipelineState> sharpenPipeline;
@end

@implementation PBMetalRuntime
@end

namespace panobeauty::detail {
namespace {

struct Float2 {
  float x = 0.0f;
  float y = 0.0f;
};

// Keep these POD structs layout-identical to the MSL structs in metal_kernels.h.
struct PanoParams {
  std::int32_t tex_w;
  std::int32_t tex_h;
  std::int32_t out_w;
  std::int32_t out_h;
  float fx;
  float fy;
  float fz;
  float rx;
  float ry;
  float rz;
  float ux;
  float uy;
  float uz;
  float tan_h;
  float tan_v;
};

struct WarpParams {
  std::int32_t w;
  std::int32_t h;
  std::int32_t eyes_count;
  float eye_radius;
  float big_eyes;
  std::int32_t jaw_count;
  float jaw_radius;
  float jaw_max_shift;
  float slim_face;
  std::int32_t have_center;
  float center_x;
  float center_y;
};

struct MaskParams {
  std::int32_t w;
  std::int32_t h;
};

struct BilateralParams {
  std::int32_t w;
  std::int32_t h;
  std::int32_t radius;
  float inv_space;
  float inv_color;
  float strength;
  float whitening;
  float rosy;
};

struct ToneParams {
  std::int32_t w;
  std::int32_t h;
  float whitening;
  float rosy;
};

struct SharpenParams {
  std::int32_t w;
  std::int32_t h;
  float amount;
};

static_assert(sizeof(Float2) == 8, "Metal float2 must be 8 bytes");
static_assert(sizeof(PanoParams) == 60, "PanoParams layout mismatch");
static_assert(sizeof(WarpParams) == 48, "WarpParams layout mismatch");
static_assert(sizeof(MaskParams) == 8, "MaskParams layout mismatch");
static_assert(sizeof(BilateralParams) == 32, "BilateralParams layout mismatch");
static_assert(sizeof(ToneParams) == 16, "ToneParams layout mismatch");
static_assert(sizeof(SharpenParams) == 12, "SharpenParams layout mismatch");

}  // namespace

namespace {

struct MetalStatus {
  bool attempted = false;
  bool ready = false;
  std::string error;
};

MetalStatus& status() {
  static MetalStatus value;
  return value;
}

std::mutex& runtime_mutex() {
  static std::mutex mutex;
  return mutex;
}

PBMetalRuntime* __strong g_runtime = nil;

std::string describe_error(NSError* error) {
  if (error == nil) {
    return "unknown Metal error";
  }
  NSString* description = [error localizedDescription];
  if (description == nil) {
    return "unknown Metal error";
  }
  const char* utf8 = [description UTF8String];
  return utf8 == nullptr ? std::string("unknown Metal error") : std::string(utf8);
}

id<MTLComputePipelineState> create_pipeline(id<MTLDevice> device, id<MTLLibrary> library,
                                            const char* name, std::string& error) {
  NSString* function_name = [NSString stringWithUTF8String:name];
  if (function_name == nil) {
    error = std::string("invalid Metal kernel name: ") + name;
    return nil;
  }
  id<MTLFunction> function = [library newFunctionWithName:function_name];
  if (function == nil) {
    error = std::string("Metal kernel function missing: ") + name;
    return nil;
  }
  NSError* pipeline_error = nil;
  id<MTLComputePipelineState> pipeline =
      [device newComputePipelineStateWithFunction:function error:&pipeline_error];
  if (pipeline == nil) {
    error = std::string("Metal pipeline creation failed for ") + name + ": " +
            describe_error(pipeline_error);
  }
  return pipeline;
}

bool initialize_locked() {
  MetalStatus& st = status();
  id<MTLDevice> device = MTLCreateSystemDefaultDevice();
  if (device == nil) {
    st.error = "no Metal GPU device available";
    return false;
  }
  id<MTLCommandQueue> queue = [device newCommandQueue];
  if (queue == nil) {
    st.error = "Metal command queue creation failed";
    return false;
  }
  NSString* source = [NSString stringWithUTF8String:kMetalKernelSource];
  if (source == nil) {
    st.error = "Metal kernel source encoding failed";
    return false;
  }
  NSError* library_error = nil;
  id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&library_error];
  if (library == nil) {
    st.error = "Metal kernel library build failed: " + describe_error(library_error);
    return false;
  }

  PBMetalRuntime* runtime = [[PBMetalRuntime alloc] init];
  runtime.device = device;
  runtime.queue = queue;
  runtime.library = library;
  std::string pipeline_error;
  runtime.panoPipeline = create_pipeline(device, library, "pano_render", pipeline_error);
  runtime.warpPipeline = create_pipeline(device, library, "beauty_warp", pipeline_error);
  runtime.maskHPipeline = create_pipeline(device, library, "beauty_mask_h", pipeline_error);
  runtime.maskVPipeline = create_pipeline(device, library, "beauty_mask_v", pipeline_error);
  runtime.bilateralPipeline =
      create_pipeline(device, library, "beauty_bilateral", pipeline_error);
  runtime.tonePipeline = create_pipeline(device, library, "beauty_tone", pipeline_error);
  runtime.sharpenPipeline = create_pipeline(device, library, "beauty_sharpen", pipeline_error);
  if (runtime.panoPipeline == nil || runtime.warpPipeline == nil ||
      runtime.maskHPipeline == nil || runtime.maskVPipeline == nil ||
      runtime.bilateralPipeline == nil || runtime.tonePipeline == nil ||
      runtime.sharpenPipeline == nil) {
    st.error = pipeline_error;
    return false;
  }
  g_runtime = runtime;
  st.ready = true;
  st.error.clear();
  return true;
}

bool ensure_ready_locked() {
  MetalStatus& st = status();
  if (st.attempted) {
    return st.ready;
  }
  st.attempted = true;
  @autoreleasepool {
    initialize_locked();
  }
  return st.ready;
}

id<MTLBuffer> make_input_buffer(id<MTLDevice> device, const void* bytes, std::size_t length) {
  return [device newBufferWithBytes:bytes
                             length:static_cast<NSUInteger>(length)
                            options:MTLResourceStorageModeShared];
}

id<MTLBuffer> make_output_buffer(id<MTLDevice> device, std::size_t length) {
  return [device newBufferWithLength:static_cast<NSUInteger>(length)
                             options:MTLResourceStorageModeShared];
}

void encode_dispatch(id<MTLComputeCommandEncoder> encoder, int width, int height) {
  const NSUInteger tg = 16;
  const NSUInteger w = static_cast<NSUInteger>(width);
  const NSUInteger h = static_cast<NSUInteger>(height);
  const MTLSize threads_per_group = MTLSizeMake(tg, tg, 1);
  const MTLSize groups = MTLSizeMake((w + tg - 1) / tg, (h + tg - 1) / tg, 1);
  [encoder dispatchThreadgroups:groups threadsPerThreadgroup:threads_per_group];
}

std::int32_t as_i32(int value) { return static_cast<std::int32_t>(value); }

float as_f32(double value) { return static_cast<float>(value); }

}  // namespace

bool metal_acquire() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  return ensure_ready_locked();
}

ComputeDevice metal_selected_device() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  if (!ensure_ready_locked() || g_runtime == nil) {
    return ComputeDevice{};
  }
  ComputeDevice info;
  info.is_gpu = true;
  info.is_metal = true;
  info.is_opencl = false;
  info.api = "Metal";
  info.platform = "Apple";
  NSString* device_name = g_runtime.device.name;
  if (device_name != nil) {
    const char* utf8 = [device_name UTF8String];
    if (utf8 != nullptr) {
      info.name = utf8;
    }
  }
  if (info.name.empty()) {
    info.name = "Unknown Metal device";
  }
  info.vendor = "Apple";
  NSString* os_version = [[NSProcessInfo processInfo] operatingSystemVersionString];
  if (os_version != nil) {
    const char* utf8 = [os_version UTF8String];
    if (utf8 != nullptr) {
      info.driver_version = utf8;
    }
  }
  info.global_memory_bytes =
      static_cast<std::uint64_t>(g_runtime.device.recommendedMaxWorkingSetSize);
  info.compute_units = 0;
  return info;
}

std::string metal_diagnostic() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  return status().error;
}

bool metal_render_panorama(const Image& equirect, const Camera& camera, int viewport_width,
                           int viewport_height, Image& output) {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  if (!ensure_ready_locked() || g_runtime == nil) {
    return false;
  }
  PBMetalRuntime* runtime = g_runtime;
  const int tex_w = equirect.width();
  const int tex_h = equirect.height();
  const std::size_t in_bytes = equirect.size_bytes();
  const std::size_t out_bytes = static_cast<std::size_t>(viewport_width) *
                                static_cast<std::size_t>(viewport_height) * sizeof(Rgba);

  @autoreleasepool {
    id<MTLBuffer> texture = make_input_buffer(runtime.device, equirect.data(), in_bytes);
    id<MTLBuffer> result = make_output_buffer(runtime.device, out_bytes);
    if (texture == nil || result == nil) {
      return false;
    }

    const Vec3 forward = camera.forward();
    const Vec3 right = camera.right();
    const Vec3 up = camera.up();
    const double aspect =
        static_cast<double>(viewport_width) / static_cast<double>(viewport_height);
    const double tan_v = std::tan(deg_to_rad(camera.fov_deg()) * 0.5);
    const double tan_h = tan_v * aspect;

    PanoParams p{};
    p.tex_w = as_i32(tex_w);
    p.tex_h = as_i32(tex_h);
    p.out_w = as_i32(viewport_width);
    p.out_h = as_i32(viewport_height);
    p.fx = as_f32(forward.x);
    p.fy = as_f32(forward.y);
    p.fz = as_f32(forward.z);
    p.rx = as_f32(right.x);
    p.ry = as_f32(right.y);
    p.rz = as_f32(right.z);
    p.ux = as_f32(up.x);
    p.uy = as_f32(up.y);
    p.uz = as_f32(up.z);
    p.tan_h = as_f32(tan_h);
    p.tan_v = as_f32(tan_v);

    id<MTLCommandBuffer> command = [runtime.queue commandBuffer];
    if (command == nil) {
      return false;
    }
    id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
    if (encoder == nil) {
      return false;
    }
    [encoder setComputePipelineState:runtime.panoPipeline];
    [encoder setBuffer:texture offset:0 atIndex:0];
    [encoder setBuffer:result offset:0 atIndex:1];
    [encoder setBytes:&p length:sizeof(p) atIndex:2];
    encode_dispatch(encoder, viewport_width, viewport_height);
    [encoder endEncoding];

    [command commit];
    [command waitUntilCompleted];
    if (command.error != nil) {
      return false;
    }

    Image rendered(viewport_width, viewport_height);
    std::memcpy(rendered.data(), result.contents, out_bytes);
    output = std::move(rendered);
    return true;
  }
}

bool metal_beauty_process(Image& image, const BeautyParams& params,
                          const FaceGeometry* geometry) {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  if (!ensure_ready_locked() || g_runtime == nil) {
    return false;
  }
  PBMetalRuntime* runtime = g_runtime;
  const int w = image.width();
  const int h = image.height();
  const std::size_t count = image.pixel_count();
  const std::size_t bytes = count * sizeof(Rgba);

  WarpPlan plan;
  bool do_warp = false;
  if ((params.big_eyes > 0.0 || params.slim_face > 0.0) && geometry != nullptr) {
    plan = build_warp_plan(*geometry, params.slim_face, params.big_eyes, w, h);
    do_warp = plan.do_eyes || plan.do_slim;
  }
  const bool needs_mask =
      params.skin_smoothing > 0.0 || params.whitening > 0.0 || params.rosy > 0.0;
  const bool do_sharpen = params.sharpen > 0.0;
  if (!do_warp && !needs_mask && !do_sharpen) {
    return true;
  }

  @autoreleasepool {
    id<MTLBuffer> buffer_a = make_input_buffer(runtime.device, image.data(), bytes);
    if (buffer_a == nil) {
      return false;
    }
    id<MTLBuffer> buffer_b = nil;
    id<MTLBuffer> eye_buffer = nil;
    id<MTLBuffer> jaw_buffer = nil;
    id<MTLBuffer> mask_h_buffer = nil;
    id<MTLBuffer> mask_buffer = nil;

    id<MTLBuffer> source = buffer_a;
    id<MTLBuffer> destination = nil;
    auto prepare_destination = [&]() -> bool {
      if (destination == nil) {
        if (buffer_b == nil) {
          buffer_b = make_output_buffer(runtime.device, bytes);
        }
        if (buffer_b == nil) {
          return false;
        }
        destination = buffer_b;
      }
      return true;
    };
    auto swap_buffers = [&]() {
      id<MTLBuffer> previous_source = source;
      source = destination;
      destination = previous_source;
    };

    id<MTLCommandBuffer> command = [runtime.queue commandBuffer];
    if (command == nil) {
      return false;
    }

    if (do_warp) {
      if (!prepare_destination()) {
        return false;
      }
      const std::size_t eyes_count = plan.eyes.size();
      const std::size_t jaw_count = plan.jawline.size();
      std::vector<Float2> eyes(std::max<std::size_t>(eyes_count, 1U), Float2{0.0f, 0.0f});
      std::vector<Float2> jaw(std::max<std::size_t>(jaw_count, 1U), Float2{0.0f, 0.0f});
      for (std::size_t i = 0; i < eyes_count; ++i) {
        eyes[i] = Float2{as_f32(plan.eyes[i].x), as_f32(plan.eyes[i].y)};
      }
      for (std::size_t i = 0; i < jaw_count; ++i) {
        jaw[i] = Float2{as_f32(plan.jawline[i].x), as_f32(plan.jawline[i].y)};
      }
      eye_buffer = make_input_buffer(runtime.device, eyes.data(), eyes.size() * sizeof(Float2));
      jaw_buffer = make_input_buffer(runtime.device, jaw.data(), jaw.size() * sizeof(Float2));
      if (eye_buffer == nil || jaw_buffer == nil) {
        return false;
      }
      WarpParams p{};
      p.w = as_i32(w);
      p.h = as_i32(h);
      p.eyes_count = as_i32(static_cast<int>(eyes_count));
      p.eye_radius = as_f32(plan.eye_radius);
      p.big_eyes = as_f32(params.big_eyes);
      p.jaw_count = as_i32(static_cast<int>(jaw_count));
      p.jaw_radius = as_f32(plan.jaw_radius);
      p.jaw_max_shift = as_f32(plan.jaw_max_shift);
      p.slim_face = as_f32(params.slim_face);
      p.have_center = plan.have_center ? 1 : 0;
      p.center_x = as_f32(plan.face_center.x);
      p.center_y = as_f32(plan.face_center.y);

      id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
      if (encoder == nil) {
        return false;
      }
      [encoder setComputePipelineState:runtime.warpPipeline];
      [encoder setBuffer:source offset:0 atIndex:0];
      [encoder setBuffer:destination offset:0 atIndex:1];
      [encoder setBytes:&p length:sizeof(p) atIndex:2];
      [encoder setBuffer:eye_buffer offset:0 atIndex:3];
      [encoder setBuffer:jaw_buffer offset:0 atIndex:4];
      encode_dispatch(encoder, w, h);
      [encoder endEncoding];
      swap_buffers();
    }

    if (needs_mask) {
      mask_h_buffer = make_output_buffer(runtime.device, count * sizeof(float));
      mask_buffer = make_output_buffer(runtime.device, count * sizeof(float));
      if (mask_h_buffer == nil || mask_buffer == nil) {
        return false;
      }
      MaskParams p{};
      p.w = as_i32(w);
      p.h = as_i32(h);

      id<MTLComputeCommandEncoder> encoder_h = [command computeCommandEncoder];
      if (encoder_h == nil) {
        return false;
      }
      [encoder_h setComputePipelineState:runtime.maskHPipeline];
      [encoder_h setBuffer:source offset:0 atIndex:0];
      [encoder_h setBuffer:mask_h_buffer offset:0 atIndex:1];
      [encoder_h setBytes:&p length:sizeof(p) atIndex:2];
      encode_dispatch(encoder_h, w, h);
      [encoder_h endEncoding];

      id<MTLComputeCommandEncoder> encoder_v = [command computeCommandEncoder];
      if (encoder_v == nil) {
        return false;
      }
      [encoder_v setComputePipelineState:runtime.maskVPipeline];
      [encoder_v setBuffer:mask_h_buffer offset:0 atIndex:0];
      [encoder_v setBuffer:mask_buffer offset:0 atIndex:1];
      [encoder_v setBytes:&p length:sizeof(p) atIndex:2];
      encode_dispatch(encoder_v, w, h);
      [encoder_v endEncoding];
    }

    if (params.skin_smoothing > 0.0) {
      if (!prepare_destination()) {
        return false;
      }
      const int radius =
          std::clamp(static_cast<int>(std::lround(1.0 + 2.0 * params.skin_smoothing)), 1, 3);
      const double sigma_space = std::max(1.0, static_cast<double>(radius));
      const double sigma_color = 30.0;
      BilateralParams p{};
      p.w = as_i32(w);
      p.h = as_i32(h);
      p.radius = as_i32(radius);
      p.inv_space = as_f32(1.0 / (2.0 * sigma_space * sigma_space));
      p.inv_color = as_f32(1.0 / (2.0 * sigma_color * sigma_color));
      p.strength = as_f32(params.skin_smoothing);
      p.whitening = as_f32(params.whitening);
      p.rosy = as_f32(params.rosy);

      id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
      if (encoder == nil) {
        return false;
      }
      [encoder setComputePipelineState:runtime.bilateralPipeline];
      [encoder setBuffer:source offset:0 atIndex:0];
      [encoder setBuffer:mask_buffer offset:0 atIndex:1];
      [encoder setBuffer:destination offset:0 atIndex:2];
      [encoder setBytes:&p length:sizeof(p) atIndex:3];
      encode_dispatch(encoder, w, h);
      [encoder endEncoding];
      swap_buffers();
    } else if (needs_mask && (params.whitening > 0.0 || params.rosy > 0.0)) {
      if (!prepare_destination()) {
        return false;
      }
      ToneParams p{};
      p.w = as_i32(w);
      p.h = as_i32(h);
      p.whitening = as_f32(params.whitening);
      p.rosy = as_f32(params.rosy);

      id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
      if (encoder == nil) {
        return false;
      }
      [encoder setComputePipelineState:runtime.tonePipeline];
      [encoder setBuffer:source offset:0 atIndex:0];
      [encoder setBuffer:mask_buffer offset:0 atIndex:1];
      [encoder setBuffer:destination offset:0 atIndex:2];
      [encoder setBytes:&p length:sizeof(p) atIndex:3];
      encode_dispatch(encoder, w, h);
      [encoder endEncoding];
      swap_buffers();
    }

    if (do_sharpen) {
      if (!prepare_destination()) {
        return false;
      }
      SharpenParams p{};
      p.w = as_i32(w);
      p.h = as_i32(h);
      p.amount = as_f32(params.sharpen * kSharpenAmount);

      id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
      if (encoder == nil) {
        return false;
      }
      [encoder setComputePipelineState:runtime.sharpenPipeline];
      [encoder setBuffer:source offset:0 atIndex:0];
      [encoder setBuffer:destination offset:0 atIndex:1];
      [encoder setBytes:&p length:sizeof(p) atIndex:2];
      encode_dispatch(encoder, w, h);
      [encoder endEncoding];
      swap_buffers();
    }

    [command commit];
    [command waitUntilCompleted];
    if (command.error != nil) {
      return false;
    }

    Image processed(w, h);
    std::memcpy(processed.data(), source.contents, bytes);
    image = std::move(processed);
    return true;
  }
}

}  // namespace panobeauty::detail
