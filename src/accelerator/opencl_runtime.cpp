#include "accelerator/opencl_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "accelerator/opencl_kernels.h"
#include "beauty/beauty_internal.h"
#include "panobeauty/beauty/beauty_params.h"
#include "panobeauty/core/math.h"
#include "panobeauty/pano/camera.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

#if defined(_WIN32)
#  define PB_CL_CALL __stdcall
#else
#  define PB_CL_CALL
#endif

namespace panobeauty::detail {
namespace {

// Minimal OpenCL ABI declarations (no build-time OpenCL headers required).
using cl_int = std::int32_t;
using cl_uint = std::uint32_t;
using cl_ulong = std::uint64_t;
using cl_bitfield = std::uint64_t;
using cl_mem_flags = cl_bitfield;
struct _cl_platform_id;
struct _cl_device_id;
struct _cl_context;
struct _cl_command_queue;
struct _cl_mem;
struct _cl_program;
struct _cl_kernel;
struct _cl_event;
using cl_platform_id = _cl_platform_id*;
using cl_device_id = _cl_device_id*;
using cl_context = _cl_context*;
using cl_command_queue = _cl_command_queue*;
using cl_mem = _cl_mem*;
using cl_program = _cl_program*;
using cl_kernel = _cl_kernel*;
using cl_event = _cl_event*;
using cl_context_properties = std::intptr_t;

constexpr cl_int kClSuccess = 0;
constexpr cl_bitfield kClDeviceTypeGpu = 1ULL << 2;
constexpr cl_bitfield kClDeviceTypeCpu = 1ULL << 1;
constexpr cl_uint kClDeviceType = 0x1000;
constexpr cl_uint kClDeviceMaxComputeUnits = 0x1002;
constexpr cl_uint kClDeviceGlobalMemSize = 0x101F;
constexpr cl_uint kClDeviceName = 0x102B;
constexpr cl_uint kClDeviceVendor = 0x102C;
constexpr cl_uint kClDriverVersion = 0x102D;
constexpr cl_uint kClDeviceVersion = 0x102F;
constexpr cl_uint kClPlatformName = 0x0902;
constexpr cl_uint kClProgramBuildLog = 0x1183;
constexpr cl_mem_flags kClMemReadWrite = 1ULL << 0;
constexpr cl_mem_flags kClMemCopyHostPtr = 1ULL << 5;
constexpr cl_uint kClTrue = 1;

struct ClApi {
  cl_int(PB_CL_CALL* clGetPlatformIDs)(cl_uint, cl_platform_id*, cl_uint*) = nullptr;
  cl_int(PB_CL_CALL* clGetPlatformInfo)(cl_platform_id, cl_uint, std::size_t, void*,
                                        std::size_t*) = nullptr;
  cl_int(PB_CL_CALL* clGetDeviceIDs)(cl_platform_id, cl_bitfield, cl_uint, cl_device_id*,
                                     cl_uint*) = nullptr;
  cl_int(PB_CL_CALL* clGetDeviceInfo)(cl_device_id, cl_uint, std::size_t, void*,
                                      std::size_t*) = nullptr;
  cl_context(PB_CL_CALL* clCreateContext)(const cl_context_properties*, cl_uint,
                                          const cl_device_id*,
                                          void(PB_CL_CALL*)(const char*, const void*, std::size_t,
                                                            void*),
                                          void*, cl_int*) = nullptr;
  cl_int(PB_CL_CALL* clReleaseContext)(cl_context) = nullptr;
  cl_command_queue(PB_CL_CALL* clCreateCommandQueue)(cl_context, cl_device_id, cl_bitfield,
                                                     cl_int*) = nullptr;
  cl_int(PB_CL_CALL* clReleaseCommandQueue)(cl_command_queue) = nullptr;
  cl_mem(PB_CL_CALL* clCreateBuffer)(cl_context, cl_mem_flags, std::size_t, void*, cl_int*) =
      nullptr;
  cl_int(PB_CL_CALL* clReleaseMemObject)(cl_mem) = nullptr;
  cl_int(PB_CL_CALL* clEnqueueWriteBuffer)(cl_command_queue, cl_mem, cl_uint, std::size_t,
                                           std::size_t, const void*, cl_uint, const cl_event*,
                                           cl_event*) = nullptr;
  cl_int(PB_CL_CALL* clEnqueueReadBuffer)(cl_command_queue, cl_mem, cl_uint, std::size_t,
                                          std::size_t, void*, cl_uint, const cl_event*,
                                          cl_event*) = nullptr;
  cl_program(PB_CL_CALL* clCreateProgramWithSource)(cl_context, cl_uint, const char**, const std::size_t*,
                                                     cl_int*) = nullptr;
  cl_int(PB_CL_CALL* clReleaseProgram)(cl_program) = nullptr;
  cl_int(PB_CL_CALL* clBuildProgram)(cl_program, cl_uint, const cl_device_id*, const char*,
                                     void(PB_CL_CALL*)(cl_program, void*), void*) = nullptr;
  cl_int(PB_CL_CALL* clGetProgramBuildInfo)(cl_program, cl_device_id, cl_uint, std::size_t, void*,
                                            std::size_t*) = nullptr;
  cl_kernel(PB_CL_CALL* clCreateKernel)(cl_program, const char*, cl_int*) = nullptr;
  cl_int(PB_CL_CALL* clReleaseKernel)(cl_kernel) = nullptr;
  cl_int(PB_CL_CALL* clSetKernelArg)(cl_kernel, cl_uint, std::size_t, const void*) = nullptr;
  cl_int(PB_CL_CALL* clEnqueueNDRangeKernel)(cl_command_queue, cl_kernel, cl_uint, const std::size_t*,
                                             const std::size_t*, const std::size_t*, cl_uint,
                                             const cl_event*, cl_event*) = nullptr;
};

void* open_opencl_library() {
#if defined(_WIN32)
  return static_cast<void*>(LoadLibraryA("OpenCL.dll"));
#elif defined(__APPLE__)
  void* handle = dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL", RTLD_LAZY | RTLD_LOCAL);
  if (handle == nullptr) {
    handle = dlopen("libOpenCL.dylib", RTLD_LAZY | RTLD_LOCAL);
  }
  return handle;
#else
  void* handle = dlopen("libOpenCL.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (handle == nullptr) {
    handle = dlopen("libOpenCL.so", RTLD_LAZY | RTLD_LOCAL);
  }
  return handle;
#endif
}

template <typename Fn>
bool load_symbol(void* library, const char* name, Fn& out) {
  void* symbol = nullptr;
#if defined(_WIN32)
  FARPROC proc = GetProcAddress(static_cast<HMODULE>(library), name);
  if (proc == nullptr) {
    return false;
  }
  static_assert(sizeof(symbol) == sizeof(proc), "unexpected FARPROC size");
  std::memcpy(&symbol, &proc, sizeof(symbol));
#else
  symbol = dlsym(library, name);
  if (symbol == nullptr) {
    return false;
  }
#endif
  static_assert(sizeof(Fn) == sizeof(symbol), "unexpected function pointer size");
  std::memcpy(&out, &symbol, sizeof(out));
  return true;
}

bool load_api(void* library, ClApi& api, std::string& error) {
  struct Symbol {
    const char* name;
    void* target;
  };
  const Symbol symbols[] = {
      {"clGetPlatformIDs", &api.clGetPlatformIDs},
      {"clGetPlatformInfo", &api.clGetPlatformInfo},
      {"clGetDeviceIDs", &api.clGetDeviceIDs},
      {"clGetDeviceInfo", &api.clGetDeviceInfo},
      {"clCreateContext", &api.clCreateContext},
      {"clReleaseContext", &api.clReleaseContext},
      {"clCreateCommandQueue", &api.clCreateCommandQueue},
      {"clReleaseCommandQueue", &api.clReleaseCommandQueue},
      {"clCreateBuffer", &api.clCreateBuffer},
      {"clReleaseMemObject", &api.clReleaseMemObject},
      {"clEnqueueWriteBuffer", &api.clEnqueueWriteBuffer},
      {"clEnqueueReadBuffer", &api.clEnqueueReadBuffer},
      {"clCreateProgramWithSource", &api.clCreateProgramWithSource},
      {"clReleaseProgram", &api.clReleaseProgram},
      {"clBuildProgram", &api.clBuildProgram},
      {"clGetProgramBuildInfo", &api.clGetProgramBuildInfo},
      {"clCreateKernel", &api.clCreateKernel},
      {"clReleaseKernel", &api.clReleaseKernel},
      {"clSetKernelArg", &api.clSetKernelArg},
      {"clEnqueueNDRangeKernel", &api.clEnqueueNDRangeKernel},
  };
  for (const Symbol& symbol : symbols) {
    void* raw = nullptr;
    if (!load_symbol(library, symbol.name, raw)) {
      error = std::string("OpenCL symbol missing: ") + symbol.name;
      return false;
    }
    std::memcpy(symbol.target, &raw, sizeof(raw));
  }
  return true;
}

template <typename T>
bool query_scalar(ClApi& api, cl_device_id device, cl_uint param, T& value) {
  return api.clGetDeviceInfo(device, param, sizeof(T), &value, nullptr) == kClSuccess;
}

std::string query_device_string(ClApi& api, cl_device_id device, cl_uint param) {
  std::size_t size = 0;
  if (api.clGetDeviceInfo(device, param, 0, nullptr, &size) != kClSuccess || size == 0) {
    return {};
  }
  std::vector<char> buffer(size, '\0');
  if (api.clGetDeviceInfo(device, param, size, buffer.data(), nullptr) != kClSuccess) {
    return {};
  }
  return std::string(buffer.data());
}

std::string query_platform_string(ClApi& api, cl_platform_id platform, cl_uint param) {
  std::size_t size = 0;
  if (api.clGetPlatformInfo(platform, param, 0, nullptr, &size) != kClSuccess || size == 0) {
    return {};
  }
  std::vector<char> buffer(size, '\0');
  if (api.clGetPlatformInfo(platform, param, size, buffer.data(), nullptr) != kClSuccess) {
    return {};
  }
  return std::string(buffer.data());
}

struct RawDevice {
  ComputeDevice info;
  cl_platform_id platform = nullptr;
  cl_device_id device = nullptr;
};

struct Runtime {
  bool discovery_attempted = false;
  bool library_loaded = false;
  ClApi api;
  std::vector<RawDevice> devices;
  std::string discovery_error;

