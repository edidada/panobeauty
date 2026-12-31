#pragma once

// Metal Shading Language source for the panobeauty macOS GPU backend.
// Compiled at runtime on the selected MTLDevice, cached for the process life.

namespace panobeauty::detail {

inline constexpr const char* kMetalKernelSource = R"PB(
#include <metal_stdlib>
using namespace metal;

struct PanoParams {
  int tex_w;
  int tex_h;
  int out_w;
  int out_h;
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
  int w;
  int h;
  int eyes_count;
  float eye_radius;
  float big_eyes;
  int jaw_count;
  float jaw_radius;
  float jaw_max_shift;
  float slim_face;
  int have_center;
  float center_x;
  float center_y;
};

struct MaskParams {
  int w;
  int h;
};

struct BilateralParams {
  int w;
  int h;
  int radius;
  float inv_space;
  float inv_color;
  float strength;
  float whitening;
  float rosy;
};

struct ToneParams {
  int w;
  int h;
  float whitening;
  float rosy;
};

struct SharpenParams {
  int w;
  int h;
  float amount;
};

static inline uchar pb_to_u8(float v) {
  if (!(v > 0.0f)) return uchar(0);
  if (v >= 255.0f) return uchar(255);
  return uchar(v + 0.5f);
}

static inline int pb_clamp_i(int v, int lo, int hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static inline float pb_bilerp(float c00, float c10, float c01, float c11, float tx, float ty) {
  float top = c00 + (c10 - c00) * tx;
  float bottom = c01 + (c11 - c01) * tx;
  return top + (bottom - top) * ty;
}

kernel void pano_render(device const uchar4* tex [[buffer(0)]],
                        device uchar4* out [[buffer(1)]],
                        constant PanoParams& p [[buffer(2)]],
                        uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.out_w || y >= p.out_h) return;

  float ndc_x = (2.0f * (static_cast<float>(x) + 0.5f)) / static_cast<float>(p.out_w) - 1.0f;
  float ndc_y = 1.0f - (2.0f * (static_cast<float>(y) + 0.5f)) / static_cast<float>(p.out_h);
  float dx = p.fx + p.rx * (ndc_x * p.tan_h) + p.ux * (ndc_y * p.tan_v);
  float dy = p.fy + p.ry * (ndc_x * p.tan_h) + p.uy * (ndc_y * p.tan_v);
  float dz = p.fz + p.rz * (ndc_x * p.tan_h) + p.uz * (ndc_y * p.tan_v);
  float len = sqrt(dx * dx + dy * dy + dz * dz);
  float inv = (len > 0.0f) ? (1.0f / len) : 0.0f;
  dx *= inv;
  dy *= inv;
  dz *= inv;

  float lon = atan2(dx, dz);
  float lat = asin(clamp(dy, -1.0f, 1.0f));
  float u = clamp((lon + 3.14159265358979323846f) / 6.28318530717958647692f, 0.0f, 1.0f);
  float v = clamp((1.57079632679489661923f - lat) / 3.14159265358979323846f, 0.0f, 1.0f);

  float fx_t = u * static_cast<float>(p.tex_w) - 0.5f;
  float fy_t = v * static_cast<float>(p.tex_h) - 0.5f;
  float fx_floor = floor(fx_t);
  float fy_floor = floor(fy_t);
  float tx = fx_t - fx_floor;
  float ty = fy_t - fy_floor;
  int ix = static_cast<int>(fx_floor);
  int iy = static_cast<int>(fy_floor);
  int x0 = ix % p.tex_w;
  if (x0 < 0) x0 += p.tex_w;
  int x1 = (ix + 1) % p.tex_w;
  if (x1 < 0) x1 += p.tex_w;
  int y0 = pb_clamp_i(iy, 0, p.tex_h - 1);
  int y1 = pb_clamp_i(iy + 1, 0, p.tex_h - 1);

  uchar4 p00 = tex[y0 * p.tex_w + x0];
  uchar4 p10 = tex[y0 * p.tex_w + x1];
  uchar4 p01 = tex[y1 * p.tex_w + x0];
  uchar4 p11 = tex[y1 * p.tex_w + x1];
  float r = pb_bilerp(static_cast<float>(p00.x), static_cast<float>(p10.x),
                      static_cast<float>(p01.x), static_cast<float>(p11.x), tx, ty);
  float g = pb_bilerp(static_cast<float>(p00.y), static_cast<float>(p10.y),
                      static_cast<float>(p01.y), static_cast<float>(p11.y), tx, ty);
  float b = pb_bilerp(static_cast<float>(p00.z), static_cast<float>(p10.z),
                      static_cast<float>(p01.z), static_cast<float>(p11.z), tx, ty);
  float a = pb_bilerp(static_cast<float>(p00.w), static_cast<float>(p10.w),
                      static_cast<float>(p01.w), static_cast<float>(p11.w), tx, ty);
  out[y * p.out_w + x] = uchar4(pb_to_u8(r), pb_to_u8(g), pb_to_u8(b), pb_to_u8(a));
}

kernel void beauty_warp(device const uchar4* src [[buffer(0)]],
                        device uchar4* dst [[buffer(1)]],
                        constant WarpParams& p [[buffer(2)]],
                        device const float2* eyes [[buffer(3)]],
                        device const float2* jaw [[buffer(4)]],
                        uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;

  float px = static_cast<float>(x);
  float py = static_cast<float>(y);
  float sx = px;
  float sy = py;

  if (p.big_eyes > 0.0f) {
    float er2 = p.eye_radius * p.eye_radius;
    for (int i = 0; i < p.eyes_count; ++i) {
      float2 eye = eyes[i];
      float dx = px - eye.x;
      float dy = py - eye.y;
      float r2 = (dx * dx + dy * dy) / er2;
      if (r2 < 1.0f) {
        float falloff = 1.0f - r2;
        float k = p.big_eyes * 0.35f * falloff * falloff;
        sx -= dx * k;
        sy -= dy * k;
      }
    }
  }

  if (p.slim_face > 0.0f && p.jaw_count > 0 && p.have_center != 0) {
    float dx = px - p.center_x;
    float dy = py - p.center_y;
    float dist = sqrt(dx * dx + dy * dy);
    if (dist > 1.0e-6f) {
      float jr2_scale = p.jaw_radius * p.jaw_radius;
      float influence = 0.0f;
      for (int i = 0; i < p.jaw_count; ++i) {
        float2 jp = jaw[i];
        float jx = px - jp.x;
        float jy = py - jp.y;
        float jr2 = (jx * jx + jy * jy) / jr2_scale;
        if (jr2 < 1.0f) {
          float f = 1.0f - jr2;
          influence += f * f;
        }
      }
      if (influence > 0.0f) {
        float weight = influence < 1.0f ? influence : 1.0f;
        float shift = p.slim_face * p.jaw_max_shift * weight;
        float inv = 1.0f / dist;
        sx += dx * inv * shift;
        sy += dy * inv * shift;
      }
    }
  }

  float cx = sx < 0.0f ? 0.0f : (sx > static_cast<float>(p.w - 1) ? static_cast<float>(p.w - 1) : sx);
  float cy = sy < 0.0f ? 0.0f : (sy > static_cast<float>(p.h - 1) ? static_cast<float>(p.h - 1) : sy);
  float fxl = floor(cx);
  float fyl = floor(cy);
  int x0 = static_cast<int>(fxl);
  int y0 = static_cast<int>(fyl);
  int x1 = x0 + 1 < p.w ? x0 + 1 : p.w - 1;
  int y1 = y0 + 1 < p.h ? y0 + 1 : p.h - 1;
  float tx = cx - fxl;
  float ty = cy - fyl;
  uchar4 p00 = src[y0 * p.w + x0];
  uchar4 p10 = src[y0 * p.w + x1];
  uchar4 p01 = src[y1 * p.w + x0];
  uchar4 p11 = src[y1 * p.w + x1];
  float r = pb_bilerp(static_cast<float>(p00.x), static_cast<float>(p10.x),
                      static_cast<float>(p01.x), static_cast<float>(p11.x), tx, ty);
  float g = pb_bilerp(static_cast<float>(p00.y), static_cast<float>(p10.y),
                      static_cast<float>(p01.y), static_cast<float>(p11.y), tx, ty);
  float b = pb_bilerp(static_cast<float>(p00.z), static_cast<float>(p10.z),
                      static_cast<float>(p01.z), static_cast<float>(p11.z), tx, ty);
  float a = pb_bilerp(static_cast<float>(p00.w), static_cast<float>(p10.w),
                      static_cast<float>(p01.w), static_cast<float>(p11.w), tx, ty);
  dst[y * p.w + x] = uchar4(pb_to_u8(r), pb_to_u8(g), pb_to_u8(b), pb_to_u8(a));
}

static inline float pb_skin_prob(uchar4 p) {
  float r = static_cast<float>(p.x);
  float g = static_cast<float>(p.y);
  float b = static_cast<float>(p.z);
  float y = 0.299f * r + 0.587f * g + 0.114f * b;
  float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
  float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
  return (cr >= 135.0f && cr <= 180.0f && cb >= 85.0f && cb <= 130.0f && y >= 45.0f) ? 1.0f : 0.0f;
}

kernel void beauty_mask_h(device const uchar4* img [[buffer(0)]],
                          device float* mask_h [[buffer(1)]],
                          constant MaskParams& p [[buffer(2)]],
                          uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;
  float sum = 0.0f;
  for (int k = -2; k <= 2; ++k) {
    int xx = pb_clamp_i(x + k, 0, p.w - 1);
    sum += pb_skin_prob(img[y * p.w + xx]);
  }
  mask_h[y * p.w + x] = sum * 0.2f;
}

kernel void beauty_mask_v(device const float* mask_h [[buffer(0)]],
                          device float* mask [[buffer(1)]],
                          constant MaskParams& p [[buffer(2)]],
                          uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;
  float sum = 0.0f;
  for (int k = -2; k <= 2; ++k) {
    int yy = pb_clamp_i(y + k, 0, p.h - 1);
    sum += mask_h[yy * p.w + x];
  }
  mask[y * p.w + x] = sum * 0.2f;
}

static inline float3 pb_apply_tone(float3 c, float m, float whitening, float rosy) {
  float rr = c.x;
  float gg = c.y;
  float bb = c.z;
  if (whitening > 0.0f) {
    float wgt = whitening * m * 0.20f;
    rr += (255.0f - rr) * wgt;
    gg += (255.0f - gg) * wgt;
    bb += (255.0f - bb) * wgt;
  }
  if (rosy > 0.0f) {
    float wgt = rosy * m;
    rr += 14.0f * wgt;
    gg -= 3.0f * wgt;
    bb += 4.0f * wgt;
  }
  return float3(rr, gg, bb);
}

kernel void beauty_bilateral(device const uchar4* src [[buffer(0)]],
                             device const float* mask [[buffer(1)]],
                             device uchar4* dst [[buffer(2)]],
                             constant BilateralParams& p [[buffer(3)]],
                             uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;
  int idx = y * p.w + x;
  uchar4 center = src[idx];
  float m = mask[idx];
  if (!(m > 0.0f)) {
    dst[idx] = center;
    return;
  }
  float orig_r = static_cast<float>(center.x);
  float orig_g = static_cast<float>(center.y);
  float orig_b = static_cast<float>(center.z);
  float sum_r = 0.0f;
  float sum_g = 0.0f;
  float sum_b = 0.0f;
  float weight_sum = 0.0f;
  for (int dy = -p.radius; dy <= p.radius; ++dy) {
    int yy = pb_clamp_i(y + dy, 0, p.h - 1);
    for (int dx = -p.radius; dx <= p.radius; ++dx) {
      int xx = pb_clamp_i(x + dx, 0, p.w - 1);
      uchar4 q = src[yy * p.w + xx];
      float dr = static_cast<float>(q.x) - orig_r;
      float dg = static_cast<float>(q.y) - orig_g;
      float db = static_cast<float>(q.z) - orig_b;
      float color_d2 = dr * dr + dg * dg + db * db;
      float spatial_d2 = static_cast<float>(dx * dx + dy * dy);
      float weight = exp(-spatial_d2 * p.inv_space - color_d2 * p.inv_color);
      sum_r += weight * static_cast<float>(q.x);
      sum_g += weight * static_cast<float>(q.y);
      sum_b += weight * static_cast<float>(q.z);
      weight_sum += weight;
    }
  }
  float out_r = orig_r;
  float out_g = orig_g;
  float out_b = orig_b;
  if (weight_sum > 0.0f) {
    float blend = clamp(p.strength * m, 0.0f, 1.0f);
    out_r = orig_r + (sum_r / weight_sum - orig_r) * blend;
    out_g = orig_g + (sum_g / weight_sum - orig_g) * blend;
    out_b = orig_b + (sum_b / weight_sum - orig_b) * blend;
  }
  float3 tuned = pb_apply_tone(float3(out_r, out_g, out_b), m, p.whitening, p.rosy);
  dst[idx] = uchar4(pb_to_u8(tuned.x), pb_to_u8(tuned.y), pb_to_u8(tuned.z), center.w);
}

kernel void beauty_tone(device const uchar4* src [[buffer(0)]],
                        device const float* mask [[buffer(1)]],
                        device uchar4* dst [[buffer(2)]],
                        constant ToneParams& p [[buffer(3)]],
                        uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;
  int idx = y * p.w + x;
  uchar4 c = src[idx];
  float m = mask[idx];
  if (!(m > 0.0f)) {
    dst[idx] = c;
    return;
  }
  float3 base = float3(static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.z));
  float3 tuned = pb_apply_tone(base, m, p.whitening, p.rosy);
  dst[idx] = uchar4(pb_to_u8(tuned.x), pb_to_u8(tuned.y), pb_to_u8(tuned.z), c.w);
}

