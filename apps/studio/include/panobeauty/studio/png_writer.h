#pragma once

#include "panobeauty/image/image.h"

#include <string>

namespace panobeauty::studio {

/// Writes an RGBA8 image as a standard 8-bit RGBA PNG (uncompressed DEFLATE
/// blocks, no external dependencies). Returns false on I/O failure.
bool save_png(const std::string& path, const Image& image);

}  // namespace panobeauty::studio