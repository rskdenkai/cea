#ifndef CEA_CORE_IMAGE_BUFFER_H
#define CEA_CORE_IMAGE_BUFFER_H

#include <string>
#include <vector>

namespace cea {

// Platform-neutral RGBA8 buffer; no Win32 or third-party image dependency.
struct RgbaImage {
  unsigned int width;
  unsigned int height;
  std::vector<unsigned char> pixels;

  RgbaImage() : width(0), height(0) {}
  RgbaImage(unsigned int w, unsigned int h)
      : width(w), height(h), pixels(static_cast<std::size_t>(w) * h * 4, 0) {}

  bool Empty() const { return width == 0 || height == 0 || pixels.empty(); }

  unsigned char* At(unsigned int x, unsigned int y);
  const unsigned char* At(unsigned int x, unsigned int y) const;
};

bool LoadBmpRgba(const std::string& path, RgbaImage* out, std::string* error);

// Decode common formats through GDI+ when available, otherwise fall back to the hand-written BMP parser.
bool LoadImageFileRgba(const std::string& path, RgbaImage* out,
                       std::string* error);

}

#endif
