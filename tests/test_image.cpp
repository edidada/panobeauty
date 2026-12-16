#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "panobeauty/image/image.h"
#include "panobeauty/image/io.h"
#include "test_framework.hpp"

using panobeauty::Image;
using panobeauty::IoError;
using panobeauty::Rgba;

namespace {

std::filesystem::path temp_path(const std::string& name) {
  static int counter = 0;
  ++counter;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  return std::filesystem::temp_directory_path() /
         ("panobeauty_test_" + std::to_string(stamp) + "_" + std::to_string(counter) + "_" + name);
}

void write_raw(const std::filesystem::path& path, const std::string& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

void append_byte(std::string& out, int value) {
  out.push_back(static_cast<char>(static_cast<unsigned char>(value & 0xFF)));
}

void remove_quietly(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::remove(path, ec);
}

bool same_rgb(const Rgba& a, const Rgba& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

bool expect_load_ppm_fails(const std::string& name, const std::string& bytes) {
  const std::filesystem::path path = temp_path(name);
  write_raw(path, bytes);
  bool threw = false;
  try {
    const Image loaded = panobeauty::load_ppm(path);
    (void)loaded;
  } catch (const IoError&) {
    threw = true;
  }
  remove_quietly(path);
  return threw;
}

}  // namespace

PB_TEST(image, dimensions_fill_and_checked_access) {
  Image img(4, 3);
  PB_CHECK_EQ(img.width(), 4);
  PB_CHECK_EQ(img.height(), 3);
  PB_CHECK(!img.empty());
  PB_CHECK_EQ(img.pixel_count(), 12U);
  PB_CHECK_EQ(img.size_bytes(), 48U);

  const Rgba fill_color{10, 20, 30, 255};
  img.fill(fill_color);
  for (int y = 0; y < img.height(); ++y) {
    for (int x = 0; x < img.width(); ++x) {
      PB_CHECK(img.pixel(x, y) == fill_color);
    }
  }

  img.at(3, 2) = Rgba{1, 2, 3, 4};
  PB_CHECK(img.pixel(3, 2) == (Rgba{1, 2, 3, 4}));
  PB_CHECK_EQ(img.row(2)[3].g, static_cast<std::uint8_t>(2));

  PB_CHECK_THROWS(img.at(4, 0), std::out_of_range);
  PB_CHECK_THROWS(img.at(0, 3), std::out_of_range);
  PB_CHECK_THROWS(img.at(-1, 0), std::out_of_range);

  PB_CHECK_THROWS(Image(0, 10), std::invalid_argument);
  PB_CHECK_THROWS(Image(10, -1), std::invalid_argument);
}

PB_TEST(image, ppm_roundtrip) {
  Image img(3, 2);
  img.pixel(0, 0) = Rgba{0, 0, 0, 255};
  img.pixel(1, 0) = Rgba{255, 255, 255, 255};
  img.pixel(2, 0) = Rgba{10, 20, 30, 255};
  img.pixel(0, 1) = Rgba{200, 100, 50, 255};
  img.pixel(1, 1) = Rgba{1, 2, 3, 255};
  img.pixel(2, 1) = Rgba{254, 128, 64, 128};  // alpha must be dropped and reloaded as 255

  const std::filesystem::path path = temp_path("roundtrip.ppm");
  panobeauty::save_ppm(path, img);
  const Image loaded = panobeauty::load_ppm(path);
  remove_quietly(path);

  PB_CHECK_EQ(loaded.width(), 3);
  PB_CHECK_EQ(loaded.height(), 2);
  for (int y = 0; y < 2; ++y) {
    for (int x = 0; x < 3; ++x) {
      PB_CHECK(loaded.pixel(x, y) == (Rgba{img.pixel(x, y).r, img.pixel(x, y).g, img.pixel(x, y).b, 255}));
    }
  }
}

PB_TEST(image, ppm_parses_comments_and_crlf) {
  std::string bytes = "P6\r\n# leading comment\r\n2 1\r\n# width/height done\n255\r\n";
  append_byte(bytes, 255);
  append_byte(bytes, 0);
  append_byte(bytes, 0);
  append_byte(bytes, 0);
  append_byte(bytes, 255);
  append_byte(bytes, 0);

  const std::filesystem::path path = temp_path("comments.ppm");
  write_raw(path, bytes);
  const Image loaded = panobeauty::load_ppm(path);
  remove_quietly(path);

  PB_CHECK_EQ(loaded.width(), 2);
  PB_CHECK_EQ(loaded.height(), 1);
  PB_CHECK(loaded.pixel(0, 0) == (Rgba{255, 0, 0, 255}));
  PB_CHECK(loaded.pixel(1, 0) == (Rgba{0, 255, 0, 255}));
}

PB_TEST(image, pgm_grayscale_is_expanded) {
  std::string bytes = "P5\n2 1\n255\n";
  append_byte(bytes, 0);
  append_byte(bytes, 200);

  const std::filesystem::path path = temp_path("gray.pgm");
  write_raw(path, bytes);
  const Image loaded = panobeauty::load_image(path);  // dispatch on .pgm
  remove_quietly(path);

  PB_CHECK_EQ(loaded.width(), 2);
  PB_CHECK_EQ(loaded.height(), 1);
  PB_CHECK(loaded.pixel(0, 0) == (Rgba{0, 0, 0, 255}));
  PB_CHECK(loaded.pixel(1, 0) == (Rgba{200, 200, 200, 255}));
}

PB_TEST(image, ppm_scales_custom_maxval) {
  // maxval 15 (4-bit samples)
  std::string four_bit = "P6 1 1 15 ";
  append_byte(four_bit, 15);
  append_byte(four_bit, 0);
  append_byte(four_bit, 7);
  const std::filesystem::path path1 = temp_path("max15.ppm");
  write_raw(path1, four_bit);
  const Image img1 = panobeauty::load_ppm(path1);
  remove_quietly(path1);
  PB_CHECK(img1.pixel(0, 0) == (Rgba{255, 0, 119, 255}));

  // maxval 65535 (16-bit big-endian samples)
  std::string sixteen_bit = "P6\n1 1\n65535\n";
  append_byte(sixteen_bit, 0xFF);
  append_byte(sixteen_bit, 0xFF);
  append_byte(sixteen_bit, 0x00);
  append_byte(sixteen_bit, 0x00);
  append_byte(sixteen_bit, 0x80);
  append_byte(sixteen_bit, 0x80);
  const std::filesystem::path path2 = temp_path("max65535.ppm");
  write_raw(path2, sixteen_bit);
  const Image img2 = panobeauty::load_ppm(path2);
  remove_quietly(path2);
  PB_CHECK(img2.pixel(0, 0) == (Rgba{255, 0, 128, 255}));
}

PB_TEST(image, ppm_rejects_malformed_input) {
  PB_CHECK(expect_load_ppm_fails("empty.ppm", ""));
  PB_CHECK(expect_load_ppm_fails("p3.ppm", "P3\n1 1\n255\n255 0 0\n"));
  PB_CHECK(expect_load_ppm_fails("zero_w.ppm", "P6\n0 1\n255\n"));
  PB_CHECK(expect_load_ppm_fails("zero_max.ppm", "P6\n1 1\n0\n"));
  PB_CHECK(expect_load_ppm_fails("nonnumeric.ppm", "P6\n1 x\n255\n"));

  std::string truncated = "P6\n2 2\n255\n";
  truncated.push_back('\x01');
  truncated.push_back('\x02');
  truncated.push_back('\x03');
  PB_CHECK(expect_load_ppm_fails("truncated.ppm", truncated));

  std::string truncated16 = "P6\n1 1\n256\n";
  append_byte(truncated16, 1);
  PB_CHECK(expect_load_ppm_fails("truncated16.ppm", truncated16));
}

PB_TEST(image, io_dispatch_and_errors) {
  const std::filesystem::path missing = temp_path("does_not_exist.ppm");
  PB_CHECK_THROWS(panobeauty::load_ppm(missing), IoError);
  PB_CHECK_THROWS(panobeauty::load_image(missing), IoError);

  const Image img(2, 2, Rgba{1, 2, 3, 255});
  const std::filesystem::path png_path = temp_path("unsupported.png");
  PB_CHECK_THROWS(panobeauty::save_image(png_path, img), IoError);
  remove_quietly(png_path);

  const Image empty;
  const std::filesystem::path empty_path = temp_path("empty_out.ppm");
  PB_CHECK_THROWS(panobeauty::save_ppm(empty_path, empty), IoError);

  // Extension matching is case-insensitive.
  const std::filesystem::path upper = temp_path("UPPER.PPM");
  panobeauty::save_image(upper, img);
  const Image loaded = panobeauty::load_image(upper);
  remove_quietly(upper);
  PB_CHECK_EQ(loaded.width(), 2);
}

PB_TEST(image, unsupported_extension_on_load) {
  const std::filesystem::path path = temp_path("valid.ppm");
  write_raw(path, "P6\n1 1\n255\n\x01\x02\x03");
  const std::filesystem::path wrong_ext = temp_path("valid.bmp");
  write_raw(wrong_ext, "P6\n1 1\n255\n\x01\x02\x03");
  const Image ok = panobeauty::load_image(path);
  PB_CHECK(ok.pixel(0, 0) == (Rgba{1, 2, 3, 255}));
  PB_CHECK_THROWS(panobeauty::load_image(wrong_ext), IoError);
  remove_quietly(path);
  remove_quietly(wrong_ext);
}

PB_TEST(image, same_rgb_helper_sanity) {
  PB_CHECK(same_rgb(Rgba{1, 2, 3, 255}, Rgba{1, 2, 3, 4}));
  PB_CHECK(!same_rgb(Rgba{1, 2, 3, 255}, Rgba{1, 2, 4, 255}));
}