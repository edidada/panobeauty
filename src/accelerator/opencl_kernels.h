#pragma once

// OpenCL C source for the panobeauty GPU backend. Compiled at runtime on the
// selected device, so there is no offline kernel compiler dependency.

namespace panobeauty::detail {

inline constexpr const char* kOpenClKernelSource = R"PB(
inline uchar pb_to_u8(float v) {
  if (!(v > 0.0f)) return (uchar)0;
  if (v >= 255.0f) return (uchar)255;
  return (uchar)(v + 0.5f);
}

inline int pb_clamp_i(int v, int lo, int hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

inline float pb_bilerp(float c00, float c10, float c01, float c11, float tx, float ty) {
  float top = c00 + (c10 - c00) * tx;
  float bottom = c01 + (c11 - c01) * tx;
  return top + (bottom - top) * ty;
}

__kernel void pano_render(__global const uchar4* tex, int tex_w, int tex_h,
                          __global uchar4* out, int out_w, int out_h,
                          float fx, float fy, float fz,
                          float rx, float ry, float rz,
                          float ux, float uy, float uz,
                          float tan_h, float tan_v) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= out_w || y >= out_h) return;

  float ndc_x = (2.0f * ((float)x + 0.5f)) / (float)out_w - 1.0f;
  float ndc_y = 1.0f - (2.0f * ((float)y + 0.5f)) / (float)out_h;
  float dx = fx + rx * (ndc_x * tan_h) + ux * (ndc_y * tan_v);
  float dy = fy + ry * (ndc_x * tan_h) + uy * (ndc_y * tan_v);
  float dz = fz + rz * (ndc_x * tan_h) + uz * (ndc_y * tan_v);
  float len = sqrt(dx * dx + dy * dy + dz * dz);
  float inv = (len > 0.0f) ? (1.0f / len) : 0.0f;
  dx *= inv;
  dy *= inv;
  dz *= inv;

  float lon = atan2(dx, dz);
  float lat = asin(clamp(dy, -1.0f, 1.0f));
  float u = clamp((lon + 3.14159265358979323846f) / 6.28318530717958647692f, 0.0f, 1.0f);
  float v = clamp((1.57079632679489661923f - lat) / 3.14159265358979323846f, 0.0f, 1.0f);

  float fx_t = u * (float)tex_w - 0.5f;
  float fy_t = v * (float)tex_h - 0.5f;
  float fx_floor = floor(fx_t);
  float fy_floor = floor(fy_t);
  float tx = fx_t - fx_floor;
  float ty = fy_t - fy_floor;
  int ix = (int)fx_floor;
  int iy = (int)fy_floor;
  int x0 = ix % tex_w;
  if (x0 < 0) x0 += tex_w;
  int x1 = (ix + 1) % tex_w;
  if (x1 < 0) x1 += tex_w;
  int y0 = pb_clamp_i(iy, 0, tex_h - 1);
  int y1 = pb_clamp_i(iy + 1, 0, tex_h - 1);

  uchar4 p00 = tex[y0 * tex_w + x0];
  uchar4 p10 = tex[y0 * tex_w + x1];
  uchar4 p01 = tex[y1 * tex_w + x0];
  uchar4 p11 = tex[y1 * tex_w + x1];
  float r = pb_bilerp((float)p00.x, (float)p10.x, (float)p01.x, (float)p11.x, tx, ty);
  float g = pb_bilerp((float)p00.y, (float)p10.y, (float)p01.y, (float)p11.y, tx, ty);
  float b = pb_bilerp((float)p00.z, (float)p10.z, (float)p01.z, (float)p11.z, tx, ty);
  float a = pb_bilerp((float)p00.w, (float)p10.w, (float)p01.w, (float)p11.w, tx, ty);
  out[y * out_w + x] = (uchar4)(pb_to_u8(r), pb_to_u8(g), pb_to_u8(b), pb_to_u8(a));
}

