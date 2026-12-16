#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include "panobeauty/beauty/beauty_pipeline.h"
#include "test_framework.hpp"

using panobeauty::BeautyParams;
using panobeauty::BeautyPipeline;
using panobeauty::FaceGeometry;
using panobeauty::Image;
using panobeauty::Rgba;
using panobeauty::Vec2;

namespace {

Rgba skin_pixel() { return Rgba{224, 172, 140, 255}; }

Image make_gradient(int w, int h) {
  Image img(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      img.pixel(x, y) = Rgba{static_cast<std::uint8_t>(x % 256),
                             static_cast<std::uint8_t>(y % 256),
                             static_cast<std::uint8_t>((x * 7 + y * 13) % 256), 255};
    }
  }
  return img;
}

double luma(const Rgba& p) {
  return 0.299 * static_cast<double>(p.r) + 0.587 * static_cast<double>(p.g) +
         0.114 * static_cast<double>(p.b);
}

double region_luma_mean(const Image& img, int x0, int y0, int x1, int y1) {
  double sum = 0.0;
  int count = 0;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      sum += luma(img.pixel(x, y));
      ++count;
    }
  }
  return sum / static_cast<double>(count);
}

double region_luma_stddev(const Image& img, int x0, int y0, int x1, int y1) {
  const double mean = region_luma_mean(img, x0, y0, x1, y1);
  double acc = 0.0;
  int count = 0;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const double d = luma(img.pixel(x, y)) - mean;
      acc += d * d;
      ++count;
    }
  }
  return std::sqrt(acc / static_cast<double>(count));
}

bool images_equal(const Image& a, const Image& b) {
  if (a.width() != b.width() || a.height() != b.height()) {
    return false;
  }
  for (int y = 0; y < a.height(); ++y) {
    for (int x = 0; x < a.width(); ++x) {
      if (a.pixel(x, y) != b.pixel(x, y)) {
        return false;
      }
    }
  }
  return true;
}

std::size_t count_differences(const Image& a, const Image& b) {
  std::size_t differences = 0;
  for (int y = 0; y < a.height(); ++y) {
    for (int x = 0; x < a.width(); ++x) {
      if (a.pixel(x, y) != b.pixel(x, y)) {
        ++differences;
      }
    }
  }
  return differences;
}

FaceGeometry two_eye_geometry() {
  FaceGeometry g;
  g.left_eye = Vec2{70.0, 100.0};
  g.right_eye = Vec2{130.0, 100.0};
  return g;
}

}  // namespace

PB_TEST(beauty, zero_params_is_identity) {
  const Image original = make_gradient(24, 16);
  Image img = original;

  BeautyPipeline pipeline;
  pipeline.process(img);
  PB_CHECK(images_equal(img, original));

  // Even with landmarks supplied, zero strengths must leave the image untouched.
  Image img2 = original;
  FaceGeometry geometry = two_eye_geometry();
  geometry.jawline.push_back(Vec2{60.0, 120.0});
  geometry.jawline.push_back(Vec2{140.0, 120.0});
  pipeline.process(img2, &geometry);
  PB_CHECK(images_equal(img2, original));
}

PB_TEST(beauty, parameter_validation) {
  BeautyParams params;
  PB_CHECK_NO_THROW(params.validate());

  params.whitening = 1.5;
  PB_CHECK_THROWS(params.validate(), std::invalid_argument);
  PB_CHECK_THROWS(BeautyPipeline(params), std::invalid_argument);

  params = BeautyParams{};
  params.skin_smoothing = -0.01;
  PB_CHECK_THROWS(params.validate(), std::invalid_argument);

  params = BeautyParams{};
  params.rosy = std::numeric_limits<double>::quiet_NaN();
  PB_CHECK_THROWS(params.validate(), std::invalid_argument);

  params = BeautyParams{};
  params.sharpen = std::numeric_limits<double>::infinity();
  PB_CHECK_THROWS(params.validate(), std::invalid_argument);

  params = BeautyParams{};
  params.big_eyes = 0.25;
  const BeautyPipeline pipeline(params);
  PB_CHECK(pipeline.params() == params);
  PB_CHECK(pipeline.params() != BeautyParams{});

  BeautyParams bad;
  bad.slim_face = 2.0;
  PB_CHECK_THROWS(pipeline.set_params(bad), std::invalid_argument);
  PB_CHECK(pipeline.params() == params);  // failed set_params leaves state untouched
}

PB_TEST(beauty, whitening_lifts_skin_only) {
  Image img(40, 24);
  const Rgba blue{0, 0, 255, 255};
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      img.pixel(x, y) = (x < 16) ? skin_pixel() : blue;
    }
  }

  BeautyParams params;
  params.whitening = 1.0;
  BeautyPipeline(params).process(img);

  // Interior skin pixel: mask == 1, so the documented formula applies exactly.
  PB_CHECK_EQ(static_cast<int>(img.pixel(5, 10).r), 230);
  PB_CHECK_EQ(static_cast<int>(img.pixel(5, 10).g), 189);
  PB_CHECK_EQ(static_cast<int>(img.pixel(5, 10).b), 163);
  PB_CHECK_EQ(static_cast<int>(img.pixel(5, 10).a), 255);

  // Far away from the skin region the feathered mask is zero: untouched.
  for (int x = 20; x < img.width(); ++x) {
    PB_CHECK(img.pixel(x, 10) == blue);
  }
}

