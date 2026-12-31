#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "panobeauty/export.h"

namespace panobeauty {

/// Selects the compute backend used by BeautyPipeline and PanoramaRenderer.
///
///   * Auto : use a GPU accelerator when present (Metal on macOS, OpenCL GPU
///            on Windows/Linux), otherwise fall back to the optimized
///            multi-threaded CPU path.
///   * Cpu  : force the deterministic CPU path (useful for bit-exact reference
///            comparisons and for machines without GPU drivers).
///   * Gpu  : request the GPU path (Metal on macOS, OpenCL GPU/CPU devices such
///            as POCL when explicitly requested). Falls back to CPU when no GPU
///            runtime/device is usable.
enum class ComputeBackend { Auto = 0, Cpu = 1, Gpu = 2 };

/// Describes a compute device discovered at runtime.
struct ComputeDevice {
  bool is_gpu = false;
  bool is_opencl = false;
  bool is_metal = false;
  std::string api;
  std::string platform;
  std::string name;
  std::string vendor;
  std::string driver_version;
  std::uint64_t global_memory_bytes = 0;
  std::uint32_t compute_units = 0;
};

/// Runtime compute-device detection and selection.
///
/// OpenCL is loaded dynamically at runtime (OpenCL.dll / libOpenCL.so.1) and
/// Metal is used directly on macOS through the system Metal framework; no GPU
/// is required to build or run the library and there is no third-party runtime
/// dependency. All functions are thread-safe.
class PANOBEAUTY_API Compute {
 public:
  /// Sets the requested backend. Also honour PANOBEAUTY_COMPUTE=auto|cpu|gpu
  /// in the environment until set_backend() is called explicitly.
  static void set_backend(ComputeBackend backend) noexcept;
  static ComputeBackend requested_backend() noexcept;

  /// Backend that will actually be used right now (Auto resolves to the GPU
  /// when a usable OpenCL GPU is present, otherwise to CPU).
  static ComputeBackend active_backend();

  /// True when at least one OpenCL GPU device can be used (probes the runtime).
  static bool gpu_available();

  /// All OpenCL devices discovered through the system ICD loader.
  static std::vector<ComputeDevice> enumerate_devices();

  /// Descriptor of the device backing active_backend() (API "CPU" for the
  /// native path).
  static ComputeDevice active_device();

  /// Human-readable label, e.g. "GPU (OpenCL: NVIDIA GeForce RTX 4070)" or
  /// "CPU (8 threads)". For an OpenCL CPU device (POCL) the label starts with
  /// "OpenCL CPU".
  static std::string backend_label();

  /// Diagnostics from the most recent OpenCL probe/build failure, if any.
  static std::string diagnostic();

  static const char* backend_name(ComputeBackend backend) noexcept;
  static bool parse_backend(const std::string& text, ComputeBackend& out) noexcept;
};

}  // namespace panobeauty