  bool build_attempted = false;
  bool build_ok = false;
  int build_device_index = -1;
  cl_context context = nullptr;
  cl_command_queue queue = nullptr;
  cl_program program = nullptr;
  cl_kernel k_pano = nullptr;
  cl_kernel k_warp = nullptr;
  cl_kernel k_mask_h = nullptr;
  cl_kernel k_mask_v = nullptr;
  cl_kernel k_bilateral = nullptr;
  cl_kernel k_tone = nullptr;
  cl_kernel k_sharpen = nullptr;
  std::string build_error;
};

Runtime& runtime() {
  static Runtime instance;
  return instance;
}

std::mutex& runtime_mutex() {
  static std::mutex mutex;
  return mutex;
}

void release_context_locked(Runtime& r) {
  if (r.k_pano != nullptr) {
    r.api.clReleaseKernel(r.k_pano);
    r.k_pano = nullptr;
  }
  if (r.k_warp != nullptr) {
    r.api.clReleaseKernel(r.k_warp);
    r.k_warp = nullptr;
  }
  if (r.k_mask_h != nullptr) {
    r.api.clReleaseKernel(r.k_mask_h);
    r.k_mask_h = nullptr;
  }
  if (r.k_mask_v != nullptr) {
    r.api.clReleaseKernel(r.k_mask_v);
    r.k_mask_v = nullptr;
  }
  if (r.k_bilateral != nullptr) {
    r.api.clReleaseKernel(r.k_bilateral);
    r.k_bilateral = nullptr;
  }
  if (r.k_tone != nullptr) {
    r.api.clReleaseKernel(r.k_tone);
    r.k_tone = nullptr;
  }
  if (r.k_sharpen != nullptr) {
    r.api.clReleaseKernel(r.k_sharpen);
    r.k_sharpen = nullptr;
  }
  if (r.program != nullptr) {
    r.api.clReleaseProgram(r.program);
    r.program = nullptr;
  }
  if (r.queue != nullptr) {
    r.api.clReleaseCommandQueue(r.queue);
    r.queue = nullptr;
  }
  if (r.context != nullptr) {
    r.api.clReleaseContext(r.context);
    r.context = nullptr;
  }
}

void ensure_discovered_locked(Runtime& r) {
  if (r.discovery_attempted) {
    return;
  }
  r.discovery_attempted = true;
  void* library = open_opencl_library();
  if (library == nullptr) {
    r.discovery_error = "OpenCL runtime library not found";
    return;
  }
  if (!load_api(library, r.api, r.discovery_error)) {
    return;
  }
  r.library_loaded = true;
  cl_uint platform_count = 0;
  if (r.api.clGetPlatformIDs(0, nullptr, &platform_count) != kClSuccess || platform_count == 0) {
    r.discovery_error = "no OpenCL platforms reported by ICD loader";
    return;
  }
  std::vector<cl_platform_id> platforms(platform_count);
  if (r.api.clGetPlatformIDs(platform_count, platforms.data(), nullptr) != kClSuccess) {
    r.discovery_error = "clGetPlatformIDs failed";
    return;
  }
  for (cl_platform_id platform : platforms) {
    const std::string platform_name = query_platform_string(r.api, platform, kClPlatformName);
    cl_uint device_count = 0;
    if (r.api.clGetDeviceIDs(platform, kClDeviceTypeGpu | kClDeviceTypeCpu, 0, nullptr,
                             &device_count) != kClSuccess ||
        device_count == 0) {
      continue;
    }
    std::vector<cl_device_id> devices(device_count);
    if (r.api.clGetDeviceIDs(platform, kClDeviceTypeGpu | kClDeviceTypeCpu, device_count,
                             devices.data(), nullptr) != kClSuccess) {
      continue;
    }
    for (cl_device_id device : devices) {
      RawDevice raw;
      raw.platform = platform;
      raw.device = device;
      ComputeDevice& info = raw.info;
      info.is_opencl = true;
      info.api = "OpenCL";
      info.platform = platform_name;
      cl_bitfield type = 0;
      if (query_scalar(r.api, device, kClDeviceType, type)) {
        info.is_gpu = (type & kClDeviceTypeGpu) != 0;
      }
      info.name = query_device_string(r.api, device, kClDeviceName);
      if (info.name.empty()) {
        info.name = "Unknown OpenCL device";
      }
      info.vendor = query_device_string(r.api, device, kClDeviceVendor);
      info.driver_version = query_device_string(r.api, device, kClDriverVersion);
      const std::string device_version = query_device_string(r.api, device, kClDeviceVersion);
      if (!device_version.empty()) {
        if (!info.driver_version.empty()) {
          info.driver_version += " / ";
        }
        info.driver_version += device_version;
      }
      cl_ulong mem_size = 0;
      if (query_scalar(r.api, device, kClDeviceGlobalMemSize, mem_size)) {
        info.global_memory_bytes = static_cast<std::uint64_t>(mem_size);
      }
      cl_uint compute_units = 0;
      if (query_scalar(r.api, device, kClDeviceMaxComputeUnits, compute_units)) {
        info.compute_units = static_cast<std::uint32_t>(compute_units);
      }
      r.devices.push_back(std::move(raw));
    }
  }
  if (r.devices.empty()) {
    r.discovery_error = "OpenCL ICD loader present but no GPU/CPU devices found";
  } else {
    r.discovery_error.clear();
  }
}

cl_kernel create_kernel_locked(Runtime& r, const char* name) {
  cl_int err = 0;
  cl_kernel kernel = r.api.clCreateKernel(r.program, name, &err);
  return (err == kClSuccess) ? kernel : nullptr;
}

bool build_context_locked(Runtime& r, int device_index) {
  ensure_discovered_locked(r);
  if (!r.library_loaded) {
    return false;
  }
  if (r.build_attempted) {
    return r.build_ok && r.build_device_index == device_index;
  }
  r.build_attempted = true;
  r.build_device_index = device_index;
  r.build_ok = false;
  if (device_index < 0) {
    return false;
  }
  const RawDevice& raw = r.devices[static_cast<std::size_t>(device_index)];
  cl_int err = 0;
  r.context = r.api.clCreateContext(nullptr, 1, &raw.device, nullptr, nullptr, &err);
  if (r.context == nullptr || err != kClSuccess) {
    r.build_error = "clCreateContext failed (code " + std::to_string(err) + ")";
    release_context_locked(r);
    return false;
  }
  r.queue = r.api.clCreateCommandQueue(r.context, raw.device, 0, &err);
  if (r.queue == nullptr || err != kClSuccess) {
    r.build_error = "clCreateCommandQueue failed (code " + std::to_string(err) + ")";
    release_context_locked(r);
    return false;
  }
  const char* source = kOpenClKernelSource;
  const std::size_t source_len = std::strlen(source);
  r.program = r.api.clCreateProgramWithSource(r.context, 1, &source, &source_len, &err);
  if (r.program == nullptr || err != kClSuccess) {
    r.build_error = "clCreateProgramWithSource failed (code " + std::to_string(err) + ")";
    release_context_locked(r);
    return false;
  }
  err = r.api.clBuildProgram(r.program, 1, &raw.device, "", nullptr, nullptr);
  if (err != kClSuccess) {
    std::string log;
    std::size_t log_size = 0;
    if (r.api.clGetProgramBuildInfo(r.program, raw.device, kClProgramBuildLog, 0, nullptr,
                                    &log_size) == kClSuccess &&
        log_size > 1) {
      std::vector<char> buffer(log_size, '\0');
      if (r.api.clGetProgramBuildInfo(r.program, raw.device, kClProgramBuildLog, log_size,
                                      buffer.data(), nullptr) == kClSuccess) {
        log.assign(buffer.data());
      }
    }
    if (log.size() > 4000) {
      log.resize(4000);
    }
    r.build_error = "OpenCL kernel build failed (code " + std::to_string(err) + "): " + log;
    release_context_locked(r);
    return false;
  }
  r.k_pano = create_kernel_locked(r, "pano_render");
  r.k_warp = create_kernel_locked(r, "beauty_warp");
  r.k_mask_h = create_kernel_locked(r, "beauty_mask_h");
  r.k_mask_v = create_kernel_locked(r, "beauty_mask_v");
  r.k_bilateral = create_kernel_locked(r, "beauty_bilateral");
  r.k_tone = create_kernel_locked(r, "beauty_tone");
  r.k_sharpen = create_kernel_locked(r, "beauty_sharpen");
  if (r.k_pano == nullptr || r.k_warp == nullptr || r.k_mask_h == nullptr ||
      r.k_mask_v == nullptr || r.k_bilateral == nullptr || r.k_tone == nullptr ||
      r.k_sharpen == nullptr) {
    r.build_error = "OpenCL kernel lookup failed";
    release_context_locked(r);
    return false;
  }
  r.build_ok = true;
  r.build_error.clear();
  return true;
}

struct ClBuffer {
  Runtime* owner = nullptr;
  cl_mem mem = nullptr;

