#include "panobeauty/image/io.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace panobeauty {
namespace {

bool is_whitespace(unsigned char c) noexcept {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

/// Minimal PNM header tokenizer supporting '#' comments to end of line.
class Tokenizer {
 public:
  explicit Tokenizer(const std::string& data) : data_(data) {}

  bool next(std::string& token) {
    while (pos_ < data_.size()) {
      const unsigned char c = static_cast<unsigned char>(data_[pos_]);
      if (is_whitespace(c)) {
        ++pos_;
        continue;
      }
      if (c == '#') {
        while (pos_ < data_.size() && data_[pos_] != '\n' && data_[pos_] != '\r') {
          ++pos_;
        }
        continue;
      }
      break;
    }
    if (pos_ >= data_.size()) {
      return false;
    }
    token.clear();
    while (pos_ < data_.size()) {
      const unsigned char c = static_cast<unsigned char>(data_[pos_]);
      if (is_whitespace(c) || c == '#') {
        break;
      }
      token.push_back(data_[pos_]);
      ++pos_;
    }
    return true;
  }

  std::size_t position() const noexcept { return pos_; }

 private:
  const std::string& data_;
  std::size_t pos_ = 0;
};

bool parse_unsigned(const std::string& token, unsigned long long max_value, unsigned long long& out) {
  if (token.empty()) {
    return false;
  }
  unsigned long long value = 0;
  for (const char ch : token) {
    if (ch < '0' || ch > '9') {
      return false;
    }
    value = value * 10ULL + static_cast<unsigned long long>(ch - '0');
    if (value > max_value) {
      return false;
    }
  }
  out = value;
  return true;
}

std::string lower_extension(const std::filesystem::path& path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::string read_whole_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw IoError("cannot open file for reading: " + path.string());
  }
  std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!in.good() && !in.eof()) {
    throw IoError("I/O error while reading: " + path.string());
  }
  return data;
}

}  // namespace

Image load_ppm(const std::filesystem::path& path) {
  const std::string data = read_whole_file(path);
  Tokenizer tokenizer(data);
  std::string token;

  if (!tokenizer.next(token)) {
    throw IoError("empty file is not a PNM image: " + path.string());
  }
  bool is_color = false;
  if (token == "P6") {
    is_color = true;
  } else if (token == "P5") {
    is_color = false;
  } else {
    throw IoError("unsupported PNM magic (only binary P5/P6 are supported): " + path.string());
  }

  constexpr unsigned long long kMaxDimension = 65535ULL;
  unsigned long long width = 0;
  unsigned long long height = 0;
  unsigned long long maxval = 0;
  if (!tokenizer.next(token) || !parse_unsigned(token, kMaxDimension, width) || width == 0) {
    throw IoError("invalid PNM width: " + path.string());
  }
  if (!tokenizer.next(token) || !parse_unsigned(token, kMaxDimension, height) || height == 0) {
    throw IoError("invalid PNM height: " + path.string());
  }
  if (!tokenizer.next(token) || !parse_unsigned(token, 65535ULL, maxval) || maxval == 0) {
    throw IoError("invalid PNM maxval: " + path.string());
  }

  // Exactly one whitespace character separates the header from binary data.
  // Tolerate CRLF as that single separator.
  std::size_t pos = tokenizer.position();
  if (pos < data.size() && data[pos] == '\r' && pos + 1 < data.size() && data[pos + 1] == '\n') {
    pos += 2;
  } else if (pos < data.size() && is_whitespace(static_cast<unsigned char>(data[pos]))) {
    pos += 1;
  }

  const unsigned long long channels = is_color ? 3ULL : 1ULL;
  const unsigned long long bytes_per_sample = maxval < 256ULL ? 1ULL : 2ULL;
  const unsigned long long pixel_bytes = width * height * channels * bytes_per_sample;
  if (data.size() - pos < pixel_bytes) {
    throw IoError("truncated PNM pixel data: " + path.string());
  }

  const int w = static_cast<int>(width);
  const int h = static_cast<int>(height);
  Image image(w, h);

  const auto scale = [maxval](unsigned int raw) -> std::uint8_t {
    if (maxval == 255ULL) {
      return static_cast<std::uint8_t>(raw);
    }
    const unsigned long long scaled = (static_cast<unsigned long long>(raw) * 255ULL + maxval / 2ULL) / maxval;
    return static_cast<std::uint8_t>(scaled);
  };

  const unsigned char* base = reinterpret_cast<const unsigned char*>(data.data()) + pos;
  std::size_t offset = 0;
  Rgba* pixels = image.data();
  const std::size_t count = image.pixel_count();
  const bool wide = bytes_per_sample == 2ULL;

  for (std::size_t i = 0; i < count; ++i) {
    auto read_sample = [&]() -> unsigned int {
      unsigned int value = 0;
      if (wide) {
        value = (static_cast<unsigned int>(base[offset]) << 8) | static_cast<unsigned int>(base[offset + 1]);
        offset += 2;
      } else {
        value = base[offset];
        offset += 1;
      }
      return value;
    };

    if (is_color) {
      const unsigned int r = read_sample();
      const unsigned int g = read_sample();
      const unsigned int b = read_sample();
      pixels[i] = Rgba{scale(r), scale(g), scale(b), 255};
    } else {
      const unsigned int gray = read_sample();
      const std::uint8_t v = scale(gray);
      pixels[i] = Rgba{v, v, v, 255};
    }
  }

  return image;
}

void save_ppm(const std::filesystem::path& path, const Image& image) {
  if (image.empty()) {
    throw IoError("cannot write an empty image: " + path.string());
  }
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    throw IoError("cannot open file for writing: " + path.string());
  }

  out << "P6\n" << image.width() << ' ' << image.height() << "\n255\n";
  const std::size_t row_bytes = static_cast<std::size_t>(image.width()) * 3U;
  std::vector<char> buffer(row_bytes);
  for (int y = 0; y < image.height(); ++y) {
    const Rgba* row = image.row(y);
    for (int x = 0; x < image.width(); ++x) {
      const std::size_t index = static_cast<std::size_t>(x) * 3U;
      buffer[index] = static_cast<char>(row[x].r);
      buffer[index + 1] = static_cast<char>(row[x].g);
      buffer[index + 2] = static_cast<char>(row[x].b);
    }
    out.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (!out) {
      throw IoError("I/O error while writing: " + path.string());
    }
  }
  out.flush();
  if (!out) {
    throw IoError("I/O error while writing: " + path.string());
  }
}

Image load_image(const std::filesystem::path& path) {
  const std::string ext = lower_extension(path);
  if (ext == ".ppm" || ext == ".pgm") {
    return load_ppm(path);
  }
  throw IoError("unsupported image extension '" + ext + "' (supported: .ppm, .pgm): " + path.string());
}

void save_image(const std::filesystem::path& path, const Image& image) {
  const std::string ext = lower_extension(path);
  if (ext == ".ppm") {
    save_ppm(path, image);
    return;
  }
  throw IoError("unsupported image extension '" + ext + "' (supported: .ppm): " + path.string());
}

}  // namespace panobeauty