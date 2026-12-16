#include "panobeauty/studio/demo_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace panobeauty::studio {
namespace {

constexpr double kPi = 3.14159265358979323846;

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

double smoothstep(double edge0, double edge1, double x) {
  const double t = clamp01((x - edge0) / (edge1 - edge0));
  return t * t * (3.0 - 2.0 * t);
}

std::uint8_t to_u8(double v) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 255.0)));
}

double hash01(int x, int y, int seed) {
  std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1u ^
                    static_cast<std::uint32_t>(y) * 0x85EBCA77u ^
                    static_cast<std::uint32_t>(seed) * 0xC2B2AE3Du;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return static_cast<double>(h & 0x00FFFFFFu) / 16777216.0;
}

struct Color {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;
};

void blend(Color& dst, const Color& src, double alpha) {
  const double a = clamp01(alpha);
  dst.r = dst.r + (src.r - dst.r) * a;
  dst.g = dst.g + (src.g - dst.g) * a;
  dst.b = dst.b + (src.b - dst.b) * a;
}

void write_color(Image& image, int x, int y, const Color& c) {
  Rgba& p = image.pixel(x, y);
  p.r = to_u8(c.r);
  p.g = to_u8(c.g);
  p.b = to_u8(c.b);
  p.a = 255;
}

void draw_eye_region(Color& px, double x, double y, double ecx, double eye_y, double half_w,
                     double half_h, double iris_r, double pupil_r) {
  const double ex = (x - ecx) / half_w;
  const double ey = (y - eye_y) / half_h;
  const double se = ex * ex + ey * ey;
  if (se > 1.0) {
    return;
  }
  const double edge = clamp01((1.0 - se) * std::min(half_w, half_h) * 0.9);
  Color eye{242.0, 239.0, 235.0};
  if (ey < 0.0) {
    eye.r -= 14.0 * (-ey);
    eye.g -= 14.0 * (-ey);
    eye.b -= 12.0 * (-ey);
  }
  const double ix = x - ecx;
  const double iy = y - eye_y;
  const double ir = std::sqrt(ix * ix + iy * iy);
  if (ir < iris_r) {
    const double t = clamp01(ir / iris_r);
    Color iris{108.0 - 38.0 * t, 70.0 - 26.0 * t, 46.0 - 16.0 * t};
    const double cov = clamp01((iris_r - ir) * 0.9);
    blend(eye, iris, cov);
  }
  if (ir < pupil_r) {
    const double cov = clamp01((pupil_r - ir) * 1.2);
    blend(eye, Color{16.0, 13.0, 12.0}, cov);
  }
  const double hx = ix + iris_r * 0.32;
  const double hy = iy + iris_r * 0.32;
  const double hr = std::sqrt(hx * hx + hy * hy);
  if (hr < iris_r * 0.24) {
    blend(eye, Color{252.0, 250.0, 246.0}, clamp01((iris_r * 0.24 - hr) * 1.5));
  }
  blend(px, eye, edge);
}

}  // namespace

