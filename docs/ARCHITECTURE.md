# Architecture

panobeauty is a small, layered C++17 library with no third-party runtime dependencies.
This document records the design, the exact formulas implemented by the beauty pipeline and
the panorama renderer, and the guarantees the test-suite relies on.

## 1. Layers

```text
            +-----------------------------+      +--------------------+
            |  apps/cli (panobeauty_cli)  |      |  your GUI shell    |
            +--------------+--------------+      |  Win32/D3D11/Metal |
                           |                     +---------+----------+
                           v                               v
+----------------------------------------------------------------------------------+
|  panobeauty (static or shared library)                                           |
|                                                                                  |
|  image/    Image, PPM/PGM I/O          -> storage, parsing, validation            |
|  beauty/   BeautyPipeline, FaceGeometry -> warps, skin mask, filters             |
|  pano/     Camera, PanoramaRenderer, OrbitController -> projection, interaction   |
|  core/     math (Vec2/Vec3), version                                             |
+----------------------------------------------------------------------------------+
```

The core never touches a window system, GPU API, threads or clocks. Time only enters through
`OrbitController::update(dt)` / `pointer_move(x, y, dt)`, and pixel buffers are plain RGBA8.
That is what makes the same code usable from a Windows Direct3D shell, a macOS Metal shell, a
Linux batch job or the bundled CLI.

### Module responsibilities

- **`core/math.h`** — header-only double precision `Vec2`/`Vec3`, degree/radian conversion and
  `wrap_degrees` (result in `[-180, 180)`). Double precision keeps trigonometric results stable
  across MSVC, AppleClang and GCC.
- **`image/image.h`** — `Rgba` is a 4-byte standard-layout struct (`static_assert` enforced).
  `Image` stores `width * height` pixels row-major in a single `std::vector<Rgba>`.
  Construction rejects non-positive dimensions (`std::invalid_argument`); `at(x, y)` throws
  `std::out_of_range`; `pixel(x, y)` and `row(y)` are unchecked fast paths.
- **`image/io.h/.cpp`** — `load_ppm` reads binary P6 (RGB) and P5 (grayscale) with strict
  integer parsing, `#` comments, CRLF header tolerance and `maxval` in `[1, 65535]` scaled to
  8-bit (`round(v * 255 / maxval)`). Sample byte width is 1 for `maxval < 256`, otherwise 2
  (big-endian). Every failure throws `IoError`. `save_ppm` writes P6 with `maxval = 255`.
  `load_image`/`save_image` dispatch on the lower-cased extension (`.ppm`, `.pgm` on load,
  `.ppm` on save).
- **`beauty/`** — `BeautyParams::validate()` rejects non-finite or out-of-`[0,1]` values.
  `BeautyPipeline` is immutable during `process()` and therefore safe to call concurrently from
  multiple threads as long as each call owns its image.
- **`pano/`** — `Camera` always holds normalised state (wrapping/clamping happens in setters).
  `PanoramaRenderer::render` is a pure function. `OrbitController` is a small deterministic
  state machine for input; it has no timers and never reads a clock.

## 2. Beauty pipeline

`BeautyPipeline::process(image, geometry)` runs stages in this fixed order:

1. **Landmark warps** — only when `big_eyes > 0` or `slim_face > 0` *and* a non-null
   `FaceGeometry` was supplied; otherwise skipped entirely (output is bit-identical).
2. **Skin mask construction** + **bilateral skin smoothing** (when `skin_smoothing > 0`).
3. **Skin tone adjustments** — whitening and rosy tint (using the same mask).
4. **Unsharp mask sharpening** (when `sharpen > 0`).

Alpha is never modified. Every stage rounds with `clamp(v, 0, 255) + 0.5` then truncation.

### 2.1 Face warps (inverse displacement + bilinear sampling)

Coordinates are image pixels, pixel centres at integer coordinates. For every destination pixel
`p = (x, y)` we compute a source coordinate `s = p + d(p)` and bilinearly sample `image` with
clamped edges. If `d(p) = 0`, the output pixel is bit-identical to the input pixel.

Let `IPD` be the distance between the two eye landmarks. When both eyes are present and
`IPD > 1e-6`:

- `scale = IPD`
- `eye_radius = max(2, 0.30 * IPD)`
- `jaw_radius = max(2, 0.50 * IPD)`
- `jaw_max_shift = 0.10 * IPD`
- face centre for slimming = eye midpoint shifted down by `0.35 * IPD`

When the eyes are not a valid pair:

- `scale = 0.30 * min(W, H)`
- `eye_radius = max(2, 0.09 * min(W, H))` (single eye case)
- `jaw_radius = max(2, 0.50 * scale)`, `jaw_max_shift = 0.10 * scale`
- face centre = centroid of the jawline landmarks (if any)

**Eye magnification** (`big_eyes = s ∈ (0, 1]`): for each supplied eye `c`, with
`r² = |p - c|² / eye_radius² < 1`:

