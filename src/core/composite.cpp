#include "composite.h"

#include "ui_keys.h"

namespace cea {
namespace {

int ClampByte(int value) {
  if (value < 0) return 0;
  if (value > 255) return 255;
  return value;
}

}

Status DifferentiateAlpha(const RgbaImage& white, const RgbaImage& black,
                          RgbaImage* out) {
  if (out == 0) return Status::Error(keys::kLogErrorGeneric);
  if (white.Empty() || black.Empty()) {
    return Status::Error(keys::kLogErrorImageLoad);
  }
  if (white.width != black.width || white.height != black.height) {
    return Status::Error(keys::kLogErrorImageSizeMismatch);
  }

  RgbaImage result(white.width, white.height);
  const std::size_t count = result.pixels.size();
  for (std::size_t i = 0; i < count; i += 4) {
    const int white_sum = white.pixels[i] + white.pixels[i + 1] + white.pixels[i + 2];
    const int black_sum = black.pixels[i] + black.pixels[i + 1] + black.pixels[i + 2];
    const int alpha = ClampByte((765 - white_sum + black_sum) / 3);

    result.pixels[i + 3] = static_cast<unsigned char>(alpha);
    if (alpha == 0) {
      result.pixels[i] = 0;
      result.pixels[i + 1] = 0;
      result.pixels[i + 2] = 0;
      continue;
    }
    result.pixels[i]     = static_cast<unsigned char>(ClampByte(255 * black.pixels[i]     / alpha));
    result.pixels[i + 1] = static_cast<unsigned char>(ClampByte(255 * black.pixels[i + 1] / alpha));
    result.pixels[i + 2] = static_cast<unsigned char>(ClampByte(255 * black.pixels[i + 2] / alpha));
  }
  *out = result;
  return Status::Ok();
}

RgbaImage CropToOpaqueBounds(const RgbaImage& image) {
  if (image.Empty()) return RgbaImage();
  unsigned int left = image.width;
  unsigned int right = 0;
  unsigned int top = image.height;
  unsigned int bottom = 0;
  bool any = false;

  for (unsigned int y = 0; y < image.height; ++y) {
    for (unsigned int x = 0; x < image.width; ++x) {
      const unsigned char* p = image.At(x, y);
      if (p == 0 || p[3] == 0) continue;
      any = true;
      if (x < left) left = x;
      if (x > right) right = x;
      if (y < top) top = y;
      if (y > bottom) bottom = y;
    }
  }
  if (!any) return RgbaImage();

  const unsigned int w = right - left + 1;
  const unsigned int h = bottom - top + 1;
  RgbaImage cropped(w, h);
  for (unsigned int y = 0; y < h; ++y) {
    for (unsigned int x = 0; x < w; ++x) {
      const unsigned char* src = image.At(left + x, top + y);
      unsigned char* dst = cropped.At(x, y);
      for (int c = 0; c < 4; ++c) dst[c] = src[c];
    }
  }
  return cropped;
}

RgbaImage PadToEven(const RgbaImage& image) {
  if (image.Empty()) return RgbaImage();
  const unsigned int w = image.width + (image.width % 2);
  const unsigned int h = image.height + (image.height % 2);
  if (w == image.width && h == image.height) return image;

  RgbaImage padded(w, h);
  for (unsigned int y = 0; y < image.height; ++y) {
    for (unsigned int x = 0; x < image.width; ++x) {
      const unsigned char* src = image.At(x, y);
      unsigned char* dst = padded.At(x, y);
      for (int c = 0; c < 4; ++c) dst[c] = src[c];
    }
  }
  return padded;
}

}