PB_TEST(beauty, rosy_tint_moves_skin_channels) {
  Image img(20, 20, skin_pixel());
  BeautyParams params;
  params.rosy = 1.0;
  BeautyPipeline(params).process(img);

  const Rgba out = img.pixel(10, 10);
  PB_CHECK_EQ(static_cast<int>(out.r), 238);
  PB_CHECK_EQ(static_cast<int>(out.g), 169);
  PB_CHECK_EQ(static_cast<int>(out.b), 144);
  PB_CHECK_EQ(static_cast<int>(out.a), 255);

  // A non-skin image must stay bit-identical.
  Image blue(8, 8, Rgba{0, 0, 255, 255});
  const Image blue_original = blue;
  BeautyPipeline(params).process(blue);
  PB_CHECK(images_equal(blue, blue_original));
}

PB_TEST(beauty, smoothing_reduces_skin_noise_and_preserves_non_skin) {
  const int w = 40;
  const int h = 30;
  Image img(w, h);
  const Rgba blue{0, 0, 255, 255};
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      if (x < 16) {
        const int noise = ((x + y) % 2 == 0) ? 8 : -8;
        img.pixel(x, y) = Rgba{static_cast<std::uint8_t>(224 + noise),
                               static_cast<std::uint8_t>(172 + noise),
                               static_cast<std::uint8_t>(140 + noise), 255};
      } else {
        img.pixel(x, y) = blue;
      }
    }
  }

  const double before = region_luma_stddev(img, 5, 5, 12, 25);
  PB_CHECK(before > 4.0);

  BeautyParams params;
  params.skin_smoothing = 1.0;
  BeautyPipeline(params).process(img);

  const double after = region_luma_stddev(img, 5, 5, 12, 25);
  PB_CHECK(after < before * 0.6);

  // Non-skin pixels beyond the feathering radius are untouched.
  for (int y = 0; y < h; ++y) {
    for (int x = 20; x < w; ++x) {
      PB_CHECK(img.pixel(x, y) == blue);
    }
  }

  // A constant skin image is a fixed point of the bilateral filter.
  Image flat(16, 16, skin_pixel());
  const Image flat_original = flat;
  BeautyPipeline(params).process(flat);
  PB_CHECK(images_equal(flat, flat_original));
}

PB_TEST(beauty, sharpen_produces_edge_overshoot) {
  Image img(32, 8);
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      const std::uint8_t value = x < 16 ? static_cast<std::uint8_t>(100) : static_cast<std::uint8_t>(150);
      img.pixel(x, y) = Rgba{value, value, value, 255};
    }
  }

  BeautyParams params;
  params.sharpen = 1.0;
  BeautyPipeline(params).process(img);

  PB_CHECK(static_cast<int>(img.pixel(15, 4).r) < 100);
  PB_CHECK(static_cast<int>(img.pixel(16, 4).r) > 150);
  PB_CHECK_EQ(static_cast<int>(img.pixel(3, 4).r), 100);
  PB_CHECK_EQ(static_cast<int>(img.pixel(28, 4).r), 150);
  PB_CHECK_EQ(static_cast<int>(img.pixel(15, 4).a), 255);
}

PB_TEST(beauty, big_eyes_magnifies_within_radius_only) {
  const Image original = make_gradient(200, 200);
  Image img = original;

  BeautyParams params;
  params.big_eyes = 1.0;
  FaceGeometry geometry = two_eye_geometry();
  BeautyPipeline(params).process(img, &geometry);

  // Interocular distance 60 -> eye radius 18.
  PB_CHECK(img.pixel(10, 10) == original.pixel(10, 10));    // far away
  PB_CHECK(img.pixel(100, 100) == original.pixel(100, 100));  // between the eyes
  PB_CHECK(img.pixel(70, 100) == original.pixel(70, 100));    // eye centre is a fixed point
  PB_CHECK(img.pixel(100, 30) == original.pixel(100, 30));

  // Six pixels to the right of the left eye: content is pulled towards the centre.
  PB_CHECK(img.pixel(76, 100) != original.pixel(76, 100));
  PB_CHECK(static_cast<int>(img.pixel(76, 100).r) < static_cast<int>(original.pixel(76, 100).r));
  PB_CHECK_EQ(static_cast<int>(img.pixel(76, 100).a), 255);

  // Zero strength with the same landmarks is still an identity transform.
  Image untouched = original;
  BeautyPipeline{}.process(untouched, &geometry);
  PB_CHECK(images_equal(untouched, original));

  // A single eye landmark only affects that eye.
  Image single = original;
  FaceGeometry only_left;
  only_left.left_eye = Vec2{70.0, 100.0};
  BeautyPipeline(params).process(single, &only_left);
  PB_CHECK(single.pixel(76, 100) != original.pixel(76, 100));
  PB_CHECK(single.pixel(124, 100) == original.pixel(124, 100));
  PB_CHECK(single.pixel(130, 100) == original.pixel(130, 100));
  PB_CHECK_EQ(count_differences(single, original) > 0U, true);
}