```text
falloff = 1 - r²
k       = s * 0.35 * falloff²
d(p)   -= (p - c) * k
```

Sampling nearer to the eye centre stretches its neighbourhood outwards (magnification).
`p = c` is a fixed point; pixels at distance `>= eye_radius` are unaffected by that eye.

**Jaw-line slimming** (`slim_face = s ∈ (0, 1]`): for each jaw landmark `j`, with
`rj² = |p - j|² / jaw_radius² < 1`:

```text
influence = min( Σ (1 - rj²)² , 1 )
shift     = s * jaw_max_shift * influence
d(p)     += (p - centre) / |p - centre| * shift      (if |p - centre| > 1e-6)
```

Sampling further from the face centre pulls the jaw contour inwards.

Non-finite landmark coordinates throw `std::invalid_argument` whenever a warp is requested.
Landmarks outside the image are harmless (their radius simply covers no pixels).

### 2.2 Skin mask

Each pixel is classified with YCbCr rules (`r, g, b ∈ [0, 255]`):

```text
Y  = 0.299 r + 0.587 g + 0.114 b
Cb = 128 - 0.168736 r - 0.331264 g + 0.5 b
Cr = 128 + 0.5 r - 0.418688 g - 0.081312 b

skin  ⇔  Cr ∈ [135, 180]  and  Cb ∈ [85, 130]  and  Y ≥ 45
```

The binary mask is feathered by two passes of a radius-2 box blur (separable 5-tap average,
clamped edges), producing values in `[0, 1]`. Pixels farther than 4 px from any skin pixel get
mask value exactly `0` and are never touched by skin stages.

### 2.3 Bilateral smoothing

Applied against the *pre-smoothing* image only where `mask > 0`:

- `radius = clamp(round(1 + 2 * skin_smoothing), 1, 3)`
- `sigma_space = max(1, radius)`, `sigma_color = 30`
- For destination pixel `p` with centre colour `C`:

```text
w(q) = exp( -|q - p|² / (2 sigma_space²)  -  |color(q) - color(p)|² / (2 sigma_color²) )
filtered(p) = Σ w(q) color(q) / Σ w(q)        over the (2*radius+1)² clamped window
out(p) = C + (filtered(p) - C) * skin_smoothing * mask(p)
```

A constant image is a fixed point; strong edges survive because colour distance suppresses
the weights of pixels on the other side of the edge.

### 2.4 Whitening and rosy tint

For each pixel with mask `m > 0`, starting from the current image values:

```text
whitening = w:   c' = c + (255 - c) * 0.20 * (w * m)        for c in {r, g, b}
rosy      = t:   r' = r + 14 * (t * m)
                 g' = g -  3 * (t * m)
                 b' = b +  4 * (t * m)
```

Both are applied in sequence when non-zero, then clamped/rounded to 8-bit.

### 2.5 Unsharp mask

Kernel is the separable 3×3 binomial `[1 2 1] / 4` in each direction (clamped edges,
normalised by 16). With `amount = 0.80 * sharpen`:

```text
out = clamp( orig + (orig - blurred) * amount )
```

## 3. Panorama playback

### 3.1 Conventions

- World space: right-handed, `+X` right, `+Y` up, `+Z` forward.
- `yaw = 0, pitch = 0` looks along `+Z`; positive yaw turns right, positive pitch looks up,
  positive roll rotates the camera clockwise around its forward axis.
- Equirect texture: `u ∈ [0, 1]` maps longitude `[-π, +π]`, `v ∈ [0, 1]` maps from zenith
  (`+90°` latitude) at the top to nadir at the bottom. Texel centres sit at
  `(i + 0.5) / width`, `(j + 0.5) / height`.

### 3.2 Camera basis and rays

With `y = rad(yaw)`, `p = rad(pitch)`, `ρ = rad(roll)`:

```text
forward = ( cos p sin y,  sin p,  cos p cos y )
r0      = ( cos y,        0,     -sin y      )
u0      = forward × r0
right   = r0 cos ρ + u0 sin ρ
up      = u0 cos ρ - r0 sin ρ
```

For pinhole NDC `(ndc_x, ndc_y) ∈ [-1, 1]²` (`(-1,-1)` bottom-left, `(+1,+1)` top-right) and
`aspect = width / height`:

```text
tan_v = tan(fov / 2)
tan_h = tan_v * aspect
dir   = normalize( forward + right * ndc_x * tan_h + up * ndc_y * tan_v )
```

### 3.3 Direction → equirect coordinate

```text
lon = atan2(dir.x, dir.z)                       ∈ [-π, π]
lat = asin(clamp(dir.y, -1, 1))                  ∈ [-π/2, π/2]
u   = clamp((lon + π) / (2π), 0, 1)
v   = clamp((π/2 - lat) / π, 0, 1)
```

A zero direction maps to `(0.5, 0.5)` instead of producing NaN.

