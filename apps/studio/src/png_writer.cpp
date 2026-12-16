#include "panobeauty/studio/png_writer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <vector>

namespace panobeauty::studio {
namespace {

std::uint32_t crc32_update(std::uint32_t crc, const std::uint8_t* data, std::size_t size) {
  for (std::size_t i = 0; i < size; ++i) {
    crc ^= static_cast<std::uint32_t>(data[i]);
    for (int bit = 0; bit < 8; ++bit) {
      crc = ((crc & 1u) != 0u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
  }
  return crc;
}

std::uint32_t adler32_compute(const std::uint8_t* data, std::size_t size) {
  constexpr std::uint32_t kMod = 65521u;
  std::uint32_t a = 1u;
  std::uint32_t b = 0u;
  for (std::size_t i = 0; i < size; ++i) {
    a = (a + static_cast<std::uint32_t>(data[i])) % kMod;
    b = (b + a) % kMod;
  }
  return (b << 16) | a;
}

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFFu));
  out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFFu));
  out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
  out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
}

void append_chunk(std::vector<std::uint8_t>& out, const char type[4],
                  const std::vector<std::uint8_t>& data) {
  append_be32(out, static_cast<std::uint32_t>(data.size()));
  const std::size_t type_begin = out.size();
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(type[i]));
  }
  out.insert(out.end(), data.begin(), data.end());
  std::uint32_t crc = 0xFFFFFFFFu;
  crc = crc32_update(crc, out.data() + type_begin, 4u + data.size());
  crc ^= 0xFFFFFFFFu;
  append_be32(out, crc);
}

}  // namespace

bool save_png(const std::string& path, const Image& image) {
  if (image.empty()) {
    return false;
  }

  // Raw PNG scanlines: one filter byte (0 = None) followed by RGBA pixels.
  std::vector<std::uint8_t> raw;
  const std::size_t row_bytes = static_cast<std::size_t>(image.width()) * 4u;
  raw.reserve(static_cast<std::size_t>(image.height()) * (row_bytes + 1u));
  for (int y = 0; y < image.height(); ++y) {
    raw.push_back(0u);
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(image.row(y));
    raw.insert(raw.end(), bytes, bytes + row_bytes);
  }

  // zlib stream using stored (uncompressed) DEFLATE blocks.
  std::vector<std::uint8_t> zstream;
  zstream.reserve(raw.size() + raw.size() / 65535u * 5u + 16u);
  zstream.push_back(0x78u);
  zstream.push_back(0x01u);
  std::size_t offset = 0;
  while (offset < raw.size()) {
    const std::size_t chunk = std::min<std::size_t>(65535u, raw.size() - offset);
    const bool final_block = (offset + chunk == raw.size());
    zstream.push_back(final_block ? 0x01u : 0x00u);
    const std::uint32_t len = static_cast<std::uint32_t>(chunk);
    const std::uint32_t nlen = ~len;
    zstream.push_back(static_cast<std::uint8_t>(len & 0xFFu));
    zstream.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFFu));
    zstream.push_back(static_cast<std::uint8_t>(nlen & 0xFFu));
    zstream.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFFu));
    zstream.insert(zstream.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
                   raw.begin() + static_cast<std::ptrdiff_t>(offset + chunk));
    offset += chunk;
  }
  append_be32(zstream, adler32_compute(raw.data(), raw.size()));

  std::vector<std::uint8_t> png;
  const std::uint8_t signature[8] = {0x89u, 0x50u, 0x4Eu, 0x47u,
                                     0x0Du, 0x0Au, 0x1Au, 0x0Au};
  png.insert(png.end(), signature, signature + 8);

  std::vector<std::uint8_t> ihdr;
  append_be32(ihdr, static_cast<std::uint32_t>(image.width()));
  append_be32(ihdr, static_cast<std::uint32_t>(image.height()));
  ihdr.push_back(8u);  // bit depth
  ihdr.push_back(6u);  // colour type: RGBA
  ihdr.push_back(0u);  // compression method: DEFLATE
  ihdr.push_back(0u);  // filter method: adaptive
  ihdr.push_back(0u);  // interlace: none
  append_chunk(png, "IHDR", ihdr);
  append_chunk(png, "IDAT", zstream);
  append_chunk(png, "IEND", std::vector<std::uint8_t>{});

  std::ofstream out(path, std::ios::binary);
  if (!out) {
    return false;
  }
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  return static_cast<bool>(out);
}

}  // namespace panobeauty::studio