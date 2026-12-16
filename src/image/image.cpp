#include "panobeauty/image/image.h"

#include <algorithm>

namespace panobeauty {
namespace {

void validate_dimensions(int width, int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("Image: width and height must be positive");
  }
}

}  // namespace

Image::Image(int width, int height) : width_(width), height_(height) {
  validate_dimensions(width, height);
  pixels_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
}

Image::Image(int width, int height, Rgba fill_color) : Image(width, height) { fill(fill_color); }

Rgba& Image::at(int x, int y) {
  if (x < 0 || y < 0 || x >= width_ || y >= height_) {
    throw std::out_of_range("Image::at: pixel coordinates out of range");
  }
  return pixel(x, y);
}

const Rgba& Image::at(int x, int y) const {
  if (x < 0 || y < 0 || x >= width_ || y >= height_) {
    throw std::out_of_range("Image::at: pixel coordinates out of range");
  }
  return pixel(x, y);
}

void Image::fill(Rgba color) noexcept { std::fill(pixels_.begin(), pixels_.end(), color); }

}  // namespace panobeauty