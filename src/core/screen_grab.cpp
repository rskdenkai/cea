#include "screen_grab.h"

#include "dynamic_library.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <vector>

namespace cea {
namespace {

bool DetectWin9xGdi() {
  OSVERSIONINFOA info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
  const bool ok = ::GetVersionExA(&info) != FALSE;
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
  return ok && info.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS;
}

BITMAPINFO DibInfo(int width, int height, bool top_down) {
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = width;
  bi.bmiHeader.biHeight = top_down ? -height : height;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  return bi;
}

bool BgraToRgba(const unsigned char* bgra, int width, int height,
                RgbaImage* out) {
  if (!bgra || !out || width <= 0 || height <= 0) return false;
  *out = RgbaImage(static_cast<unsigned int>(width),
                   static_cast<unsigned int>(height));
  const std::size_t count = out->pixels.size();
  for (std::size_t i = 0; i < count; i += 4) {
    out->pixels[i + 0] = bgra[i + 2];
    out->pixels[i + 1] = bgra[i + 1];
    out->pixels[i + 2] = bgra[i + 0];
    out->pixels[i + 3] = 255;
  }
  return true;
}

}  // namespace

bool IsWin9xGdi() {
  static const bool value = DetectWin9xGdi();
  return value;
}

bool CreateGrabBitmap(HDC dc, int width, int height, HBITMAP* bitmap,
                      void** dib_bits) {
  if (!bitmap || !dib_bits || !dc || width <= 0 || height <= 0) return false;
  *bitmap = 0;
  *dib_bits = 0;
  if (!IsWin9xGdi()) {
    BITMAPINFO bi = DibInfo(width, height, true);
    *bitmap = ::CreateDIBSection(dc, &bi, DIB_RGB_COLORS, dib_bits, 0, 0);
    if (*bitmap && *dib_bits) return true;
    if (*bitmap) ::DeleteObject(*bitmap);
    *bitmap = 0;
  }
  *bitmap = ::CreateCompatibleBitmap(dc, width, height);
  return *bitmap != 0;
}

namespace {

unsigned int Channel16(unsigned short pixel, unsigned int mask) {
  unsigned int shift = 0;
  while (mask && !(mask & 1u)) { mask >>= 1; ++shift; }
  if (!mask) return 0;
  return ((pixel & (mask << shift)) >> shift) * 255u / mask;
}

}  // namespace

bool GrabBitmapToRgba(HDC dc, HBITMAP bitmap, const void* dib_bits, int width,
                      int height, RgbaImage* out) {
  if (!dc || !bitmap || !out || width <= 0 || height <= 0) return false;
  if (dib_bits)
    return BgraToRgba(static_cast<const unsigned char*>(dib_bits), width,
                      height, out);
  /*
   Win9x GDI refuses to convert the screen-depth DDB into a 32bpp DIB: it
   keeps the display's own bit count but still writes into the supplied buffer.
   Ask what it actually returns, then decode that depth with its real stride.
   Guessing 32bpp produced shifted rows and rainbow stripes on Win95/ME.
  */
  std::vector<unsigned char> info(
      sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD), 0);
  BITMAPINFO* bi = reinterpret_cast<BITMAPINFO*>(&info[0]);
  BITMAPINFOHEADER& header = bi->bmiHeader;
  header.biSize = sizeof(BITMAPINFOHEADER);
  header.biWidth = width;
  header.biHeight = height;  // bottom-up, Win9x rejects negative height
  header.biPlanes = 1;
  header.biBitCount = 0;     // query the depth and color masks
  header.biCompression = BI_RGB;
  // A NULL-bits query may return 0 scan lines even when it filled the header.
  ::GetDIBits(dc, bitmap, 0, static_cast<UINT>(height), 0, bi,
              DIB_RGB_COLORS);
  int bits = header.biBitCount;
  if (bits != 8 && bits != 16 && bits != 24 && bits != 32) {
    BITMAP bm;
    ZeroMemory(&bm, sizeof(bm));
    if (::GetObject(bitmap, sizeof(bm), &bm) != 0 && bm.bmBitsPixel)
      bits = bm.bmBitsPixel * bm.bmPlanes;
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) bits = 32;
    header.biCompression = BI_RGB;
  }
  const std::size_t stride = static_cast<std::size_t>(
      ((static_cast<long>(width) * bits + 31) / 32) * 4);
  std::vector<unsigned char> pixels(stride * static_cast<std::size_t>(height), 0);
  header.biWidth = width;
  header.biHeight = height;
  header.biBitCount = static_cast<WORD>(bits);
  header.biCompression = BI_RGB;
  header.biSizeImage = 0;
  const int lines = ::GetDIBits(dc, bitmap, 0, static_cast<UINT>(height),
                                &pixels[0], bi, DIB_RGB_COLORS);
  if (lines == 0) return false;
  unsigned int masks[3] = {0x7C00u, 0x03E0u, 0x001Fu};  // BI_RGB 16bpp is 5-5-5
  if (bits == 16 && header.biCompression == BI_BITFIELDS) {
    const DWORD* fields = reinterpret_cast<const DWORD*>(bi->bmiColors);
    masks[0] = fields[0]; masks[1] = fields[1]; masks[2] = fields[2];
  }
  *out = RgbaImage(static_cast<unsigned int>(width),
                   static_cast<unsigned int>(height));
  for (int y = 0; y < height; ++y) {
    const unsigned char* src =
        &pixels[static_cast<std::size_t>(height - 1 - y) * stride];
    unsigned char* dst =
        &out->pixels[static_cast<std::size_t>(y) * width * 4];
    for (int x = 0; x < width; ++x) {
      unsigned char* d = dst + static_cast<std::size_t>(x) * 4;
      const unsigned char* s = src + static_cast<std::size_t>(x) * (bits / 8);
      if (bits == 32) {
        d[0] = s[2]; d[1] = s[1]; d[2] = s[0];
      } else if (bits == 24) {
        d[0] = s[2]; d[1] = s[1]; d[2] = s[0];
      } else if (bits == 16) {
        const unsigned short px = static_cast<unsigned short>(s[0]) |
                                  (static_cast<unsigned short>(s[1]) << 8);
        d[0] = static_cast<unsigned char>(Channel16(px, masks[0]));
        d[1] = static_cast<unsigned char>(Channel16(px, masks[1]));
        d[2] = static_cast<unsigned char>(Channel16(px, masks[2]));
      } else {
        const RGBQUAD& color = bi->bmiColors[src[x]];
        d[0] = color.rgbRed; d[1] = color.rgbGreen; d[2] = color.rgbBlue;
      }
      d[3] = 255;
    }
  }
  return true;
}