__kernel void beauty_warp(__global const uchar4* src, __global uchar4* dst,
                          int w, int h,
                          int eyes_count, __global const float2* eyes, float eye_radius,
                          float big_eyes,
                          int jaw_count, __global const float2* jaw, float jaw_radius,
                          float jaw_max_shift, float slim_face,
                          int have_center, float center_x, float center_y) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;

  float px = (float)x;
  float py = (float)y;
  float sx = px;
  float sy = py;

  if (big_eyes > 0.0f) {
    float er2 = eye_radius * eye_radius;
    for (int i = 0; i < eyes_count; ++i) {
      float2 eye = eyes[i];
      float dx = px - eye.x;
      float dy = py - eye.y;
      float r2 = (dx * dx + dy * dy) / er2;
      if (r2 < 1.0f) {
        float falloff = 1.0f - r2;
        float k = big_eyes * 0.35f * falloff * falloff;
        sx -= dx * k;
        sy -= dy * k;
      }
    }
  }

  if (slim_face > 0.0f && jaw_count > 0 && have_center != 0) {
    float dx = px - center_x;
    float dy = py - center_y;
    float dist = sqrt(dx * dx + dy * dy);
    if (dist > 1.0e-6f) {
      float jr2_scale = jaw_radius * jaw_radius;
      float influence = 0.0f;
      for (int i = 0; i < jaw_count; ++i) {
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
        float shift = slim_face * jaw_max_shift * weight;
        float inv = 1.0f / dist;
        sx += dx * inv * shift;
        sy += dy * inv * shift;
      }
    }
  }

  float cx = sx < 0.0f ? 0.0f : (sx > (float)(w - 1) ? (float)(w - 1) : sx);
  float cy = sy < 0.0f ? 0.0f : (sy > (float)(h - 1) ? (float)(h - 1) : sy);
  float fxl = floor(cx);
  float fyl = floor(cy);
  int x0 = (int)fxl;
  int y0 = (int)fyl;
  int x1 = x0 + 1 < w ? x0 + 1 : w - 1;
  int y1 = y0 + 1 < h ? y0 + 1 : h - 1;
  float tx = cx - fxl;
  float ty = cy - fyl;
  uchar4 p00 = src[y0 * w + x0];
  uchar4 p10 = src[y0 * w + x1];
  uchar4 p01 = src[y1 * w + x0];
  uchar4 p11 = src[y1 * w + x1];
  float r = pb_bilerp((float)p00.x, (float)p10.x, (float)p01.x, (float)p11.x, tx, ty);
  float g = pb_bilerp((float)p00.y, (float)p10.y, (float)p01.y, (float)p11.y, tx, ty);
  float b = pb_bilerp((float)p00.z, (float)p10.z, (float)p01.z, (float)p11.z, tx, ty);
  float a = pb_bilerp((float)p00.w, (float)p10.w, (float)p01.w, (float)p11.w, tx, ty);
  dst[y * w + x] = (uchar4)(pb_to_u8(r), pb_to_u8(g), pb_to_u8(b), pb_to_u8(a));
}

inline float pb_skin_prob(uchar4 p) {
  float r = (float)p.x;
  float g = (float)p.y;
  float b = (float)p.z;
  float y = 0.299f * r + 0.587f * g + 0.114f * b;
  float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
  float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
  return (cr >= 135.0f && cr <= 180.0f && cb >= 85.0f && cb <= 130.0f && y >= 45.0f) ? 1.0f : 0.0f;
}

__kernel void beauty_mask_h(__global const uchar4* img, __global float* mask_h,
                            int w, int h) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;
  float sum = 0.0f;
  for (int k = -2; k <= 2; ++k) {
    int xx = pb_clamp_i(x + k, 0, w - 1);
    sum += pb_skin_prob(img[y * w + xx]);
  }
  mask_h[y * w + x] = sum * 0.2f;
}

__kernel void beauty_mask_v(__global const float* mask_h, __global float* mask,
                            int w, int h) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;
  float sum = 0.0f;
  for (int k = -2; k <= 2; ++k) {
    int yy = pb_clamp_i(y + k, 0, h - 1);
    sum += mask_h[yy * w + x];
  }
  mask[y * w + x] = sum * 0.2f;
}

inline void pb_apply_tone(float* r, float* g, float* b, float m,
                          float whitening, float rosy) {
  float rr = *r;
  float gg = *g;
  float bb = *b;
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
  *r = rr;
  *g = gg;
  *b = bb;
}

