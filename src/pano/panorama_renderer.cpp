#include "panobeauty/pano/panorama_renderer.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include "accelerator/opencl_runtime.h"
#if defined(PANOBEAUTY_HAS_METAL)
#include "accelerator/metal_runtime.h"
#endif
#include "core/parallel.h"

namespace panobeauty {
namespace {

std::uint8_t to_u8(double value) noexcept {
  if (!(value > 0.0)) {
    return 0;
  }
  if (value >= 255.0) {
    return 255;
  }
  return static_cast<std::uint8_t>(value + 0.5);
}

int wrap_index(int index, int size) noexcept {
  const int m = index % size;
  return m < 0 ? m + size : m;
}

int clamp_index(int index, int size) noexcept {
  if (index < 0) {
    return 0;
  }
  if (index >= size) {
    return size - 1;
  }
  return index;
}

double bilerp(double c00, double c10, double c01, double c11, double tx, double ty) noexcept {
  const double top = c00 + (c10 - c00) * tx;
  const double bottom = c01 + (c11 - c01) * tx;
  return top + (bottom - top) * ty;
}

Image render_cpu(const Image& equirect, const Camera& camera, int viewport_width,
                 int viewport_height) {
  const int tex_w = equirect.width();
  const int tex_h = equirect.height();
  const double aspect = static_cast<double>(viewport_width) / static_cast<double>(viewport_height);

  const Vec3 forward = camera.forward();
  const Vec3 right = camera.right();
  const Vec3 up = camera.up();
  const double tan_v = std::tan(deg_to_rad(camera.fov_deg()) * 0.5);
  const double tan_h = tan_v * aspect;

  Image output(viewport_width, viewport_height);

  detail::parallel_for_rows(
      viewport_height, static_cast<std::size_t>(viewport_width), [&](int y_begin, int y_end) {
        for (int y = y_begin; y < y_end; ++y) {
          const double ndc_y =
              1.0 - (2.0 * (static_cast<double>(y) + 0.5)) / static_cast<double>(viewport_height);
          Rgba* out_row = output.row(y);
          for (int x = 0; x < viewport_width; ++x) {
            const double ndc_x =
                (2.0 * (static_cast<double>(x) + 0.5)) / static_cast<double>(viewport_width) - 1.0;
            const Vec3 dir =
                normalize(forward + right * (ndc_x * tan_h) + up * (ndc_y * tan_v));
            const EquirectCoord coord = direction_to_equirect(dir);

            // Texel centres sit at (i + 0.5) / size in texture space.
            const double fx = coord.u * static_cast<double>(tex_w) - 0.5;
            const double fy = coord.v * static_cast<double>(tex_h) - 0.5;
            const double fx_floor = std::floor(fx);
            const double fy_floor = std::floor(fy);
            const double tx = fx - fx_floor;
            const double ty = fy - fy_floor;

            // coord.u is in [0, 1] and coord.v in [0, 1], so the floors stay within
            // [-1, size - 1] and fit comfortably in an int.
            const int ix = static_cast<int>(fx_floor);
            const int iy = static_cast<int>(fy_floor);
            const int x0 = wrap_index(ix, tex_w);
            const int x1 = wrap_index(ix + 1, tex_w);
            const int y0 = clamp_index(iy, tex_h);
            const int y1 = clamp_index(iy + 1, tex_h);

            const Rgba& p00 = equirect.pixel(x0, y0);
            const Rgba& p10 = equirect.pixel(x1, y0);
            const Rgba& p01 = equirect.pixel(x0, y1);
            const Rgba& p11 = equirect.pixel(x1, y1);

            const double r = bilerp(p00.r, p10.r, p01.r, p11.r, tx, ty);
            const double g = bilerp(p00.g, p10.g, p01.g, p11.g, tx, ty);
            const double b = bilerp(p00.b, p10.b, p01.b, p11.b, tx, ty);
            const double a = bilerp(p00.a, p10.a, p01.a, p11.a, tx, ty);
            out_row[x] = Rgba{to_u8(r), to_u8(g), to_u8(b), to_u8(a)};
          }
        }
      });
  return output;
}

}  // namespace

Image PanoramaRenderer::render(const Image& equirect, const Camera& camera, int viewport_width,
                               int viewport_height, ComputeBackend backend) {
  if (equirect.empty()) {
    throw std::invalid_argument("PanoramaRenderer: equirectangular image must not be empty");
  }
  if (viewport_width <= 0 || viewport_height <= 0 || viewport_width > kMaxViewportDimension ||
      viewport_height > kMaxViewportDimension) {
    throw std::invalid_argument("PanoramaRenderer: viewport dimensions are out of range");
  }

  ComputeBackend active = backend;
  if (active == ComputeBackend::Auto) {
    active = Compute::active_backend();
  }
  if (active == ComputeBackend::Gpu) {
    Image output;
#if defined(PANOBEAUTY_HAS_METAL)
    if (detail::metal_render_panorama(equirect, camera, viewport_width, viewport_height,
                                      output)) {
      return output;
    }
#endif
    if (detail::opencl_render_panorama(equirect, camera, viewport_width, viewport_height,
                                       output)) {
      return output;
    }
  }
  return render_cpu(equirect, camera, viewport_width, viewport_height);
}

}  // namespace panobeauty