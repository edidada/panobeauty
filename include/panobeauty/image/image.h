#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "panobeauty/export.h"

namespace panobeauty {

/// 8-bit RGBA pixel; memory layout is exactly r, g, b, a (4 bytes, no padding).
struct Rgba {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 255;
};

inline bool operator==(const Rgba& lhs, const Rgba& rhs) noexcept {
  return lhs.r == rhs.r && lhs.g == rhs.g && lhs.b == rhs.b && lhs.a == rhs.a;
}

inline bool operator!=(const Rgba& lhs, const Rgba& rhs) noexcept { return !(lhs == rhs); }

/// Tightly packed, row-major RGBA8 image.
///
/// `pixel(x, y)` and `row(y)` are unchecked fast paths (precondition: valid
/// coordinates). `at(x, y)` performs bounds checking and throws
/// std::out_of_range on misuse.
class PANOBEAUTY_API Image {
 public:
  Image() = default;

  /// Throws std::invalid_argument when width/height are not positive.
  Image(int width, int height);

  /// Creates an image filled with `fill`.
  Image(int width, int height, Rgba fill);

  int width() const noexcept { return width_; }
  int height() const noexcept { return height_; }
  bool empty() const noexcept { return pixels_.empty(); }
  std::size_t pixel_count() const noexcept { return pixels_.size(); }
  std::size_t size_bytes() const noexcept { return pixels_.size() * sizeof(Rgba); }

  /// Unchecked accessors. Precondition: 0 <= x < width, 0 <= y < height.
  Rgba& pixel(int x, int y) noexcept {
    return pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                   static_cast<std::size_t>(x)];
  }
  const Rgba& pixel(int x, int y) const noexcept {
    return pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                   static_cast<std::size_t>(x)];
  }

  /// Returns a pointer to the first pixel of row `y`. Precondition: valid y.
  Rgba* row(int y) noexcept { return pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_); }
  const Rgba* row(int y) const noexcept {
    return pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
  }

  Rgba* data() noexcept { return pixels_.data(); }
  const Rgba* data() const noexcept { return pixels_.data(); }

  /// Bounds-checked accessors; throw std::out_of_range when out of bounds.
  Rgba& at(int x, int y);
  const Rgba& at(int x, int y) const;

  void fill(Rgba color) noexcept;

 private:
  int width_ = 0;
  int height_ = 0;
  std::vector<Rgba> pixels_;
};

static_assert(sizeof(Rgba) == 4, "Rgba must be tightly packed to 4 bytes");

}  // namespace panobeauty