__kernel void beauty_bilateral(__global const uchar4* src, __global const float* mask,
                               __global uchar4* dst, int w, int h,
                               int radius, float inv_space, float inv_color,
                               float strength, float whitening, float rosy) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;
  int idx = y * w + x;
  uchar4 center = src[idx];
  float m = mask[idx];
  if (!(m > 0.0f)) {
    dst[idx] = center;
    return;
  }
  float orig_r = (float)center.x;
  float orig_g = (float)center.y;
  float orig_b = (float)center.z;
  float sum_r = 0.0f;
  float sum_g = 0.0f;
  float sum_b = 0.0f;
  float weight_sum = 0.0f;
  for (int dy = -radius; dy <= radius; ++dy) {
    int yy = pb_clamp_i(y + dy, 0, h - 1);
    for (int dx = -radius; dx <= radius; ++dx) {
      int xx = pb_clamp_i(x + dx, 0, w - 1);
      uchar4 q = src[yy * w + xx];
      float dr = (float)q.x - orig_r;
      float dg = (float)q.y - orig_g;
      float db = (float)q.z - orig_b;
      float color_d2 = dr * dr + dg * dg + db * db;
      float spatial_d2 = (float)(dx * dx + dy * dy);
      float weight = exp(-spatial_d2 * inv_space - color_d2 * inv_color);
      sum_r += weight * (float)q.x;
      sum_g += weight * (float)q.y;
      sum_b += weight * (float)q.z;
      weight_sum += weight;
    }
  }
  float out_r = orig_r;
  float out_g = orig_g;
  float out_b = orig_b;
  if (weight_sum > 0.0f) {
    float blend = strength * m;
    blend = blend < 0.0f ? 0.0f : (blend > 1.0f ? 1.0f : blend);
    out_r = orig_r + (sum_r / weight_sum - orig_r) * blend;
    out_g = orig_g + (sum_g / weight_sum - orig_g) * blend;
    out_b = orig_b + (sum_b / weight_sum - orig_b) * blend;
  }
  pb_apply_tone(&out_r, &out_g, &out_b, m, whitening, rosy);
  dst[idx] = (uchar4)(pb_to_u8(out_r), pb_to_u8(out_g), pb_to_u8(out_b), center.w);
}

__kernel void beauty_tone(__global const uchar4* src, __global const float* mask,
                          __global uchar4* dst, int w, int h,
                          float whitening, float rosy) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;
  int idx = y * w + x;
  uchar4 c = src[idx];
  float m = mask[idx];
  if (!(m > 0.0f)) {
    dst[idx] = c;
    return;
  }
  float r = (float)c.x;
  float g = (float)c.y;
  float b = (float)c.z;
  pb_apply_tone(&r, &g, &b, m, whitening, rosy);
  dst[idx] = (uchar4)(pb_to_u8(r), pb_to_u8(g), pb_to_u8(b), c.w);
}

__kernel void beauty_sharpen(__global const uchar4* src, __global uchar4* dst,
                             int w, int h, float amount) {
  int x = (int)get_global_id(0);
  int y = (int)get_global_id(1);
  if (x >= w || y >= h) return;
  float sum_r = 0.0f;
  float sum_g = 0.0f;
  float sum_b = 0.0f;
  for (int dy = -1; dy <= 1; ++dy) {
    int yy = pb_clamp_i(y + dy, 0, h - 1);
    int wy = (dy == 0) ? 2 : 1;
    for (int dx = -1; dx <= 1; ++dx) {
      int xx = pb_clamp_i(x + dx, 0, w - 1);
      int wx = (dx == 0) ? 2 : 1;
      float weight = (float)(wx * wy);
      uchar4 q = src[yy * w + xx];
      sum_r += weight * (float)q.x;
      sum_g += weight * (float)q.y;
      sum_b += weight * (float)q.z;
    }
  }
  uchar4 c = src[y * w + x];
  float low_r = (float)pb_to_u8(sum_r / 16.0f);
  float low_g = (float)pb_to_u8(sum_g / 16.0f);
  float low_b = (float)pb_to_u8(sum_b / 16.0f);
  float r = (float)c.x;
  float g = (float)c.y;
  float b = (float)c.z;
  dst[y * w + x] = (uchar4)(pb_to_u8(r + (r - low_r) * amount),
                            pb_to_u8(g + (g - low_g) * amount),
                            pb_to_u8(b + (b - low_b) * amount), c.w);
}
)PB";

}  // namespace panobeauty::detail