kernel void beauty_sharpen(device const uchar4* src [[buffer(0)]],
                           device uchar4* dst [[buffer(1)]],
                           constant SharpenParams& p [[buffer(2)]],
                           uint2 gid [[thread_position_in_grid]]) {
  int x = static_cast<int>(gid.x);
  int y = static_cast<int>(gid.y);
  if (x >= p.w || y >= p.h) return;
  float sum_r = 0.0f;
  float sum_g = 0.0f;
  float sum_b = 0.0f;
  for (int dy = -1; dy <= 1; ++dy) {
    int yy = pb_clamp_i(y + dy, 0, p.h - 1);
    int wy = (dy == 0) ? 2 : 1;
    for (int dx = -1; dx <= 1; ++dx) {
      int xx = pb_clamp_i(x + dx, 0, p.w - 1);
      int wx = (dx == 0) ? 2 : 1;
      float weight = static_cast<float>(wx * wy);
      uchar4 q = src[yy * p.w + xx];
      sum_r += weight * static_cast<float>(q.x);
      sum_g += weight * static_cast<float>(q.y);
      sum_b += weight * static_cast<float>(q.z);
    }
  }
  uchar4 c = src[y * p.w + x];
  float low_r = static_cast<float>(pb_to_u8(sum_r / 16.0f));
  float low_g = static_cast<float>(pb_to_u8(sum_g / 16.0f));
  float low_b = static_cast<float>(pb_to_u8(sum_b / 16.0f));
  float r = static_cast<float>(c.x);
  float g = static_cast<float>(c.y);
  float b = static_cast<float>(c.z);
  dst[y * p.w + x] = uchar4(pb_to_u8(r + (r - low_r) * p.amount),
                            pb_to_u8(g + (g - low_g) * p.amount),
                            pb_to_u8(b + (b - low_b) * p.amount), c.w);
}
)PB";

}  // namespace panobeauty::detail