DemoPortrait make_demo_portrait(int width, int height) {
  Image image(width, height);

  const double w = static_cast<double>(width);
  const double h = static_cast<double>(height);
  const double cx = w * 0.5;
  const double cy = h * 0.52;
  const double rx = w * 0.21;
  const double ry = h * 0.37;
  const double eye_offset = rx * 0.42;
  const double eye_y = cy - ry * 0.12;
  const double eye_half_w = rx * 0.135;
  const double eye_half_h = ry * 0.095;
  const double iris_r = std::min(rx, ry) * 0.075;
  const double pupil_r = iris_r * 0.42;
  const double brow_y = eye_y - ry * 0.205;
  const double mouth_y = cy + ry * 0.40;
  const double feature_scale = std::max(1.0, std::min(rx, ry) / 120.0);

  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const double dx = static_cast<double>(x);
      const double dy = static_cast<double>(y);

      // Studio backdrop: vertical gradient with a soft vignette.
      const double bg_t = dy / h;
      const double vx = (dx - cx) / (w * 0.62);
      const double vy = (dy - cy) / (h * 0.72);
      const double vignette = std::clamp(1.0 - 0.28 * (vx * vx + vy * vy), 0.5, 1.0);
      Color color{(58.0 - 18.0 * bg_t) * vignette, (68.0 - 22.0 * bg_t) * vignette,
                  (92.0 - 28.0 * bg_t) * vignette};

      // Hair cap.
      const double hx = (dx - cx) / (rx * 1.10);
      const double hy = (dy - (cy - ry * 0.92)) / (ry * 0.62);
      if (hx * hx + hy * hy <= 1.0) {
        const double strand = 0.5 + 0.5 * std::sin(dx * 0.09 + hy * 5.0);
        color = Color{40.0 + 12.0 * strand, 29.0 + 9.0 * strand, 26.0 + 8.0 * strand};
      }

      // Face oval with soft antialiased rim.
      const double fx = (dx - cx) / rx;
      const double fy = (dy - cy) / ry;
      const double rf = std::sqrt(fx * fx + fy * fy);
      const double face_alpha = clamp01((1.0 - rf) * std::min(rx, ry) * 0.5);
      if (face_alpha > 0.0) {
        const double shade = 1.0 - 0.10 * fx - 0.14 * fy;
        const double cheek_l = std::exp(-((fx + 0.48) * (fx + 0.48) + (fy - 0.18) * (fy - 0.18)) / 0.055);
        const double cheek_r = std::exp(-((fx - 0.48) * (fx - 0.48) + (fy - 0.18) * (fy - 0.18)) / 0.055);
        const double blush = cheek_l + cheek_r;
        const double n1 = (hash01(x, y, 1) - 0.5) * 9.0;
        const double n2 = (hash01(x, y, 2) - 0.5) * 8.0;
        const double n3 = (hash01(x, y, 3) - 0.5) * 7.0;
        Color skin{214.0 * shade + 16.0 * blush + n1, 166.0 * shade - 4.0 * blush + n2,
                   140.0 * shade - 2.0 * blush + n3};
        blend(color, skin, face_alpha);

        // Nose shadow.
        const double nx = (dx - (cx + rx * 0.03)) / (rx * 0.075);
        const double ny = (dy - (cy + ry * 0.15)) / (ry * 0.045);
        const double nose = clamp01(1.0 - (nx * nx + ny * ny));
        if (nose > 0.0) {
          blend(color, Color{142.0 * shade, 98.0 * shade, 84.0 * shade}, nose * 0.35 * face_alpha);
        }
      }

      // Lips.
      const double mx = (dx - cx) / (rx * 0.17);
      const double my = (dy - mouth_y) / (ry * 0.055);
      const double ml = mx * mx + my * my;
      if (ml <= 1.0) {
        const double cov = clamp01((1.0 - ml) * 5.0 * feature_scale);
        const Color lip = (my < 0.0) ? Color{172.0, 74.0, 82.0} : Color{198.0, 96.0, 102.0};
        blend(color, lip, cov);
        if (std::fabs(my) < 0.08) {
          blend(color, Color{116.0, 46.0, 54.0}, cov * 0.6);
        }
      }

      // Eyes and eyebrows.
      for (int side = -1; side <= 1; side += 2) {
        const double ecx = cx + static_cast<double>(side) * eye_offset;
        const double tx = (dx - ecx) / (rx * 0.27);
        if (std::fabs(tx) < 1.0) {
          const double arch = brow_y - ry * 0.035 * (1.0 - tx * tx);
          const double thick = ry * 0.024 * (1.0 - 0.35 * tx * tx);
          const double cov = clamp01((thick - std::fabs(dy - arch)) * 0.8 + 0.5);
          if (cov > 0.0) {
            blend(color, Color{54.0, 38.0, 31.0}, cov);
          }
        }
        draw_eye_region(color, dx, dy, ecx, eye_y, eye_half_w, eye_half_h, iris_r, pupil_r);

        const double ex = (dx - ecx) / eye_half_w;
        const double ey = (dy - eye_y) / eye_half_h;
        const double se = ex * ex + ey * ey;
        if (ey < 0.0 && se > 0.72 && se < 1.22) {
          const double cov = smoothstep(1.22, 0.92, se) * clamp01((1.0 - std::fabs(ey)) * 1.3 + 0.35);
          blend(color, Color{30.0, 21.0, 19.0}, cov * 0.9);
        }
      }

      write_color(image, x, y, color);
    }
  }

  DemoPortrait result;
  result.image = std::move(image);
  result.geometry.left_eye = Vec2{cx - eye_offset, eye_y};
  result.geometry.right_eye = Vec2{cx + eye_offset, eye_y};
  const double jaw_angles[] = {150.0, 132.0, 114.0, 90.0, 66.0, 48.0, 30.0};
  for (double deg : jaw_angles) {
    const double rad = deg * kPi / 180.0;
    result.geometry.jawline.push_back(Vec2{cx + rx * std::cos(rad), cy + ry * std::sin(rad)});
  }
  return result;
}