  ClBuffer() = default;
  ClBuffer(const ClBuffer&) = delete;
  ClBuffer& operator=(const ClBuffer&) = delete;
  ClBuffer(ClBuffer&& other) noexcept : owner(other.owner), mem(other.mem) { other.mem = nullptr; }
  ClBuffer& operator=(ClBuffer&& other) noexcept {
    if (this != &other) {
      release();
      owner = other.owner;
      mem = other.mem;
      other.mem = nullptr;
    }
    return *this;
  }
  ~ClBuffer() { release(); }

  void release() noexcept {
    if (mem != nullptr && owner != nullptr) {
      owner->api.clReleaseMemObject(mem);
    }
    mem = nullptr;
  }
};

ClBuffer create_buffer(Runtime& r, std::size_t bytes, const void* host_copy) {
  ClBuffer buffer;
  buffer.owner = &r;
  cl_int err = 0;
  const std::size_t size = std::max<std::size_t>(bytes, 1);
  if (host_copy != nullptr) {
    buffer.mem = r.api.clCreateBuffer(r.context, kClMemReadWrite | kClMemCopyHostPtr, size,
                                      const_cast<void*>(host_copy), &err);
  } else {
    buffer.mem = r.api.clCreateBuffer(r.context, kClMemReadWrite, size, nullptr, &err);
  }
  if (err != kClSuccess) {
    buffer.mem = nullptr;
  }
  return buffer;
}

template <typename T>
bool set_arg(Runtime& r, cl_kernel kernel, cl_uint index, const T& value) {
  return r.api.clSetKernelArg(kernel, index, sizeof(T), &value) == kClSuccess;
}

bool launch_2d(Runtime& r, cl_kernel kernel, std::size_t width, std::size_t height) {
  const std::size_t global[2] = {width, height};
  return r.api.clEnqueueNDRangeKernel(r.queue, kernel, 2, nullptr, global, nullptr, 0, nullptr,
                                      nullptr) == kClSuccess;
}

bool read_buffer(Runtime& r, cl_mem mem, std::size_t bytes, void* host) {
  return r.api.clEnqueueReadBuffer(r.queue, mem, kClTrue, 0, bytes, host, 0, nullptr, nullptr) ==
         kClSuccess;
}

struct Float2 {
  float x;
  float y;
};
static_assert(sizeof(Float2) == 8, "OpenCL float2 must be tightly packed");

std::int32_t as_i32(int value) { return static_cast<std::int32_t>(value); }
float as_f32(double value) { return static_cast<float>(value); }

}  // namespace

std::vector<ComputeDevice> opencl_enumerate_devices() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  ensure_discovered_locked(r);
  std::vector<ComputeDevice> result;
  result.reserve(r.devices.size());
  for (const RawDevice& device : r.devices) {
    result.push_back(device.info);
  }
  return result;
}

