# Porting guide: wiring panobeauty into a Windows / macOS / Linux shell

The library deals exclusively in CPU-side `RGBA8` buffers and abstract input events. This guide
maps the platform-specific pieces (window events, GPU upload, shader translation, video decode)
onto the public API so the same core serves a Direct3D 11 shell on Windows, a Metal shell on
macOS and command-line tooling on Linux.

## 1. Common frame loop

```text
+-------------+   RGBA8 / NV12   +---------------------------+  RGBA8 frame   +--------+
| Demux/decode| ----------------> | BeautyPipeline::process   | -------------> |  GPU   |
+-------------+                   | PanoramaRenderer::render |                | upload |
                                  +---------------------------+                +--------+
            ^ camera / params                              ^ input events
            |                                               |
     OrbitController  <--------- pointer / wheel / key events (platform adapter)
```

1. Decode a video frame or grab a camera frame as `panobeauty::Image` (RGBA8).
2. Optional: run beauty on the camera texture before composition; run panorama render on the
   equirect frame using `OrbitController::camera()`.
3. Upload the resulting `Image` (already tightly packed RGBA) to a GPU texture and draw it.
4. Feed platform input into `OrbitController` each event, call `controller.update(dt)` once
   per frame (dt in seconds, from a monotonic clock).

For a real-time GPU implementation, the CPU code here is the specification: the same formulas
translate directly to HLSL / MSL / GLSL compute or pixel shaders (see §5).

## 2. Windows (Win32 / WinUI / MFC / Electron native module)

### Rendering surface

- Create a swap chain with DXGI (`IDXGISwapChain` + `ID3D11Device`, or D3D12 equivalent).
- Upload `panobeauty::Image::data()` as `DXGI_FORMAT_R8G8B8A8_UNORM` (tightly packed rows,
  `width * 4` bytes per row; pass `row_pitch = width * 4` to `UpdateSubresource` or
  `Map`/`Unmap`).
- Alternatively present a CPU reference frame through a GDI DIB section
  (`CreateDIBSection` with `BI_RGB`, 32 bpp) when the UI is simple.

### Input mapping

| Win32 message | OrbitController call |
|---|---|
| `WM_LBUTTONDOWN` / `WM_POINTERDOWN` | `SetCapture(hwnd)`; `controller.pointer_down(x * dpi_scale, y * dpi_scale)` |
| `WM_MOUSEMOVE` while captured | `controller.pointer_move(x * dpi_scale, y * dpi_scale, dt_seconds)` |
| `WM_LBUTTONUP` / `WM_POINTERUP` | `ReleaseCapture()`; `controller.pointer_up()` |
| `WM_MOUSEWHEEL` | `controller.wheel(GET_WHEEL_DELTA_WPARAM(wparam) / 120.0)` |
| `WM_KEYDOWN` / `WM_KEYUP` | `VK_LEFT/RIGHT/UP/DOWN` → `set_pan_key(PanKey::…, true/false)` |

Convert client coordinates to viewport pixels consistently for `pointer_*` and
`controller.set_viewport(width, height)`; the controller derives drag sensitivity from
`fov / viewport_height`. Track `QueryPerformanceCounter` for `dt` and pass the *time since the
previous pointer move* as the third argument so release inertia works.

### Video decode (optional)

Use Media Foundation (`IMFSourceReader` → RGB32) or FFmpeg (`libavcodec` + `d3d11va`) to produce
RGBA frames. For equirect input, 2:1 aspect frames can be passed straight to
`PanoramaRenderer::render` (which downsamples to the viewport with bilinear filtering).

### Recommended project integration

```cmake
add_subdirectory(third_party/panobeauty)
target_link_libraries(my_player PRIVATE panobeauty::panobeauty)
```

or install the package and use `find_package(panobeauty 1.0 CONFIG REQUIRED)`.

## 3. macOS (AppKit / SwiftUI shell)

### Bridging

- Add the headers (`include/panobeauty/**`) to the Xcode target; the public headers are pure
  C++17. In an Objective-C++ (`*.mm`) file, `#import`/`#include` them directly and expose a
  small Objective-C wrapper class to Swift (or add the headers to a Swift module map).
- `CMake -G Xcode -S . -B build-xcode` generates an Xcode project; alternatively open the
  folder directly with CMake support in VS Code / CLion, or run `cmake --preset dev-debug`.

### Rendering surface

- Use `MTKView` (`MTLCreateSystemDefaultDevice`) or a `CAMetalLayer`; create an
  `MTLTexture` with `MTLPixelFormatRGBA8Unorm`, `replaceRegion` with `bytesPerRow = width * 4`.
- Typical path: upload the beauty-processed camera texture each frame; draw a full-screen
  triangle. For the CPU reference panorama, upload the `PanoramaRenderer::render` output.

