# Changelog

All notable changes to this project are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/)
and the project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- Runtime compute backend selection (`panobeauty::Compute`, `ComputeBackend::{Auto,Cpu,Gpu}`):
  OpenCL is loaded dynamically at runtime (OpenCL.dll / libOpenCL.so.1 / OpenCL.framework) with no
  build-time dependency; `Auto` prefers an OpenCL GPU and falls back to a native multi-threaded CPU
  path when no GPU is present, `Gpu` also accepts OpenCL CPU devices (POCL) for CI verification.
  GPU kernels cover panorama reprojection and the full beauty pipeline (warp, skin mask, bilateral
  smoothing fused with tone, sharpen). CPU stages run row-parallel via `parallel_for_rows`.
- CLI `devices` command and `--backend auto|cpu|gpu` options for CLI, studio app and benchmark;
  `PANOBEAUTY_COMPUTE` environment variable; compute backend metadata in benchmark reports.
- OpenCL parity tests (`tests/test_compute.cpp`) and an Ubuntu POCL OpenCL CI job.
- Metal GPU backend on macOS (Objective-C++/ARC, system `Metal.framework` / `Foundation.framework`,
  no third-party dependency): MSL compute shaders cover panorama reprojection and the full beauty
  pipeline (warp, skin mask, bilateral smoothing, tone, sharpen); `Auto`/`Gpu` prefer Metal on
  Apple platforms and fall back to OpenCL then the multi-threaded CPU path. `ComputeDevice` gains
  `is_metal`; `metal` / `opencl` are accepted as `gpu` aliases by `Compute::parse_backend`.
  Metal parity is exercised by `tests/test_compute.cpp` on macOS CI runners.
- `panobeauty_app` studio application built on the core library: Win32/GDI window shell on Windows,
  AppKit (Objective-C++/ARC) shell on macOS, and a headless CLI shell on Linux; built-in synthetic
  panorama and portrait demo assets, drag/inertia/wheel/keyboard controls, panorama and beauty modes,
  before/after split comparison, zero-dependency PNG screenshots.
- `panobeauty_bench` benchmark application: 21 quality/performance/interaction gates covering beauty
  and panorama, JSON/Markdown/HTML reports and preview images; `bench_quick` and `app_smoke` CTest
  entries; `benchmark` CI job uploading the report artifact.
- `PANOBEAUTY_BUILD_APP` CMake option (default ON at top level) and install/export of `panobeauty_app`.
- `docs/APP.md` with application usage, benchmark methodology and latest measured results.

## [1.0.0] - 2026-12-16

### Added

- `panobeauty` C++17 core library with zero third-party runtime dependencies.
  - `panobeauty::Image` (tightly packed RGBA8) and binary PPM/PGM image I/O with strict error handling.
  - Beauty pipeline: landmark-driven eye magnification and jaw-line slimming warps, YCbCr skin-masked
    bilateral smoothing, whitening, rosy tint and unsharp-mask sharpening.
  - Panorama playback core: pinhole `Camera` with yaw/pitch/roll/FOV normalisation, equirectangular
    direction mapping, bilinear `PanoramaRenderer` with horizontal wrap, and an `OrbitController`
    with drag, inertia, wheel zoom and held-key panning.
- `panobeauty_cli` command line tool (`info`, `render`, `beauty`).
- `panobeauty_quickstart` end-to-end example and `examples/consumer` package consumer.
- Unit test suite (zero-dependency harness) covering math, image I/O, beauty and panorama modules.
- CMake install/export package (`find_package(panobeauty CONFIG REQUIRED)`), CMake presets,
  GitHub Actions CI across Windows / macOS / Linux, ASan+UBSan job and install-consumer job.

[Unreleased]: https://github.com/edidada/panobeauty/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/edidada/panobeauty/releases/tag/v1.0.0