bool opencl_acquire_for_request(ComputeBackend requested) {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  ensure_discovered_locked(r);
  if (!r.library_loaded) {
    return false;
  }
  int gpu_index = -1;
  int cpu_index = -1;
  for (std::size_t i = 0; i < r.devices.size(); ++i) {
    const bool is_gpu = r.devices[i].info.is_gpu;
    if (is_gpu && gpu_index < 0) {
      gpu_index = static_cast<int>(i);
    }
    if (!is_gpu && cpu_index < 0) {
      cpu_index = static_cast<int>(i);
    }
  }
  const int chosen = gpu_index >= 0 ? gpu_index
                                    : (requested == ComputeBackend::Gpu ? cpu_index : -1);
  if (chosen < 0) {
    if (requested == ComputeBackend::Auto) {
      r.discovery_error = "no OpenCL GPU device detected; using native CPU";
    }
    return false;
  }
  if (!build_context_locked(r, chosen)) {
    return false;
  }
  if (requested == ComputeBackend::Auto &&
      !r.devices[static_cast<std::size_t>(chosen)].info.is_gpu) {
    return false;
  }
  return true;
}

ComputeDevice opencl_selected_device() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  if (!r.build_ok || r.build_device_index < 0 ||
      static_cast<std::size_t>(r.build_device_index) >= r.devices.size()) {
    return ComputeDevice{};
  }
  return r.devices[static_cast<std::size_t>(r.build_device_index)].info;
}

