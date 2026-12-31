#include "png_writer.h"

#include "text_io.h"

#include <cstddef>
#include <vector>

namespace cea {
namespace {

typedef std::vector<unsigned char> Bytes;

void AppendBe32(Bytes* out, unsigned int value) {
  out->push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
  out->push_back(static_cast<unsigned char>(value & 0xFF));
}

struct CrcTable {
  unsigned int t[256];
  CrcTable() {
    for (unsigned int n = 0; n < 256; ++n) {
      unsigned int c = n;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      t[n] = c;
    }
  }
};

const CrcTable& Table() {
  static CrcTable table;
  return table;
}

unsigned int Crc32(const Bytes& data, std::size_t begin, std::size_t length) {
  unsigned int c = 0xFFFFFFFFu;
  const CrcTable& table = Table();
  for (std::size_t i = 0; i < length; ++i) {
    c = table.t[(c ^ data[begin + i]) & 0xFF] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

void AppendChunk(Bytes* png, const char type[4], const Bytes& data) {
  AppendBe32(png, static_cast<unsigned int>(data.size()));
  const std::size_t type_begin = png->size();
  for (int i = 0; i < 4; ++i) png->push_back(static_cast<unsigned char>(type[i]));
  png->insert(png->end(), data.begin(), data.end());
  AppendBe32(png, Crc32(*png, type_begin, 4 + data.size()));
}

unsigned int Adler32(const Bytes& data) {
  unsigned int a = 1;
  unsigned int b = 0;
  for (std::size_t i = 0; i < data.size(); ++i) {
    a = (a + data[i]) % 65521;
    b = (b + a) % 65521;
  }
  return (b << 16) | a;
}

// 0x78 0x01: deflate, 32K window, no dictionary.
Bytes MakeZlibStream(const Bytes& raw) {
  Bytes z;
  z.push_back(0x78);
  z.push_back(0x01);
  const std::size_t kMaxBlock = 65535;
  std::size_t cursor = 0;
  do {
    const std::size_t remaining = raw.size() - cursor;
    const std::size_t block = remaining > kMaxBlock ? kMaxBlock : remaining;
    const bool final = (cursor + block >= raw.size());
    z.push_back(final ? 0x01 : 0x00);
    z.push_back(static_cast<unsigned char>(block & 0xFF));
    z.push_back(static_cast<unsigned char>((block >> 8) & 0xFF));
    const unsigned int nlen = static_cast<unsigned int>(~static_cast<unsigned int>(block)) & 0xFFFF;
    z.push_back(static_cast<unsigned char>(nlen & 0xFF));
    z.push_back(static_cast<unsigned char>((nlen >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + cursor, raw.begin() + cursor + block);
    cursor += block;
    if (block == 0) break;
  } while (cursor < raw.size());
  AppendBe32(&z, Adler32(raw));
  return z;
}

}

bool WritePngRgba(const std::string& path, const RgbaImage& image, std::string* error) {
  if (image.Empty() || image.pixels.size() < static_cast<std::size_t>(image.width) * image.height * 4) {
    if (error) *error = "empty or invalid image";
    return false;
  }

  Bytes raw;
  const std::size_t row_bytes = static_cast<std::size_t>(image.width) * 4;
  raw.reserve((row_bytes + 1) * image.height);
  for (unsigned int y = 0; y < image.height; ++y) {
    raw.push_back(0);
    const std::size_t begin = static_cast<std::size_t>(y) * row_bytes;
    raw.insert(raw.end(), image.pixels.begin() + begin,
               image.pixels.begin() + begin + row_bytes);
  }

  Bytes png;
  const unsigned char signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  png.insert(png.end(), signature, signature + 8);

  Bytes ihdr;
  AppendBe32(&ihdr, image.width);
  AppendBe32(&ihdr, image.height);
  ihdr.push_back(8);
  ihdr.push_back(6);
  ihdr.push_back(0);
  ihdr.push_back(0);
  ihdr.push_back(0);
  AppendChunk(&png, "IHDR", ihdr);
  AppendChunk(&png, "IDAT", MakeZlibStream(raw));
  AppendChunk(&png, "IEND", Bytes());

  return WriteBinaryFile(path, png, error);
}

}
