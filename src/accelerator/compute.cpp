#include "panobeauty/accelerator/compute.h"

#include <atomic>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include "accelerator/opencl_runtime.h"
#if defined(PANOBEAUTY_HAS_METAL)
#include "accelerator/metal_runtime.h"
#endif
#include "core/parallel.h"

namespace panobeauty {
namespace {

std::atomic<int>& requested_storage() noexcept {
  static std::atomic<int> value{static_cast<int>(ComputeBackend::Auto)};
  return value;
}

std::atomic<bool>& explicit_storage() noexcept {
  static std::atomic<bool> value{false};
  return value;
}

void apply_environment_once() {
  static std::once_flag flag;
  std::call_once(flag, []() {
    if (explicit_storage().load(std::memory_order_relaxed)) {
      return;
    }
    #if defined(_MSC_VER)
#  pragma warning(push)
#  pragma warning(disable : 4996)
#endif
    const char* env = std::getenv("PANOBEAUTY_COMPUTE");
#if defined(_MSC_VER)
#  pragma warning(pop)
#endif
    if (env == nullptr) {
      return;
    }
    ComputeBackend parsed = ComputeBackend::Auto;
    if (Compute::parse_backend(env, parsed)) {
      requested_storage().store(static_cast<int>(parsed), std::memory_order_relaxed);
    }
  });
}

}  // namespace

void Compute::set_backend(ComputeBackend backend) noexcept {
  apply_environment_once();
  explicit_storage().store(true, std::memory_order_relaxed);
  requested_storage().store(static_cast<int>(backend), std::memory_order_relaxed);
}

ComputeBackend Compute::requested_backend() noexcept {
  apply_environment_once();
  return static_cast<ComputeBackend>(requested_storage().load(std::memory_order_relaxed));
}

ComputeBackend Compute::active_backend() {
  const ComputeBackend requested = requested_backend();
  if (requested == ComputeBackend::Cpu) {
    return ComputeBackend::Cpu;
  }
#if defined(PANOBEAUTY_HAS_METAL)
  if (detail::metal_acquire()) {
    return ComputeBackend::Gpu;
  }
#endif
  return detail::opencl_acquire_for_request(requested) ? ComputeBackend::Gpu : ComputeBackend::Cpu;
}

bool Compute::gpu_available() {
#if defined(PANOBEAUTY_HAS_METAL)
  if (detail::metal_acquire()) {
    return true;
  }
#endif
  return detail::opencl_acquire_for_request(ComputeBackend::Auto);
}

std::vector<ComputeDevice> Compute::enumerate_devices() {
  std::vector<ComputeDevice> devices;
#if defined(PANOBEAUTY_HAS_METAL)
  if (detail::metal_acquire()) {
    devices.push_back(detail::metal_selected_device());
  }
#endif
  std::vector<ComputeDevice> opencl_devices = detail::opencl_enumerate_devices();
  devices.insert(devices.end(), opencl_devices.begin(), opencl_devices.end());
  return devices;
}

ComputeDevice Compute::active_device() {
  if (active_backend() == ComputeBackend::Gpu) {
#if defined(PANOBEAUTY_HAS_METAL)
    if (detail::metal_acquire()) {
      const ComputeDevice metal_device = detail::metal_selected_device();
      if (metal_device.is_metal) {
        return metal_device;
      }
    }
#endif
    return detail::opencl_selected_device();
  }
  ComputeDevice cpu;
  cpu.is_gpu = false;
  cpu.is_opencl = false;
  cpu.api = "CPU";
  cpu.platform = "Native";
  cpu.name = "Native multi-threaded CPU";
  cpu.vendor = "panobeauty";
  cpu.driver_version = "built-in";
  cpu.compute_units = detail::hardware_threads();
  return cpu;
}

std::string Compute::backend_label() {
  if (active_backend() == ComputeBackend::Gpu) {
#if defined(PANOBEAUTY_HAS_METAL)
    if (detail::metal_acquire()) {
      const ComputeDevice metal_device = detail::metal_selected_device();
      if (metal_device.is_metal) {
        std::string label = "GPU (Metal: ";
        label += metal_device.name.empty() ? std::string("unknown device") : metal_device.name;
        label += ")";
        return label;
      }
    }
#endif
    const ComputeDevice device = detail::opencl_selected_device();
    std::string label = device.is_gpu ? "GPU (OpenCL: " : "OpenCL CPU (";
    label += device.name.empty() ? std::string("unknown device") : device.name;
    label += ")";
    return label;
  }
  return "CPU (" + std::to_string(detail::hardware_threads()) + " threads)";
}

std::string Compute::diagnostic() {
#if defined(PANOBEAUTY_HAS_METAL)
  if (!detail::metal_acquire()) {
    const std::string metal_error = detail::metal_diagnostic();
    if (!metal_error.empty()) {
      return metal_error;
    }
  }
#endif
  return detail::opencl_diagnostic();
}

const char* Compute::backend_name(ComputeBackend backend) noexcept {
  switch (backend) {
    case ComputeBackend::Auto:
      return "auto";
    case ComputeBackend::Cpu:
      return "cpu";
    case ComputeBackend::Gpu:
      return "gpu";
  }
  return "auto";
}

bool Compute::parse_backend(const std::string& text, ComputeBackend& out) noexcept {
  if (text == "auto") {
    out = ComputeBackend::Auto;
    return true;
  }
  if (text == "cpu") {
    out = ComputeBackend::Cpu;
    return true;
  }
  if (text == "gpu" || text == "opencl" || text == "metal") {
    out = ComputeBackend::Gpu;
    return true;
  }
  return false;
}

}  // namespace panobeauty