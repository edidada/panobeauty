#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>

#include "panobeauty/export.h"
#include "panobeauty/image/image.h"

namespace panobeauty {

/// Raised for any I/O or image format problem (missing file, malformed header,
/// truncated pixel data, unsupported format, ...).
class PANOBEAUTY_API IoError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Loads a binary PPM (P6, RGB) or binary PGM (P5, grayscale) image.
///
/// Supported features: '#' comments, any maxval in [1, 65535] (scaled to
/// 8-bit), CR/LF/space/tab separators. PGM samples are expanded to r=g=b.
/// Throws IoError on any failure.
PANOBEAUTY_API Image load_ppm(const std::filesystem::path& path);

/// Writes a binary PPM (P6) image with maxval 255. Alpha is dropped.
/// Throws IoError on failure.
PANOBEAUTY_API void save_ppm(const std::filesystem::path& path, const Image& image);

/// Dispatches on the lower-cased file extension: ".ppm" and ".pgm" are
/// supported. Throws IoError for unsupported extensions.
PANOBEAUTY_API Image load_image(const std::filesystem::path& path);

/// Writes ".ppm" (only supported extension so far). Throws IoError otherwise.
PANOBEAUTY_API void save_image(const std::filesystem::path& path, const Image& image);

}  // namespace panobeauty