std::string opencl_diagnostic() {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  if (!r.build_error.empty()) {
    return r.build_error;
  }
  return r.discovery_error;
}

bool opencl_render_panorama(const Image& equirect, const Camera& camera, int viewport_width,
                            int viewport_height, Image& output) {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  if (!r.build_ok) {
    return false;
  }
  const int tex_w = equirect.width();
  const int tex_h = equirect.height();
  const std::size_t in_bytes = equirect.size_bytes();
  const std::size_t out_bytes =
      static_cast<std::size_t>(viewport_width) * static_cast<std::size_t>(viewport_height) * 4U;

  ClBuffer texture = create_buffer(r, in_bytes, equirect.data());
  ClBuffer result = create_buffer(r, out_bytes, nullptr);
  if (texture.mem == nullptr || result.mem == nullptr) {
    return false;
  }

  const Vec3 forward = camera.forward();
  const Vec3 right = camera.right();
  const Vec3 up = camera.up();
  const double aspect =
      static_cast<double>(viewport_width) / static_cast<double>(viewport_height);
  const double tan_v = std::tan(deg_to_rad(camera.fov_deg()) * 0.5);
  const double tan_h = tan_v * aspect;

  const cl_mem tex_mem = texture.mem;
  const cl_mem out_mem = result.mem;
  cl_kernel kernel = r.k_pano;
  bool ok = true;
  ok = ok && set_arg(r, kernel, 0, tex_mem);
  ok = ok && set_arg(r, kernel, 1, as_i32(tex_w));
  ok = ok && set_arg(r, kernel, 2, as_i32(tex_h));
  ok = ok && set_arg(r, kernel, 3, out_mem);
  ok = ok && set_arg(r, kernel, 4, as_i32(viewport_width));
  ok = ok && set_arg(r, kernel, 5, as_i32(viewport_height));
  ok = ok && set_arg(r, kernel, 6, as_f32(forward.x));
  ok = ok && set_arg(r, kernel, 7, as_f32(forward.y));
  ok = ok && set_arg(r, kernel, 8, as_f32(forward.z));
  ok = ok && set_arg(r, kernel, 9, as_f32(right.x));
  ok = ok && set_arg(r, kernel, 10, as_f32(right.y));
  ok = ok && set_arg(r, kernel, 11, as_f32(right.z));
  ok = ok && set_arg(r, kernel, 12, as_f32(up.x));
  ok = ok && set_arg(r, kernel, 13, as_f32(up.y));
  ok = ok && set_arg(r, kernel, 14, as_f32(up.z));
  ok = ok && set_arg(r, kernel, 15, as_f32(tan_h));
  ok = ok && set_arg(r, kernel, 16, as_f32(tan_v));
  if (!ok ||
      !launch_2d(r, kernel, static_cast<std::size_t>(viewport_width),
                 static_cast<std::size_t>(viewport_height))) {
    return false;
  }

  Image rendered(viewport_width, viewport_height);
  if (!read_buffer(r, out_mem, out_bytes, rendered.data())) {
    return false;
  }
  output = std::move(rendered);
  return true;
}