### 3.4 Viewport rendering and sampling

For output pixel `(x, y)` in a `W × H` viewport:

```text
ndc_x = 2 * (x + 0.5) / W - 1
ndc_y = 1 - 2 * (y + 0.5) / H
```

Then `direction_to_equirect(ray_direction(ndc_x, ndc_y, W / H))` yields `(u, v)`, converted to
continuous texel space `fx = u * tex_w - 0.5`, `fy = v * tex_h - 0.5`. Four neighbours are
combined bilinearly with `x` indices wrapped modulo `tex_w` and `y` indices clamped to
`[0, tex_h - 1]`. This makes the ±180° longitude seam blend correctly between the last and
first texel columns; a constant equirect image renders to that exact constant value.

Validation: empty equirect or non-positive viewport dimensions throw `std::invalid_argument`;
each viewport dimension is capped at `PanoramaRenderer::kMaxViewportDimension` (16384).

### 3.5 Orbit controller

State: `Camera`, viewport width/height, drag flag, last pointer position, yaw/pitch angular
velocities (deg/s), four held-key flags. Input is in viewport pixels with y top-down.

- `pointer_down(x, y)` — starts dragging, clears velocities.
- `pointer_move(x, y, dt)` — while dragging only:
  `deg_per_px = fov_deg / viewport_height`;
  `Δyaw = -dx * deg_per_px` (dragging right turns the view left, grab-the-world),
  `Δpitch = +dy * deg_per_px` (dragging down looks up).
  If `0 < dt <= 0.25 s`, instantaneous velocities `Δ/dt` are clamped to ±720 deg/s and folded
  into the stored velocity with exponential smoothing `v ← 0.65 v + 0.35 v_inst`.
  Pitch clamping is delegated to `Camera::set_pitch_deg`; if the clamp absorbs part of the
  motion, pitch velocity is zeroed to avoid sticking at the limit.
- `pointer_up()` — ends the drag; the stored velocity becomes inertia.
- `wheel(steps)` — `fov ← clamp(fov * 0.9^clamp(steps, -100, 100))`; positive steps zoom in.
- `set_pan_key(key, pressed)` / `clear_pan_keys()` — held keys pan at 60 deg/s.
- `update(dt)` — no-op while dragging. Otherwise applies `velocity * dt` plus
  `key * 60 deg/s * dt`, calls `Camera` setters, then decays velocities with
  `exp(-3.5 * dt)` and snaps magnitudes below `0.05 deg/s` to zero (exact stop).

All public entry points reject non-finite inputs and negative `dt` with
`std::invalid_argument`.

## 4. Error model

| Condition | Exception |
|---|---|
| Non-positive image/viewport dimensions, empty image passed to algorithms, invalid params, non-finite numeric arguments, invalid `PanKey` | `std::invalid_argument` |
| `Image::at()` out of bounds | `std::out_of_range` |
| File cannot be opened, malformed/truncated PNM, unsupported extension | `panobeauty::IoError` (`std::runtime_error`) |

Setters on `Camera` and `BeautyParams::validate` are atomic with respect to failure: an invalid
argument leaves the object unchanged (the value is checked before assignment).

## 5. Threading and determinism

- No globals except function-local `version_string()` constants and test registries (tests only).
- `BeautyPipeline::process`, `PanoramaRenderer::render`, all `Camera`/math helpers and `Image`
  I/O are re-entrant; callers own their `Image` buffers.
- `OrbitController` is not thread-safe by design (single UI thread input state machine).
- All floating point math is `double`; no fast-math, no random numbers, no wall-clock reads.

## 6. Testing strategy

`tests/` uses a tiny self-contained harness (`test_framework.hpp`) producing a JUnit-independent
exit code consumed by CTest.

| File | Focus |
|---|---|
| `test_version.cpp` | version string/components consistency |
| `test_math.cpp` | angle wrapping, vector ops, finite checks |
| `test_image.cpp` | image invariants, PPM/PGM round-trip, comments/CRLF, maxval scaling, malformed inputs, extension dispatch, missing files |
| `test_beauty.cpp` | identity at zero params, validation, exact whitening/rosy values, noise reduction + non-skin preservation + constant fixed point, sharpening edge overshoot, eye magnification radius isolation, jaw slimming direction/isolation, invalid landmarks, combined determinism & alpha preservation |
| `test_pano.cpp` | camera normalisation & basis orthonormality, ray geometry, equirect landmarks, renderer argument validation, constant preservation, directional views, ±180° seam blending, texel-centre bilinear mapping, equivalent yaw equality |
| `test_orbit_controller.cpp` | defaults, input validation, drag semantics, pitch clamp & yaw wrap, wheel zoom clamps, held keys, inertia decay to exact stop, cancellation rules, long-frame-gap behaviour |

CTest also runs `cli_version`, `cli_help`, `cli_unknown_command` (expected failure) and
`quickstart_smoke` (runs the end-to-end example in a scratch directory).