### Input mapping (AppKit)

Set the view as first responder (`acceptsFirstResponder = YES`), then:

| AppKit event | OrbitController call |
|---|---|
| `mouseDown:` | `pointer_down(px, py)` |
| `mouseDragged:` | `pointer_move(px, py, dt)` (`NSEvent.timestamp` difference; ignore the first event) |
| `mouseUp:` | `pointer_up()` |
| `scrollWheel:` | `wheel(scrollingDeltaY)` (choose a sign/scale consistent with your UI; trackpads report pixel deltas, a mouse wheel reports lines) |
| `keyDown:` / `keyUp:` | arrow keys → `set_pan_key(..., true/false)`; return `YES` to consume |

Coordinate systems: AppKit views are bottom-left origin by default. Either flip the view or
convert: `y_viewport = view_height - y_appkit`. `mouseDragged` velocity uses the same
`dt`-based smoothing as Windows; momentum from the system trackpad is not needed because the
controller implements its own release inertia.

### Video decode (optional)

`AVPlayerItemVideoOutput` (`copyPixelBufferForItemTime:`) + `CVPixelBufferLockBaseAddress` gives
BGRA8/RGBA8 bytes; wrap them in a `panobeauty::Image` (swap R/B if the buffer is BGRA) or
upload the CVPixelBuffer directly to Metal and use this library as the CPU reference.

## 4. Linux (CLI / batch job)

- Build with the presets and run `panobeauty_cli` directly for offline jobs:

  ```bash
  cmake --preset dev-release && cmake --build --preset dev-release
  ./build/dev-release/panobeauty_cli render pano.ppm view.ppm --yaw 30 --fov 90
  ./build/dev-release/panobeauty_cli beauty in.ppm out.ppm --smooth 0.5 --whiten 0.3
  ```

- For an interactive surface under X11/Wayland, embed the library in an SDL2/GLFW/GTK/Qt shell:
  create an OpenGL texture from `Image::data()` (RGBA8), and map SDL/Qt pointer events in the
  same way as the Windows table (`SDL_MOUSEWHEEL`, `SDL_KEYDOWN`, …). Use `std::chrono::steady_clock`
  for `dt`. The core library itself has no X11/Wayland dependency.
- Sanitizer build for fuzzing-style robustness checks: `-DPANOBEAUTY_ENABLE_SANITIZERS=ON`
  (GCC/Clang only).

## 5. Mapping the CPU reference to GPU shaders

| CPU stage | Shader idea | Notes |
|---|---|---|
| Warps (`warp_face`) | Per-pixel inverse displacement in vertex/pixel shader or compute pass, then bilinear fetch | Parameters (eye centres, radius, jaw points) are a uniform buffer; HLSL/MSL have `fract`/`clamp` for the same math. `exp`/`pow` are native. |
| Skin mask | 3×3 or separable 5-tap blur on the YCbCr predicate (two passes or compute shared memory) | `smoothstep` variants can replace the binary predicate if softer edges are desired. |
| Bilateral smoothing | Classic separable-approximation or cross-bilateral: 7×7 window with spatial and colour Gaussian weights | On GPU use 1/255 normalised colours and the same constants: `sigma_color = 30/255`, radius from `skin_smoothing`. |
| Whitening / rosy | Trivial per-pixel mix in RGB using mask and parameter | Same constants (`0.20`, `+14/-3/+4` on the 0–255 scale). |
| Sharpen | 3×3 binomial `[1 2 1]` separable blur + unsharp blend | `amount = 0.80 * sharpen`. |
| Panorama render | Full-screen triangle; compute ray per pixel from camera basis uniforms; sample equirect with wrap (U) and clamp (V) | Use linear filtering + anisotropic filtering on GPU; keep the `u = (atan2 + π)/2π`, `v = (π/2 - asin)/π` mapping identical. |

Alpha conventions are identical everywhere (`Image` is RGBA8, alpha ignored by beauty stages
except for passthrough and bilinear interpolation in the renderer).

## 6. Checklist for a new backend

- [ ] Convert platform coordinates to viewport pixels (top-left origin, y down) for `pointer_*`.
- [ ] Convert client coordinates consistently with `set_viewport(w, h)`.
- [ ] Pass `dt` in seconds (monotonic clock) to `pointer_move` and `update`.
- [ ] Wheel: positive value = zoom in; scale trackpad deltas to "notches" however you prefer.
- [ ] Upload `Image::data()` as `width * 4` bytes/row RGBA8 (no padding).
- [ ] Map arrow keys to `PanKey`; release keys when the window loses focus (`clear_pan_keys()`).
- [ ] Handle `std::invalid_argument` / `IoError` around user-triggered operations.