bool GrabRectToRgba(HDC dc, int left, int top, int width, int height,
                    bool capture_blt, RgbaImage* out) {
  if (!dc || !out || width <= 0 || height <= 0) return false;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bitmap = 0;
  void* dib_bits = 0;
  if (!mem || !CreateGrabBitmap(dc, width, height, &bitmap, &dib_bits)) {
    if (bitmap) ::DeleteObject(bitmap);
    if (mem) ::DeleteDC(mem);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bitmap);
  BOOL blt = ::BitBlt(mem, 0, 0, width, height, dc, left, top,
                      SRCCOPY | (capture_blt ? CAPTUREBLT : 0));
  // CAPTUREBLT may be rejected by early drivers; fall back to a plain copy.
  if (!blt && capture_blt)
    blt = ::BitBlt(mem, 0, 0, width, height, dc, left, top, SRCCOPY);
  ::SelectObject(mem, old);
  bool ok = blt != FALSE &&
            GrabBitmapToRgba(mem, bitmap, dib_bits, width, height, out);
  ::DeleteObject(bitmap);
  ::DeleteDC(mem);
  return ok;
}

bool SyncComposition() {
  ::GdiFlush();
  typedef HRESULT(WINAPI* FnDwmFlush)();
  typedef HRESULT(WINAPI* FnDwmIsCompositionEnabled)(BOOL*);
  static DynamicLibrary dwmapi;
  static FnDwmFlush flush = 0;
  static FnDwmIsCompositionEnabled is_enabled = 0;
  static bool probed = false;
  if (!probed) {
    probed = true;
    if (dwmapi.Open("dwmapi.dll")) {
      flush = dwmapi.ProcAs<FnDwmFlush>("DwmFlush");
      is_enabled =
          dwmapi.ProcAs<FnDwmIsCompositionEnabled>("DwmIsCompositionEnabled");
    }
  }
  if (!flush || !is_enabled) return false;
  BOOL enabled = FALSE;
  if (FAILED(is_enabled(&enabled)) || !enabled) return false;
  // Win8+ always composites, and older systems have no DWM at all. Restricting
  // the wait keeps the timing of every other capture path unchanged.
  OSVERSIONINFOA info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
  const bool ok = ::GetVersionExA(&info) != FALSE;
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
  if (!ok || info.dwMajorVersion != 6 || info.dwMinorVersion > 1) return false;
  flush();
  return true;
}

}  // namespace cea
