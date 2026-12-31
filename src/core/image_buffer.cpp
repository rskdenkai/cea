#include "image_buffer.h"

#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>

namespace cea {
namespace {

unsigned int ReadLe32(const std::vector<unsigned char>& b, std::size_t p) {
  return static_cast<unsigned int>(b[p]) |
         (static_cast<unsigned int>(b[p + 1]) << 8) |
         (static_cast<unsigned int>(b[p + 2]) << 16) |
         (static_cast<unsigned int>(b[p + 3]) << 24);
}

unsigned int ReadLe16(const std::vector<unsigned char>& b, std::size_t p) {
  return static_cast<unsigned int>(b[p]) |
         (static_cast<unsigned int>(b[p + 1]) << 8);
}

int ReadLe32Signed(const std::vector<unsigned char>& b, std::size_t p) {
  return static_cast<int>(ReadLe32(b, p));
}

}

unsigned char* RgbaImage::At(unsigned int x, unsigned int y) {
  if (x >= width || y >= height) return 0;
  const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4;
  return offset + 4 <= pixels.size() ? &pixels[offset] : 0;
}

const unsigned char* RgbaImage::At(unsigned int x, unsigned int y) const {
  if (x >= width || y >= height) return 0;
  const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4;
  return offset + 4 <= pixels.size() ? &pixels[offset] : 0;
}

bool LoadBmpRgba(const std::string& path, RgbaImage* out, std::string* error) {
  std::vector<unsigned char> b;
  if (!ReadBinaryFile(path, &b, error)) {
    if (error) *error = path;
    return false;
  }
  if (b.size() < 54 || b[0] != 'B' || b[1] != 'M') {
    if (error) *error = "not a BMP: " + path;
    return false;
  }
  const unsigned int pixel_offset = ReadLe32(b, 10);
  const unsigned int header_size = ReadLe32(b, 14);
  if (header_size < 40) {
    if (error) *error = "unsupported BMP DIB header";
    return false;
  }
  const int raw_width = ReadLe32Signed(b, 18);
  const int raw_height = ReadLe32Signed(b, 22);
  const unsigned int planes = ReadLe16(b, 26);
  const unsigned int bpp = ReadLe16(b, 28);
  const unsigned int compression = ReadLe32(b, 30);
  if (raw_width <= 0 || raw_height == 0 || planes != 1 ||
      (bpp != 24 && bpp != 32) || compression != 0) {
    if (error) *error = "unsupported BMP format (need 24/32bpp BI_RGB)";
    return false;
  }
  const bool top_down = raw_height < 0;
  const unsigned int w = static_cast<unsigned int>(raw_width);
  const unsigned int h = static_cast<unsigned int>(top_down ? -raw_height : raw_height);
  const std::size_t src_bytes_per_pixel = bpp / 8;
  const std::size_t src_stride = ((static_cast<std::size_t>(w) * src_bytes_per_pixel + 3) / 4) * 4;
  if (pixel_offset > b.size() || src_stride * h > b.size() - pixel_offset) {
    if (error) *error = "truncated BMP pixel data";
    return false;
  }

  RgbaImage image(w, h);
  for (unsigned int y = 0; y < h; ++y) {
    const unsigned int src_y = top_down ? y : (h - 1 - y);
    const std::size_t row = static_cast<std::size_t>(pixel_offset) +
                            static_cast<std::size_t>(src_y) * src_stride;
    for (unsigned int x = 0; x < w; ++x) {
      const std::size_t p = row + static_cast<std::size_t>(x) * src_bytes_per_pixel;
      unsigned char* dst = image.At(x, y);
      dst[0] = b[p + 2];
      dst[1] = b[p + 1];
      dst[2] = b[p];
      dst[3] = 255;
    }
  }
  *out = image;
  return true;
}

// gdiplus.dll is loaded dynamically (XP+, optional on Win2000); fall back to the BMP parser and keep no static import.
namespace {

struct GdiplusStartupInputFlat {
  unsigned int GdiplusVersion;
  void* DebugEventCallback;
  int SuppressBackgroundThread;
  int SuppressExternalCodecs;
};

struct GpRectFlat {
  int X, Y, Width, Height;
};

struct BitmapDataFlat {
  unsigned int Width, Height;
  int Stride;
  int PixelFormat;
  void* Scan0;
  UINT_PTR Reserved;
};

typedef int(WINAPI* FnGdiplusStartup)(ULONG_PTR*,
                                      const GdiplusStartupInputFlat*, void*);
typedef void(WINAPI* FnGdiplusShutdown)(ULONG_PTR);
typedef int(WINAPI* FnGdipLoadImageFromFile)(const wchar_t*, void**);
typedef int(WINAPI* FnGdipDisposeImage)(void*);
typedef int(WINAPI* FnGdipGetImageWidth)(void*, unsigned int*);
typedef int(WINAPI* FnGdipGetImageHeight)(void*, unsigned int*);
typedef int(WINAPI* FnGdipBitmapLockBits)(void*, const GpRectFlat*,
                                          unsigned int, int, BitmapDataFlat*);
typedef int(WINAPI* FnGdipBitmapUnlockBits)(void*, BitmapDataFlat*);

const int kPixelFormat32bppARGB = 0x26200A;

bool DecodeWithGdiPlus(const std::string& path, RgbaImage* out) {
  HMODULE dll = ::LoadLibraryW(L"gdiplus.dll");
  if (!dll) return false;
  bool ok = false;
  FnGdiplusStartup startup =
      reinterpret_cast<FnGdiplusStartup>(::GetProcAddress(dll, "GdiplusStartup"));
  FnGdiplusShutdown shutdown =
      reinterpret_cast<FnGdiplusShutdown>(::GetProcAddress(dll, "GdiplusShutdown"));
  FnGdipLoadImageFromFile load = reinterpret_cast<FnGdipLoadImageFromFile>(
      ::GetProcAddress(dll, "GdipLoadImageFromFile"));
  FnGdipDisposeImage dispose = reinterpret_cast<FnGdipDisposeImage>(
      ::GetProcAddress(dll, "GdipDisposeImage"));
  FnGdipGetImageWidth get_width = reinterpret_cast<FnGdipGetImageWidth>(
      ::GetProcAddress(dll, "GdipGetImageWidth"));
  FnGdipGetImageHeight get_height = reinterpret_cast<FnGdipGetImageHeight>(
      ::GetProcAddress(dll, "GdipGetImageHeight"));
  FnGdipBitmapLockBits lock = reinterpret_cast<FnGdipBitmapLockBits>(
      ::GetProcAddress(dll, "GdipBitmapLockBits"));
  FnGdipBitmapUnlockBits unlock = reinterpret_cast<FnGdipBitmapUnlockBits>(
      ::GetProcAddress(dll, "GdipBitmapUnlockBits"));
  if (startup && shutdown && load && dispose && get_width && get_height &&
      lock && unlock) {
    GdiplusStartupInputFlat input;
    ZeroMemory(&input, sizeof(input));
    input.GdiplusVersion = 1;
    ULONG_PTR token = 0;
    if (startup(&token, &input, 0) == 0) {
      const std::wstring wide = Utf8ToWide(path);
      void* image = 0;
      if (load(wide.c_str(), &image) == 0 && image) {
        unsigned int w = 0, h = 0;
        if (get_width(image, &w) == 0 && get_height(image, &h) == 0 &&
            w > 0 && h > 0) {
          GpRectFlat rect;
          rect.X = 0; rect.Y = 0;
          rect.Width = static_cast<int>(w); rect.Height = static_cast<int>(h);
          BitmapDataFlat data;
          ZeroMemory(&data, sizeof(data));
          if (lock(image, &rect, 1, kPixelFormat32bppARGB, &data) == 0 &&
              data.Scan0) {
            RgbaImage decoded(w, h);
            const unsigned char* base =
                reinterpret_cast<const unsigned char*>(data.Scan0);
            for (unsigned int y = 0; y < h; ++y) {
              const unsigned char* row =
                  base + static_cast<std::ptrdiff_t>(y) * data.Stride;
              for (unsigned int x = 0; x < w; ++x) {
                const unsigned char* p = row + static_cast<std::size_t>(x) * 4;
                unsigned char* dst = decoded.At(x, y);
                dst[0] = p[2];
                dst[1] = p[1];
                dst[2] = p[0];
                dst[3] = p[3];
              }
            }
            *out = decoded;
            ok = true;
            unlock(image, &data);
          }
        }
        dispose(image);
      }
      shutdown(token);
    }
  }
  ::FreeLibrary(dll);
  return ok;
}

}

bool LoadImageFileRgba(const std::string& path, RgbaImage* out,
                       std::string* error) {
  if (DecodeWithGdiPlus(path, out)) return true;
  return LoadBmpRgba(path, out, error);
}

}
