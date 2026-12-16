# Changelog

All notable changes to this project are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/)
and the project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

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