PB_TEST(beauty, slim_face_pinches_around_jawline) {
  const Image original = make_gradient(200, 200);
  Image img = original;

  BeautyParams params;
  params.slim_face = 1.0;
  FaceGeometry geometry;
  geometry.jawline.push_back(Vec2{50.0, 150.0});
  geometry.jawline.push_back(Vec2{100.0, 160.0});
  geometry.jawline.push_back(Vec2{150.0, 150.0});
  BeautyPipeline(params).process(img, &geometry);

  // The jaw landmark itself samples further outwards -> the face gets slimmer.
  PB_CHECK(img.pixel(50, 150) != original.pixel(50, 150));
  PB_CHECK(static_cast<int>(img.pixel(50, 150).r) < static_cast<int>(original.pixel(50, 150).r));
  // Radius is 30 px around each jaw point: the corners and cheek centre stay put.
  PB_CHECK(img.pixel(0, 0) == original.pixel(0, 0));
  PB_CHECK(img.pixel(100, 60) == original.pixel(100, 60));
  PB_CHECK(img.pixel(199, 199) == original.pixel(199, 199));

  // Zero strength leaves the image untouched.
  Image untouched = original;
  BeautyPipeline{}.process(untouched, &geometry);
  PB_CHECK(images_equal(untouched, original));

  // Without jawline landmarks the slim request is a no-op.
  Image no_jaw = original;
  FaceGeometry empty_geometry;
  BeautyPipeline(params).process(no_jaw, &empty_geometry);
  PB_CHECK(images_equal(no_jaw, original));
}

PB_TEST(beauty, invalid_inputs_are_rejected) {
  BeautyPipeline pipeline;
  Image empty;
  PB_CHECK_THROWS(pipeline.process(empty), std::invalid_argument);

  Image img(16, 16, skin_pixel());
  PB_CHECK_THROWS(pipeline.process(empty, nullptr), std::invalid_argument);

  FaceGeometry bad_eye;
  bad_eye.left_eye = Vec2{std::numeric_limits<double>::quiet_NaN(), 10.0};
  BeautyParams eye_params;
  eye_params.big_eyes = 0.5;
  PB_CHECK_THROWS(BeautyPipeline(eye_params).process(img, &bad_eye), std::invalid_argument);

  FaceGeometry bad_jaw;
  bad_jaw.jawline.push_back(Vec2{1.0, std::numeric_limits<double>::infinity()});
  BeautyParams slim_params;
  slim_params.slim_face = 0.5;
  PB_CHECK_THROWS(BeautyPipeline(slim_params).process(img, &bad_jaw), std::invalid_argument);

  // A null geometry simply skips the warps.
  Image plain = make_gradient(16, 16);
  const Image plain_original = plain;
  BeautyPipeline(eye_params).process(plain, nullptr);
  PB_CHECK(images_equal(plain, plain_original));
}

PB_TEST(beauty, out_of_image_landmarks_are_harmless) {
  const Image original = make_gradient(64, 64);
  Image img = original;

  BeautyParams params;
  params.big_eyes = 0.8;
  params.slim_face = 0.8;
  FaceGeometry geometry;
  geometry.left_eye = Vec2{-500.0, 3000.0};
  geometry.jawline.push_back(Vec2{10000.0, -10000.0});

  PB_CHECK_NO_THROW(BeautyPipeline(params).process(img, &geometry));
  PB_CHECK(images_equal(img, original));
}

PB_TEST(beauty, combined_pipeline_is_deterministic) {
  const Image original = make_gradient(120, 120);

  BeautyParams params;
  params.skin_smoothing = 0.7;
  params.whitening = 0.4;
  params.rosy = 0.3;
  params.sharpen = 0.5;
  params.slim_face = 0.6;
  params.big_eyes = 0.8;

  FaceGeometry geometry = two_eye_geometry();
  geometry.jawline.push_back(Vec2{45.0, 130.0});
  geometry.jawline.push_back(Vec2{75.0, 150.0});
  geometry.jawline.push_back(Vec2{125.0, 150.0});
  geometry.jawline.push_back(Vec2{155.0, 130.0});

  Image run_a = original;
  Image run_b = original;
  const BeautyPipeline pipeline(params);
  pipeline.process(run_a, &geometry);
  pipeline.process(run_b, &geometry);

  PB_CHECK(images_equal(run_a, run_b));
  PB_CHECK(!images_equal(run_a, original));
  PB_CHECK(count_differences(run_a, original) > 1000U);

  // Alpha is never modified by any stage.
  for (int y = 0; y < run_a.height(); ++y) {
    for (int x = 0; x < run_a.width(); ++x) {
      if (run_a.pixel(x, y).a != 255) {
        PB_CHECK_EQ(static_cast<int>(run_a.pixel(x, y).a), 255);
      }
    }
  }
}