Image make_demo_panorama(int width, int height) {
  Image image(width, height);
  const double w = static_cast<double>(width);
  const double h = static_cast<double>(height);

  const double sun_yaw = 35.0 * kPi / 180.0;
  const double sun_pitch = 22.0 * kPi / 180.0;
  const double sun_x = std::cos(sun_pitch) * std::sin(sun_yaw);
  const double sun_y = std::sin(sun_pitch);
  const double sun_z = std::cos(sun_pitch) * std::cos(sun_yaw);

  struct Marker {
    double yaw_rad;
    Color color;
  };
  const Marker markers[] = {
      {0.0, Color{224.0, 64.0, 58.0}},
      {90.0 * kPi / 180.0, Color{64.0, 186.0, 104.0}},
      {180.0 * kPi / 180.0, Color{72.0, 120.0, 230.0}},
      {-90.0 * kPi / 180.0, Color{238.0, 186.0, 64.0}},
  };

  for (int y = 0; y < height; ++y) {
    const double v = (static_cast<double>(y) + 0.5) / h;
    const double lat = (0.5 - v) * kPi;
    const double cos_lat = std::cos(lat);
    const double sin_lat = std::sin(lat);
    for (int x = 0; x < width; ++x) {
      const double u = (static_cast<double>(x) + 0.5) / w;
      const double lon = (u * 2.0 - 1.0) * kPi;
      const double sin_lon = std::sin(lon);
      const double cos_lon = std::cos(lon);
      const double dir_x = cos_lat * sin_lon;
      const double dir_y = sin_lat;
      const double dir_z = cos_lat * cos_lon;

      Color color;
      if (dir_y >= 0.0) {
        const double t = clamp01(dir_y);
        const double k = std::pow(t, 0.55);
        color = Color{255.0 + (28.0 - 255.0) * k, 170.0 + (74.0 - 170.0) * k,
                      112.0 + (164.0 - 112.0) * k};
        const double sd = std::max(0.0, dir_x * sun_x + dir_y * sun_y + dir_z * sun_z);
        const double halo = std::pow(sd, 10.0) * 0.55 + std::pow(sd, 90.0) * 0.9;
        const double disk = smoothstep(0.99905, 0.99955, sd);
        color.r += 120.0 * halo + 150.0 * disk;
        color.g += 92.0 * halo + 140.0 * disk;
        color.b += 40.0 * halo + 110.0 * disk;
        const double waves = 0.5 + 0.22 * std::sin(7.0 * lon + 1.8 * std::sin(3.0 * lat)) +
                             0.18 * std::sin(11.0 * lon - 5.0 * lat + 0.7) +
                             0.10 * std::sin(17.0 * lon + 9.0 * lat);
        const double cloud = smoothstep(0.62, 0.86, waves) * std::exp(-t * 2.6);
        const Color cloud_color{250.0 - 20.0 * t, 246.0 - 18.0 * t, 240.0 - 10.0 * t};
        blend(color, cloud_color, cloud * 0.75);
      } else {
        const double depth = clamp01(-dir_y);
        const double k = std::pow(depth, 0.5);
        color = Color{96.0 + (34.0 - 96.0) * k, 122.0 + (42.0 - 122.0) * k,
                      104.0 + (52.0 - 104.0) * k};
        const double checker_lon = std::sin(10.0 * lon);
        const double checker_lat = std::sin(10.0 * lat);
        const double tile = (checker_lon * checker_lat > 0.0) ? 1.0 : -1.0;
        const double grid_lon = smoothstep(0.965, 0.995, std::fabs(std::sin(24.0 * lon)));
        const double grid_lat = smoothstep(0.965, 0.995, std::fabs(std::sin(24.0 * lat)));
        const double grid = std::max(grid_lon, grid_lat);
        color.r += 10.0 * tile + (215.0 - color.r) * grid * 0.45;
        color.g += 12.0 * tile + (235.0 - color.g) * grid * 0.45;
        color.b += 10.0 * tile + (220.0 - color.b) * grid * 0.45;
      }

      // Bright horizon hairline.
      const double horizon = std::exp(-(dir_y * dir_y) / (0.006 * 0.006));
      blend(color, Color{255.0, 238.0, 196.0}, horizon * 0.55);

      // Cardinal direction panels split across the +/-180 seam for yaw=180.
      if (std::fabs(sin_lat) < 0.22) {
        for (const Marker& marker : markers) {
          double delta = std::atan2(dir_x, dir_z) - marker.yaw_rad;
          while (delta > kPi) {
            delta -= 2.0 * kPi;
          }
          while (delta < -kPi) {
            delta += 2.0 * kPi;
          }
          if (std::fabs(delta) < 0.20) {
            const double stripe = (std::sin(delta * 95.0) > 0.0) ? 1.0 : 0.0;
            Color panel = marker.color;
            const double mix = 0.35 * stripe;
            panel.r += (250.0 - panel.r) * mix;
            panel.g += (250.0 - panel.g) * mix;
            panel.b += (250.0 - panel.b) * mix;
            const double edge = smoothstep(0.20, 0.185, std::fabs(delta)) *
                                smoothstep(0.22, 0.195, std::fabs(sin_lat));
            blend(color, panel, edge);
          }
        }
      }

      write_color(image, x, y, color);
    }
  }
  return image;
}

}  // namespace panobeauty::studio