bool opencl_beauty_process(Image& image, const BeautyParams& params,
                           const FaceGeometry* geometry) {
  std::lock_guard<std::mutex> lock(runtime_mutex());
  Runtime& r = runtime();
  if (!r.build_ok) {
    return false;
  }
  const int w = image.width();
  const int h = image.height();
  const std::size_t count = image.pixel_count();
  const std::size_t bytes = count * 4U;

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

  ClBuffer buffer_a = create_buffer(r, bytes, image.data());
  if (buffer_a.mem == nullptr) {
    return false;
  }
  ClBuffer buffer_b;
  auto ensure_temp = [&r, &buffer_b, bytes]() -> bool {
    if (buffer_b.mem == nullptr) {
      buffer_b = create_buffer(r, bytes, nullptr);
    }
    return buffer_b.mem != nullptr;
  };

  cl_mem source = buffer_a.mem;
  cl_mem destination = nullptr;
  auto prepare_destination = [&]() -> bool {
    if (destination == nullptr) {
      if (buffer_b.mem == nullptr) {
        if (!ensure_temp()) {
          return false;
        }
      }
      destination = buffer_b.mem;
    }
    return true;
  };
  auto swap_buffers = [&]() {
    const cl_mem previous_source = source;
    source = destination;
    destination = previous_source;
  };

  if (do_warp) {
    if (!prepare_destination()) {
      return false;
    }
    const std::size_t eyes_count = plan.eyes.size();
    const std::size_t jaw_count = plan.jawline.size();
    std::vector<Float2> eyes(std::max<std::size_t>(eyes_count, 1U));
    std::vector<Float2> jaw(std::max<std::size_t>(jaw_count, 1U));
    for (std::size_t i = 0; i < eyes_count; ++i) {
      eyes[i] = Float2{as_f32(plan.eyes[i].x), as_f32(plan.eyes[i].y)};
    }
    for (std::size_t i = 0; i < jaw_count; ++i) {
      jaw[i] = Float2{as_f32(plan.jawline[i].x), as_f32(plan.jawline[i].y)};
    }
    ClBuffer eye_buffer = create_buffer(r, eyes.size() * sizeof(Float2), eyes.data());
    ClBuffer jaw_buffer = create_buffer(r, jaw.size() * sizeof(Float2), jaw.data());
    if (eye_buffer.mem == nullptr || jaw_buffer.mem == nullptr) {
      return false;
    }
    const cl_mem eye_mem = eye_buffer.mem;
    const cl_mem jaw_mem = jaw_buffer.mem;
    cl_kernel kernel = r.k_warp;
    bool ok = true;
    ok = ok && set_arg(r, kernel, 0, source);
    ok = ok && set_arg(r, kernel, 1, destination);
    ok = ok && set_arg(r, kernel, 2, as_i32(w));
    ok = ok && set_arg(r, kernel, 3, as_i32(h));
    ok = ok && set_arg(r, kernel, 4, as_i32(static_cast<int>(eyes_count)));
    ok = ok && set_arg(r, kernel, 5, eye_mem);
    ok = ok && set_arg(r, kernel, 6, as_f32(plan.eye_radius));
    ok = ok && set_arg(r, kernel, 7, as_f32(params.big_eyes));
    ok = ok && set_arg(r, kernel, 8, as_i32(static_cast<int>(jaw_count)));
    ok = ok && set_arg(r, kernel, 9, jaw_mem);
    ok = ok && set_arg(r, kernel, 10, as_f32(plan.jaw_radius));
    ok = ok && set_arg(r, kernel, 11, as_f32(plan.jaw_max_shift));
    ok = ok && set_arg(r, kernel, 12, as_f32(params.slim_face));
    ok = ok && set_arg(r, kernel, 13, as_i32(plan.have_center ? 1 : 0));
    ok = ok && set_arg(r, kernel, 14, as_f32(plan.face_center.x));
    ok = ok && set_arg(r, kernel, 15, as_f32(plan.face_center.y));
    if (!ok || !launch_2d(r, kernel, static_cast<std::size_t>(w), static_cast<std::size_t>(h))) {
      return false;
    }
    swap_buffers();
  }

  ClBuffer mask_h;
  ClBuffer mask;
  if (needs_mask) {
    mask_h = create_buffer(r, count * sizeof(float), nullptr);
    mask = create_buffer(r, count * sizeof(float), nullptr);
    if (mask_h.mem == nullptr || mask.mem == nullptr) {
      return false;
    }
    const cl_mem mask_h_mem = mask_h.mem;
    const cl_mem mask_mem = mask.mem;
    bool ok = true;
    ok = ok && set_arg(r, r.k_mask_h, 0, source);
    ok = ok && set_arg(r, r.k_mask_h, 1, mask_h_mem);
    ok = ok && set_arg(r, r.k_mask_h, 2, as_i32(w));
    ok = ok && set_arg(r, r.k_mask_h, 3, as_i32(h));
    ok = ok && launch_2d(r, r.k_mask_h, static_cast<std::size_t>(w),
                         static_cast<std::size_t>(h));
    ok = ok && set_arg(r, r.k_mask_v, 0, mask_h_mem);
    ok = ok && set_arg(r, r.k_mask_v, 1, mask_mem);
    ok = ok && set_arg(r, r.k_mask_v, 2, as_i32(w));
    ok = ok && set_arg(r, r.k_mask_v, 3, as_i32(h));
    ok = ok && launch_2d(r, r.k_mask_v, static_cast<std::size_t>(w),
                         static_cast<std::size_t>(h));
    if (!ok) {
      return false;
    }
  }

  const cl_mem mask_mem = mask.mem;
  if (params.skin_smoothing > 0.0) {
    if (!prepare_destination()) {
      return false;
    }
    const int radius =
        std::clamp(static_cast<int>(std::lround(1.0 + 2.0 * params.skin_smoothing)), 1, 3);
    const double sigma_space = std::max(1.0, static_cast<double>(radius));
    const float inv_space = as_f32(1.0 / (2.0 * sigma_space * sigma_space));
    const float inv_color = as_f32(1.0 / (2.0 * 30.0 * 30.0));
    cl_kernel kernel = r.k_bilateral;
    bool ok = true;
    ok = ok && set_arg(r, kernel, 0, source);
    ok = ok && set_arg(r, kernel, 1, mask_mem);
    ok = ok && set_arg(r, kernel, 2, destination);
    ok = ok && set_arg(r, kernel, 3, as_i32(w));
    ok = ok && set_arg(r, kernel, 4, as_i32(h));
    ok = ok && set_arg(r, kernel, 5, as_i32(radius));
    ok = ok && set_arg(r, kernel, 6, inv_space);
    ok = ok && set_arg(r, kernel, 7, inv_color);
    ok = ok && set_arg(r, kernel, 8, as_f32(params.skin_smoothing));
    ok = ok && set_arg(r, kernel, 9, as_f32(params.whitening));
    ok = ok && set_arg(r, kernel, 10, as_f32(params.rosy));
    if (!ok || !launch_2d(r, kernel, static_cast<std::size_t>(w), static_cast<std::size_t>(h))) {
      return false;
    }
    swap_buffers();
  } else if (needs_mask && (params.whitening > 0.0 || params.rosy > 0.0)) {
    if (!prepare_destination()) {
      return false;
    }
    cl_kernel kernel = r.k_tone;
    bool ok = true;
    ok = ok && set_arg(r, kernel, 0, source);
    ok = ok && set_arg(r, kernel, 1, mask_mem);
    ok = ok && set_arg(r, kernel, 2, destination);
    ok = ok && set_arg(r, kernel, 3, as_i32(w));
    ok = ok && set_arg(r, kernel, 4, as_i32(h));
    ok = ok && set_arg(r, kernel, 5, as_f32(params.whitening));
    ok = ok && set_arg(r, kernel, 6, as_f32(params.rosy));
    if (!ok || !launch_2d(r, kernel, static_cast<std::size_t>(w), static_cast<std::size_t>(h))) {
      return false;
    }
    swap_buffers();
  }

  if (do_sharpen) {
    if (!prepare_destination()) {
      return false;
    }
    cl_kernel kernel = r.k_sharpen;
    bool ok = true;
    ok = ok && set_arg(r, kernel, 0, source);
    ok = ok && set_arg(r, kernel, 1, destination);
    ok = ok && set_arg(r, kernel, 2, as_i32(w));
    ok = ok && set_arg(r, kernel, 3, as_i32(h));
    ok = ok && set_arg(r, kernel, 4, as_f32(params.sharpen * kSharpenAmount));
    if (!ok || !launch_2d(r, kernel, static_cast<std::size_t>(w), static_cast<std::size_t>(h))) {
      return false;
    }
    swap_buffers();
  }

  Image processed(w, h);
  if (!read_buffer(r, source, bytes, processed.data())) {
    return false;
  }
  image = std::move(processed);
  return true;
}

}  // namespace panobeauty::detail

#if defined(PB_CL_CALL)
#  undef PB_CL_CALL
#endif