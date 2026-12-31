#include "window_capture_win.h"

#include "capture_naming.h"
#include "composite.h"
#include "dynamic_library.h"
#include "image_buffer.h"
#include "png_writer.h"
#include "text_io.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winuser.h>
#include <shlobj.h>

#include <cstddef>
#include <cwchar>
#include <string>
#include <vector>

namespace cea {
namespace {

const unsigned int kPwRenderFullContent = 0x00000002;
const unsigned int kDwmwaExtendedFrameBounds = 9;
const DWORD kCaptureBlt = 0x40000000;
const wchar_t kBackdropClass[] = L"CEA_CaptureBackdrop_W";
const wchar_t kFocusClass[] = L"CEA_CaptureFocus_W";

typedef BOOL(WINAPI* FnPrintWindow)(HWND, HDC, UINT);
typedef HRESULT(WINAPI* FnDwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);
typedef unsigned int(WINAPI* FnGetDpiForWindow)(HWND);

COLORREF g_backdrop_color = RGB(255, 255, 255);

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

bool GetWindowBounds(HWND hwnd, RECT* rect) {
  DynamicLibrary dwmapi;
  if (dwmapi.Open("dwmapi.dll")) {
    FnDwmGetWindowAttribute fn =
        dwmapi.ProcAs<FnDwmGetWindowAttribute>("DwmGetWindowAttribute");
    if (fn && SUCCEEDED(fn(hwnd, kDwmwaExtendedFrameBounds, rect,
                           static_cast<DWORD>(sizeof(RECT))))) {
      return true;
    }
  }
  return ::GetWindowRect(hwnd, rect) != FALSE;
}

unsigned int WindowDpi(HWND hwnd) {
  DynamicLibrary user32;
  if (user32.Open("user32.dll")) {
    FnGetDpiForWindow fn = user32.ProcAs<FnGetDpiForWindow>("GetDpiForWindow");
    if (fn) {
      const unsigned int dpi = fn(hwnd);
      if (dpi >= 96) return dpi;
    }
  }
  HDC dc = ::GetDC(0);
  unsigned int dpi = 96;
  if (dc) {
    dpi = static_cast<unsigned int>(::GetDeviceCaps(dc, LOGPIXELSX));
    ::ReleaseDC(0, dc);
  }
  return dpi < 96 ? 96 : dpi;
}

// An explicit 32bpp top-down DIB section avoids depth conversion that yields black frames on Win2000 16/24bpp drivers.
BITMAPINFO MakeDibInfo(int width, int height) {
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = width;
  bi.bmiHeader.biHeight = -height;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  return bi;
}

bool DibBitsToRgba(const void* bits, int width, int height, RgbaImage* out) {
  if (!bits || !out) return false;
  const unsigned char* bgra = static_cast<const unsigned char*>(bits);
  *out = RgbaImage(static_cast<unsigned int>(width),
                   static_cast<unsigned int>(height));
  for (std::size_t i = 0; i < out->pixels.size(); i += 4) {
    out->pixels[i] = bgra[i + 2];
    out->pixels[i + 1] = bgra[i + 1];
    out->pixels[i + 2] = bgra[i];
    out->pixels[i + 3] = 255;
  }
  return true;
}

bool BitmapToRgba(HDC mem, HBITMAP bitmap, int width, int height,
                  RgbaImage* out) {
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = width;
  bi.bmiHeader.biHeight = -height;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  std::vector<unsigned char> bgra(
      static_cast<std::size_t>(width) * height * 4, 0);
  const int lines = ::GetDIBits(mem, bitmap, 0, static_cast<UINT>(height),
                                &bgra[0], &bi, DIB_RGB_COLORS);
  if (lines == 0) return false;
  *out = RgbaImage(static_cast<unsigned int>(width),
                   static_cast<unsigned int>(height));
  for (std::size_t i = 0; i < out->pixels.size(); i += 4) {
    out->pixels[i] = bgra[i + 2];
    out->pixels[i + 1] = bgra[i + 1];
    out->pixels[i + 2] = bgra[i];
    out->pixels[i + 3] = 255;
  }
  return true;
}

bool GrabScreenRect(int x, int y, int width, int height, RgbaImage* out) {
  if (width <= 0 || height <= 0) return false;
  HDC screen = ::CreateDCW(L"DISPLAY", 0, 0, 0);
  if (!screen) return false;
  HDC mem = ::CreateCompatibleDC(screen);
  BITMAPINFO bi = MakeDibInfo(width, height);
  void* bits = 0;
  HBITMAP bitmap = mem
      ? ::CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, 0, 0) : 0;
  if (!mem || !bitmap || !bits) {
    if (mem) ::DeleteDC(mem);
    if (bitmap) ::DeleteObject(bitmap);
    ::DeleteDC(screen);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bitmap);
  BOOL ok = ::BitBlt(mem, 0, 0, width, height, screen, x, y,
                     kCaptureBlt | SRCCOPY) != FALSE;
  // CAPTUREBLT may fail on early drivers; retry with SRCCOPY.
  if (!ok) ok = ::BitBlt(mem, 0, 0, width, height, screen, x, y, SRCCOPY);
  const bool copied = ok && DibBitsToRgba(bits, width, height, out);
  ::SelectObject(mem, old);
  ::DeleteObject(bitmap);
  ::DeleteDC(mem);
  ::DeleteDC(screen);
  return copied;
}

void DrawMouseCursor(HDC dc, int origin_x, int origin_y) {
  CURSORINFO info;
  ZeroMemory(&info, sizeof(info));
  info.cbSize = sizeof(info);
  if (!::GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING)) return;
  ::DrawIcon(dc, info.ptScreenPos.x - origin_x,
             info.ptScreenPos.y - origin_y, info.hCursor);
}

void DrawMouseCursor(RgbaImage* image, int origin_x, int origin_y) {
  CURSORINFO info;
  ZeroMemory(&info, sizeof(info));
  info.cbSize = sizeof(info);
  if (!::GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING)) return;
  HDC screen = ::GetDC(0);
  HDC mem = ::CreateCompatibleDC(screen);
  HBITMAP bitmap = ::CreateCompatibleBitmap(screen, image->width,
                                            image->height);
  ::ReleaseDC(0, screen);
  if (!mem || !bitmap) {
    if (mem) ::DeleteDC(mem);
    if (bitmap) ::DeleteObject(bitmap);
    return;
  }
  HGDIOBJ old = ::SelectObject(mem, bitmap);
  ::DrawIcon(mem, info.ptScreenPos.x - origin_x,
             info.ptScreenPos.y - origin_y, info.hCursor);
  RgbaImage pointer;
  const bool ok = BitmapToRgba(mem, bitmap, static_cast<int>(image->width),
                               static_cast<int>(image->height), &pointer);
  ::SelectObject(mem, old);
  ::DeleteObject(bitmap);
  ::DeleteDC(mem);
  if (!ok) return;
  for (std::size_t i = 0; i < image->pixels.size(); i += 4) {
    if (pointer.pixels[i] == 0 && pointer.pixels[i + 1] == 0 &&
        pointer.pixels[i + 2] == 0) continue;
    for (int c = 0; c < 3; ++c) image->pixels[i + c] = pointer.pixels[i + c];
    image->pixels[i + 3] = 255;
  }
}

bool RenderWindow(HWND hwnd, HDC dc, std::string* diagnostic) {
  DynamicLibrary user32;
  if (user32.Open("user32.dll")) {
    FnPrintWindow fn = user32.ProcAs<FnPrintWindow>("PrintWindow");
    if (fn) {
      if (fn(hwnd, dc, kPwRenderFullContent)) return true;
      if (fn(hwnd, dc, 0)) return true;
    }
  }
  Note(diagnostic, "PrintWindow unavailable, falling back to GetWindowDC");
  HDC window_dc = ::GetWindowDC(hwnd);
  if (!window_dc) return false;
  RECT bounds = {0, 0, 0, 0};
  GetWindowBounds(hwnd, &bounds);
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  const bool ok = ::BitBlt(dc, 0, 0, width, height, window_dc, 0, 0,
                           SRCCOPY) != FALSE;
  ::ReleaseDC(hwnd, window_dc);
  return ok;
}

bool GrabWindow(HWND hwnd, int width, int height, int origin_x, int origin_y,
                bool pointer, RgbaImage* out, std::string* diagnostic) {
  if (width <= 0 || height <= 0) return false;
  HDC screen = ::GetDC(0);
  if (!screen) return false;
  HDC mem = ::CreateCompatibleDC(screen);
  BITMAPINFO bi = MakeDibInfo(width, height);
  void* bits = 0;
  HBITMAP bitmap = mem
      ? ::CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, 0, 0) : 0;
  ::ReleaseDC(0, screen);
  if (!mem || !bitmap || !bits) {
    if (mem) ::DeleteDC(mem);
    if (bitmap) ::DeleteObject(bitmap);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bitmap);
  HBRUSH clear = ::CreateSolidBrush(RGB(0, 0, 0));
  RECT area = {0, 0, width, height};
  ::FillRect(mem, &area, clear);
  ::DeleteObject(clear);

  const bool ok = RenderWindow(hwnd, mem, diagnostic);
  if (ok && pointer) DrawMouseCursor(mem, origin_x, origin_y);
  ::SelectObject(mem, old);
  if (!ok) {
    ::DeleteObject(bitmap);
    ::DeleteDC(mem);
    return false;
  }
  const bool copied = DibBitsToRgba(bits, width, height, out);
  ::DeleteObject(bitmap);
  ::DeleteDC(mem);
  return copied;
}

LRESULT CALLBACK BackdropProc(HWND hwnd, UINT message, WPARAM wparam,
                              LPARAM lparam) {
  if (message == WM_PAINT || message == WM_ERASEBKGND) {
    HDC dc = 0;
    PAINTSTRUCT ps;
    ZeroMemory(&ps, sizeof(ps));
    if (message == WM_PAINT) dc = ::BeginPaint(hwnd, &ps);
    else dc = reinterpret_cast<HDC>(wparam);
    if (dc) {
      RECT client = {0, 0, 0, 0};
      ::GetClientRect(hwnd, &client);
      HBRUSH brush = ::CreateSolidBrush(g_backdrop_color);
      ::FillRect(dc, &client, brush);
      ::DeleteObject(brush);
      if (message == WM_PAINT) ::EndPaint(hwnd, &ps);
    }
    return 1;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

LRESULT CALLBACK FocusProc(HWND hwnd, UINT message, WPARAM wparam,
                           LPARAM lparam) {
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

bool RegisterWindowClass(const wchar_t* name, WNDPROC proc, ATOM* atom) {
  WNDCLASSEXW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = proc;
  wc.hInstance = ::GetModuleHandleW(0);
  wc.lpszClassName = name;
  wc.hCursor = ::LoadCursorW(0, IDC_ARROW);
  *atom = ::RegisterClassExW(&wc);
  return *atom != 0;
}

void BringToFront(HWND hwnd) {
  const DWORD target_thread = ::GetWindowThreadProcessId(hwnd, 0);
  const HWND foreground = ::GetForegroundWindow();
  const DWORD foreground_thread = ::GetWindowThreadProcessId(foreground, 0);
  BOOL attached = FALSE;
  if (foreground_thread && foreground_thread != target_thread &&
      ::GetCurrentThreadId() != foreground_thread) {
    attached = ::AttachThreadInput(::GetCurrentThreadId(), foreground_thread,
                                   TRUE);
  }
  if (::IsIconic(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
  ::BringWindowToTop(hwnd);
  ::SetForegroundWindow(hwnd);
  if (attached) {
    ::AttachThreadInput(::GetCurrentThreadId(), foreground_thread, FALSE);
  }
}

void RefreshBackdrop(HWND backdrop) {
  ::InvalidateRect(backdrop, 0, FALSE);
  ::UpdateWindow(backdrop);
  ::Sleep(40);
}

// The topmost shell taskbar stays above the backdrop and would be baked into screen-space grabs; erase its rectangle from every result.
// Shell_SecondaryTrayWnd is the Win8+ taskbar on extra monitors.
struct TaskbarEraseContext {
  const RECT* area;
  RgbaImage* image;
};

void EraseRectFromImage(const RECT& area, const RECT& rect, RgbaImage* image) {
  if (!image || image->Empty() || rect.right <= rect.left ||
      rect.bottom <= rect.top) return;
  const int ax0 = rect.left > area.left ? rect.left : area.left;
  const int ay0 = rect.top > area.top ? rect.top : area.top;
  const int ax1 = rect.right < area.right ? rect.right : area.right;
  const int ay1 = rect.bottom < area.bottom ? rect.bottom : area.bottom;
  const int x0 = ax0 - area.left, y0 = ay0 - area.top;
  const int x1 = ax1 - area.left, y1 = ay1 - area.top;
  if (x1 <= x0 || y1 <= y0) return;
  for (int y = y0; y < y1; ++y) {
    if (y < 0 || y >= static_cast<int>(image->height)) continue;
    for (int x = x0; x < x1; ++x) {
      if (x < 0 || x >= static_cast<int>(image->width)) continue;
      unsigned char* px = image->At(static_cast<unsigned int>(x),
                                   static_cast<unsigned int>(y));
      px[0] = px[1] = px[2] = px[3] = 0;
    }
  }
}

BOOL CALLBACK EraseTaskbarEnum(HWND hwnd, LPARAM param) {
  wchar_t cls[64] = {0};
  if (::GetClassNameW(hwnd, cls, 64) == 0) return TRUE;
  if (std::wcscmp(cls, L"Shell_TrayWnd") != 0 &&
      std::wcscmp(cls, L"Shell_SecondaryTrayWnd") != 0) return TRUE;
  if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return TRUE;
  RECT r = {0, 0, 0, 0};
  if (!::GetWindowRect(hwnd, &r)) return TRUE;
  TaskbarEraseContext* ctx = reinterpret_cast<TaskbarEraseContext*>(param);
  EraseRectFromImage(*ctx->area, r, ctx->image);
  return TRUE;
}

void EraseTaskbarPixels(const RECT& area, RgbaImage* image) {
  if (!image || image->Empty()) return;
  TaskbarEraseContext ctx = {&area, image};
  ::EnumWindows(EraseTaskbarEnum, reinterpret_cast<LPARAM>(&ctx));
}

bool CaptureTransparent(HWND backdrop, const RECT& region,
                        RgbaImage* out, std::string* diagnostic) {
  const int width = region.right - region.left;
  const int height = region.bottom - region.top;
  g_backdrop_color = RGB(255, 255, 255);
  RefreshBackdrop(backdrop);
  RgbaImage white;
  if (!GrabScreenRect(region.left, region.top, width, height, &white)) {
    Note(diagnostic, "white backdrop screen grab failed");
    return false;
  }
  g_backdrop_color = RGB(0, 0, 0);
  RefreshBackdrop(backdrop);
  RgbaImage black;
  if (!GrabScreenRect(region.left, region.top, width, height, &black)) {
    Note(diagnostic, "black backdrop screen grab failed");
    return false;
  }
  const bool ok = DifferentiateAlpha(white, black, out).ok;
  if (ok) EraseTaskbarPixels(region, out);
  return ok;
}

double OpaqueRatio(const RgbaImage& image) {
  if (image.Empty()) return 0.0;
  unsigned int opaque = 0;
  for (std::size_t i = 3; i < image.pixels.size(); i += 4) {
    if (image.pixels[i] >= 250) ++opaque;
  }
  return static_cast<double>(opaque) / (image.pixels.size() / 4);
}

// A same-process / owned dialog can defeat dual-backdrop matting; grab the region straight from the screen onto a transparent canvas first.
// PrintWindow is a worse fallback here (dialogs often render only the frame through WM_PRINT). Keep this order.
bool GrabTargetRegion(HWND backdrop, HWND focus_stealer,
                      const RECT& region, const RECT& bounds,
                      RgbaImage* out, std::string* diagnostic) {
  const int rw = region.right - region.left;
  const int rh = region.bottom - region.top;
  const int w = bounds.right - bounds.left;
  const int h = bounds.bottom - bounds.top;
  if (rw <= 0 || rh <= 0 || w <= 0 || h <= 0) return false;
  if (focus_stealer) ::ShowWindow(focus_stealer, SW_HIDE);
  if (backdrop) ::ShowWindow(backdrop, SW_HIDE);
  ::GdiFlush();
  ::Sleep(60);
  RgbaImage shot;
  if (!GrabScreenRect(bounds.left, bounds.top, w, h, &shot)) {
    Note(diagnostic, "direct screen grab failed");
    return false;
  }
  *out = RgbaImage(static_cast<unsigned int>(rw),
                   static_cast<unsigned int>(rh));
  const int ox = bounds.left - region.left;
  const int oy = bounds.top - region.top;
  for (int y = 0; y < h; ++y) {
    const int dy = oy + y;
    if (dy < 0 || dy >= rh) continue;
    for (int x = 0; x < w; ++x) {
      const int dx = ox + x;
      if (dx < 0 || dx >= rw) continue;
      const std::size_t src =
          (static_cast<std::size_t>(y) * w + x) * 4;
      const std::size_t dst =
          (static_cast<std::size_t>(dy) * rw + dx) * 4;
      for (int c = 0; c < 4; ++c) out->pixels[dst + c] = shot.pixels[src + c];
    }
  }
  EraseTaskbarPixels(region, out);
  Note(diagnostic, "direct screen grab used");
  return true;
}

// Mirror the smaller transparent margin so every variant and the mask share one centered geometry.
struct CenterGeometry {
  int left;
  int top;
  int width;
  int height;
  int canvas_w;
  int canvas_h;
};

CenterGeometry CenteredGeometry(const RgbaImage& ref) {
  const int w = static_cast<int>(ref.width);
  const int h = static_cast<int>(ref.height);
  CenterGeometry g = {0, 0, w, h, w + (w % 2), h + (h % 2)};
  int left = w, right = 0, top = h, bottom = 0;
  for (unsigned int y = 0; y < ref.height; ++y) {
    for (unsigned int x = 0; x < ref.width; ++x) {
      if (ref.At(x, y)[3] == 0) continue;
      const int ix = static_cast<int>(x), iy = static_cast<int>(y);
      if (ix < left) left = ix;
      if (ix + 1 > right) right = ix + 1;
      if (iy < top) top = iy;
      if (iy + 1 > bottom) bottom = iy + 1;
    }
  }
  if (right <= left || bottom <= top) return g;
  const int margin_x = left < w - right ? left : w - right;
  const int margin_y = top < h - bottom ? top : h - bottom;
  if (margin_x < 0 || margin_y < 0) return g;
  g.left = margin_x;
  g.top = margin_y;
  g.width = w - 2 * margin_x;
  g.height = h - 2 * margin_y;
  if (g.width < 1 || g.height < 1) {
    g.left = 0; g.top = 0; g.width = w; g.height = h;
  }
  g.canvas_w = g.width + (g.width % 2);
  g.canvas_h = g.height + (g.height % 2);
  return g;
}

RgbaImage ApplyCenteredGeometry(const RgbaImage& src,
                                const CenterGeometry& g) {
  RgbaImage out(static_cast<unsigned int>(g.canvas_w),
                static_cast<unsigned int>(g.canvas_h));
  for (int y = 0; y < g.height; ++y) {
    const int sy = g.top + y;
    if (sy < 0 || sy >= static_cast<int>(src.height)) continue;
    for (int x = 0; x < g.width; ++x) {
      const int sx = g.left + x;
      if (sx < 0 || sx >= static_cast<int>(src.width)) continue;
      const unsigned char* from = src.At(static_cast<unsigned int>(sx),
                                         static_cast<unsigned int>(sy));
      unsigned char* to = out.At(static_cast<unsigned int>(x),
                                 static_cast<unsigned int>(y));
      for (int c = 0; c < 4; ++c) to[c] = from[c];
    }
  }
  return out;
}

RgbaImage CenterOnCanvas(const RgbaImage& src, int canvas_w, int canvas_h) {
  if (canvas_w <= 0 || canvas_h <= 0) return src;
  RgbaImage out(static_cast<unsigned int>(canvas_w),
                static_cast<unsigned int>(canvas_h));
  const int off_x = (canvas_w - static_cast<int>(src.width)) / 2;
  const int off_y = (canvas_h - static_cast<int>(src.height)) / 2;
  for (unsigned int y = 0; y < src.height; ++y) {
    const int dy = off_y + static_cast<int>(y);
    if (dy < 0 || dy >= canvas_h) continue;
    for (unsigned int x = 0; x < src.width; ++x) {
      const int dx = off_x + static_cast<int>(x);
      if (dx < 0 || dx >= canvas_w) continue;
      const unsigned char* from = src.At(x, y);
      unsigned char* to = out.At(static_cast<unsigned int>(dx),
                                 static_cast<unsigned int>(dy));
      for (int c = 0; c < 4; ++c) to[c] = from[c];
    }
  }
  return out;
}

bool InsideRoundedRect(int x, int y, int l, int t, int r, int b,
                       int radius) {
  if (radius <= 0) return true;
  int cx = 0, cy = 0;
  if (x < l + radius && y < t + radius) { cx = l + radius; cy = t + radius; }
  else if (x >= r - radius && y < t + radius) { cx = r - radius; cy = t + radius; }
  else if (x < l + radius && y >= b - radius) { cx = l + radius; cy = b - radius; }
  else if (x >= r - radius && y >= b - radius) { cx = r - radius; cy = b - radius; }
  else return true;
  const int dx = x - cx, dy = y - cy;
  return dx * dx + dy * dy <= radius * radius;
}

// Mask: near-opaque bounds (>=250) give the window silhouette without the DWM shadow.
RgbaImage MakeMask(const RgbaImage& image, int radius) {
  RgbaImage out(image.width, image.height);
  int l = static_cast<int>(image.width), r = 0;
  int t = static_cast<int>(image.height), b = 0;
  for (unsigned int y = 0; y < image.height; ++y) {
    for (unsigned int x = 0; x < image.width; ++x) {
      if (image.At(x, y)[3] < 250) continue;
      const int ix = static_cast<int>(x), iy = static_cast<int>(y);
      if (ix < l) l = ix;
      if (ix + 1 > r) r = ix + 1;
      if (iy < t) t = iy;
      if (iy + 1 > b) b = iy + 1;
    }
  }
  if (r <= l || b <= t) return out;
  int corner = radius;
  if (corner > (r - l) / 4) corner = (r - l) / 4;
  if (corner > (b - t) / 4) corner = (b - t) / 4;
  for (int y = t; y < b; ++y) {
    for (int x = l; x < r; ++x) {
      if (!InsideRoundedRect(x, y, l, t, r, b, corner)) continue;
      unsigned char* p = out.At(static_cast<unsigned int>(x),
                                static_cast<unsigned int>(y));
      p[0] = 0; p[1] = 0; p[2] = 0; p[3] = 255;
    }
  }
  return out;
}

bool CopyToClipboard(const RgbaImage& image) {
  HDC screen = ::GetDC(0);
  HBITMAP bitmap = ::CreateCompatibleBitmap(screen, image.width, image.height);
  ::ReleaseDC(0, screen);
  if (!bitmap) return false;
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = image.width;
  bi.bmiHeader.biHeight = -static_cast<int>(image.height);
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  std::vector<unsigned char> bgra(image.pixels.size(), 0);
  for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
    bgra[i] = image.pixels[i + 2];
    bgra[i + 1] = image.pixels[i + 1];
    bgra[i + 2] = image.pixels[i];
    bgra[i + 3] = image.pixels[i + 3];
  }
  HDC mem = ::CreateCompatibleDC(0);
  ::SetDIBits(mem, bitmap, 0, image.height, &bgra[0], &bi, DIB_RGB_COLORS);
  ::DeleteDC(mem);
  if (!::OpenClipboard(0)) {
    ::DeleteObject(bitmap);
    return false;
  }
  ::EmptyClipboard();
  const bool ok = ::SetClipboardData(CF_BITMAP, bitmap) != 0;
  ::CloseClipboard();
  if (!ok) ::DeleteObject(bitmap);
  return ok;
}

std::string DefaultCaptureDir() {
  wchar_t desktop[MAX_PATH] = {0};
  if (FAILED(::SHGetFolderPathW(0, CSIDL_DESKTOPDIRECTORY, 0,
                                SHGFP_TYPE_CURRENT, desktop))) {
    return std::string();
  }
  const std::wstring path = std::wstring(desktop) + L"\\CEA";
  ::SHCreateDirectoryExW(0, path.c_str(), 0);
  return WideToUtf8(path);
}

bool PathExists(const std::string& path) {
  return ::GetFileAttributesW(Utf8ToWide(path).c_str()) !=
         INVALID_FILE_ATTRIBUTES;
}

std::string SanitizeTitle(const std::wstring& title) {
  static const wchar_t* kInvalid = L"\\/:*?\"<>|";
  std::wstring clean;
  for (std::size_t i = 0; i < title.size(); ++i) {
    if (::wcschr(kInvalid, title[i]) != 0) continue;
    if (title[i] < 32) continue;
    clean += title[i];
  }
  while (!clean.empty() && (clean[clean.size() - 1] == L' ' ||
                            clean[clean.size() - 1] == L'.')) {
    clean.erase(clean.size() - 1);
  }
  return clean.empty() ? std::string("CEAcaptured") : WideToUtf8(clean);
}

std::string WindowTitle(HWND hwnd) {
  const int length = ::GetWindowTextLengthW(hwnd);
  if (length <= 0) return std::string("CEAcaptured");
  std::vector<wchar_t> buffer(static_cast<std::size_t>(length) + 1, L'\0');
  ::GetWindowTextW(hwnd, &buffer[0], length + 1);
  return SanitizeTitle(std::wstring(&buffer[0]));
}

std::string UniqueTitle(const std::string& dir, const std::string& title) {
  static const char* const kSuffixes[] = {"A", "B", "mask"};
  auto taken = [&](const std::string& candidate) {
    for (std::size_t i = 0; i < 3; ++i) {
      if (PathExists(JoinPath(dir,
              WindowCaptureFileName(candidate, kSuffixes[i])))) {
        return true;
      }
    }
    return false;
  };
  if (!taken(title)) return title;
  for (int n = 2; n < 1000; ++n) {
    const std::string candidate =
        title + " (" + std::to_string(static_cast<unsigned long>(n)) + ")";
    if (!taken(candidate)) return candidate;
  }
  return title;
}

std::string VariantPath(const std::string& output_dir,
                        const std::string& title, const char* suffix) {
  return JoinPath(output_dir, WindowCaptureFileName(title, suffix));
}

bool SaveVariant(const std::string& path, const RgbaImage& image,
                 WindowShotResult* result) {
  std::string error;
  if (!WritePngRgba(path, image, &error)) return false;
  if (result) {
    result->paths.push_back(path);
    if (result->primary_path.empty()) result->primary_path = path;
  }
  return true;
}

void SetTitlebarState(HWND hwnd, bool active) {
  ::SendMessageTimeoutW(hwnd, WM_NCACTIVATE, active ? TRUE : FALSE, 0,
                        SMTO_ABORTIFHUNG, 100, 0);
}

bool DeactivateTarget(HWND hwnd, HWND thief, const RECT& region,
                      std::string* diagnostic) {
  if (thief) {
    ::SetWindowPos(thief, hwnd, region.left, region.top,
                   region.right - region.left, region.bottom - region.top,
                   SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ::ShowWindow(thief, SW_SHOW);
    BringToFront(thief);
    ::Sleep(80);
  }
  if (::GetForegroundWindow() == hwnd) {
    SetTitlebarState(hwnd, false);
    ::Sleep(40);
    if (::GetForegroundWindow() == hwnd) {
      Note(diagnostic, "foreground focus could not be moved off target");
      return false;
    }
  }
  return true;
}

bool IsOwnWindow(HWND hwnd) {
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  return pid == ::GetCurrentProcessId();
}

// Skip only CEA's main window and capture helpers: dialogs CEA creates are in the SAME process (usually owned) and must stay capturable.
bool IsCaptureHelper(HWND hwnd) {
  wchar_t cls[128] = {0};
  ::GetClassNameW(hwnd, cls, 128);
  static const wchar_t* const kSkip[] = {
      L"CEA_MainWindow_W", L"CEA_MainWindow_R",
      L"WinUIDesktopWin32WindowClass", kBackdropClass, kFocusClass,
      L"CEA_OverlaySelect_W", L"CEA_DesktopIconTrayHost",
      L"CEA_DesktopBackdrop_W", L"CEA_BalloonHost"};
  for (std::size_t i = 0; i < sizeof(kSkip) / sizeof(kSkip[0]); ++i) {
    if (::wcscmp(cls, kSkip[i]) == 0) return true;
  }
  return false;
}

bool IsCapturable(HWND hwnd) {
  if (!hwnd || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return false;
  if (IsCaptureHelper(hwnd)) return false;
  if (::GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return false;
  RECT r = {0, 0, 0, 0};
  if (!::GetWindowRect(hwnd, &r) || r.right - r.left < 32 ||
      r.bottom - r.top < 32) return false;
  return true;
}

struct CaptureSearch {
  HWND found;
};

// CALLBACK (__stdcall) matters on x86: a captureless C++11 lambda converts to a cdecl pointer and cannot be a WNDENUMPROC.
BOOL CALLBACK PickCaptureEnum(HWND hwnd, LPARAM data) {
  CaptureSearch* s = reinterpret_cast<CaptureSearch*>(data);
  if (!IsCapturable(hwnd)) return TRUE;
  if (::GetWindowTextLengthW(hwnd) <= 0) return TRUE;
  RECT r = {0, 0, 0, 0};
  if (!::GetWindowRect(hwnd, &r) || r.right - r.left < 64 ||
      r.bottom - r.top < 64) return TRUE;
  s->found = hwnd;
  return FALSE;
}

}

WindowShotOptions::WindowShotOptions()
    : save_to_clipboard(false), resize_window(false), window_width(640),
      window_height(480), custom_glass_color(false), glass_color(0x0000FF),
      capture_cursor(false), delay_capture(false), delay_seconds(3),
      disable_cleartype(false), disable_window_shadows(false),
      custom_canvas(false), canvas_width(1280), canvas_height(720),
      keep_window_centered(true), save_active_dark(true),
      save_inactive_dark(true), save_active_light(false),
      save_inactive_light(false), save_active_transparent(false),
      save_inactive_transparent(false), save_mask(false) {}

void* PickCaptureTarget() {
  const HWND foreground = ::GetForegroundWindow();
  if (IsCapturable(foreground)) return reinterpret_cast<void*>(foreground);
  CaptureSearch search = {0};
  ::EnumWindows(&PickCaptureEnum, reinterpret_cast<LPARAM>(&search));
  return reinterpret_cast<void*>(search.found ? search.found : foreground);
}

Status CaptureWindowVariants(const std::string& output_dir,
                             const std::string& base_name,
                             void* target_hwnd,
                             const WindowShotOptions& options,
                             WindowShotResult* result,
                             std::string* diagnostic) {
  if (diagnostic) diagnostic->clear();
  HWND hwnd = static_cast<HWND>(target_hwnd);
  if (!hwnd || !::IsWindow(hwnd)) {
    return Status::Error(keys::kLogErrorCaptureFailed);
  }
  const std::string root_dir = output_dir.empty() ? DefaultCaptureDir() : output_dir;
  if (root_dir.empty()) return Status::Error(keys::kLogErrorCaptureFailed);
  (void)base_name;
  RECT classify_bounds = {0, 0, 0, 0};
  ::GetWindowRect(hwnd, &classify_bounds);
  const std::string dir = CategorizedDir(
      root_dir, CategoryForWindow(reinterpret_cast<void*>(hwnd),
                                  classify_bounds.right - classify_bounds.left,
                                  classify_bounds.bottom - classify_bounds.top));
  SetCurrentCaptureSource(reinterpret_cast<void*>(hwnd));
  const std::string title = UniqueTitle(dir, WindowTitle(hwnd));

  RECT original = {0, 0, 0, 0};
  ::GetWindowRect(hwnd, &original);
  bool resized = false;
  if (options.resize_window && options.window_width > 0 &&
      options.window_height > 0) {
    RECT frame = {0, 0, 0, 0};
    GetWindowBounds(hwnd, &frame);
    const int extra_x = (original.right - original.left) -
                        (frame.right - frame.left);
    const int extra_y = (original.bottom - original.top) -
                        (frame.bottom - frame.top);
    resized = ::SetWindowPos(hwnd, 0, original.left, original.top,
                             options.window_width + extra_x,
                             options.window_height + extra_y,
                             SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
    ::Sleep(120);
  }

  if (options.delay_capture && options.delay_seconds > 0) {
    ::Sleep(options.delay_seconds * 1000);
  }

  RECT bounds = {0, 0, 0, 0};
  GetWindowBounds(hwnd, &bounds);
  const int width = bounds.right - bounds.left;
  const int height = bounds.bottom - bounds.top;
  if (width <= 0 || height <= 0) {
    if (resized) {
      ::SetWindowPos(hwnd, 0, original.left, original.top,
                     original.right - original.left,
                     original.bottom - original.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  std::string diag;
  const HWND previous_foreground = ::GetForegroundWindow();
  BringToFront(hwnd);

  const int margin = ::MulDiv(100, static_cast<int>(WindowDpi(hwnd)), 96);
  RECT region = bounds;
  region.left -= margin;
  region.right += margin;
  region.top -= margin;
  region.bottom += margin;
  const int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (region.left < vx) region.left = vx;
  if (region.top < vy) region.top = vy;
  if (region.right > vx + vw) region.right = vx + vw;
  if (region.bottom > vy + vh) region.bottom = vy + vh;
  if (region.right <= region.left || region.bottom <= region.top) {
    region = bounds;
  }

  ATOM backdrop_atom = 0;
  ATOM focus_atom = 0;
  RegisterWindowClass(kBackdropClass, &BackdropProc, &backdrop_atom);
  RegisterWindowClass(kFocusClass, &FocusProc, &focus_atom);
  HWND backdrop = ::CreateWindowExW(
      WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kBackdropClass, L"",
      WS_POPUP | WS_VISIBLE, region.left, region.top,
      region.right - region.left, region.bottom - region.top,
      0, 0, ::GetModuleHandleW(0), 0);
  HWND focus_stealer = ::CreateWindowExW(
      WS_EX_LAYERED, kFocusClass, L"",
      WS_POPUP, region.left, region.top,
      region.right - region.left, region.bottom - region.top,
      0, 0, ::GetModuleHandleW(0), 0);
  if (focus_stealer) ::SetLayeredWindowAttributes(focus_stealer, 0, 0, LWA_ALPHA);

  bool backdrop_ok = false;
  if (backdrop) {
    if (!::SetWindowPos(backdrop, hwnd, region.left, region.top,
                        region.right - region.left,
                        region.bottom - region.top, SWP_NOACTIVATE)) {
      ::SetWindowPos(backdrop, HWND_TOPMOST, region.left, region.top,
                     region.right - region.left, region.bottom - region.top,
                     SWP_NOACTIVATE);
      BringToFront(hwnd);
    }
    ::ShowWindow(backdrop, SW_SHOWNOACTIVATE);
    backdrop_ok = true;
  } else {
    Note(&diag, "backdrop window unavailable");
  }

  RgbaImage active_raw;
  RgbaImage inactive_raw;
  bool have_active = false;
  bool have_inactive = false;
  if (backdrop_ok) {
    have_active = CaptureTransparent(backdrop, region, &active_raw, &diag);
    if (options.save_inactive_dark || options.save_inactive_light ||
        options.save_inactive_transparent) {
      DeactivateTarget(hwnd, focus_stealer, region, &diag);
      have_inactive = CaptureTransparent(backdrop, region, &inactive_raw, &diag);
      if (focus_stealer) ::ShowWindow(focus_stealer, SW_HIDE);
      SetTitlebarState(hwnd, true);
    }
  }
  if (!have_active || OpaqueRatio(active_raw) < 0.05) {
    RgbaImage direct;
    if (GrabTargetRegion(backdrop, focus_stealer, region, bounds,
                         &direct, &diag)) {
      active_raw = direct;
      inactive_raw = direct;
      have_active = true;
      have_inactive = true;
      if (IsOwnWindow(hwnd)) Note(&diag, "same-process dialog");
    }
  }
  if (!have_active) {
    Note(&diag, "screen-space capture failed, falling back to PrintWindow");
    RgbaImage fallback;
    if (GrabWindow(hwnd, width, height, bounds.left, bounds.top,
                   options.capture_cursor, &fallback, &diag)) {
      active_raw = fallback;
      inactive_raw = fallback;
      have_active = true;
      have_inactive = true;
    }
  }
  if (!have_inactive) inactive_raw = active_raw;

  if (backdrop) ::DestroyWindow(backdrop);
  if (focus_stealer) ::DestroyWindow(focus_stealer);
  if (backdrop_atom) ::UnregisterClassW(kBackdropClass, ::GetModuleHandleW(0));
  if (focus_atom) ::UnregisterClassW(kFocusClass, ::GetModuleHandleW(0));
  if (previous_foreground && ::IsWindow(previous_foreground) &&
      previous_foreground != hwnd) {
    ::SetForegroundWindow(previous_foreground);
  }
  if (!have_active) {
    if (diagnostic) *diagnostic = diag;
    if (resized) {
      ::SetWindowPos(hwnd, 0, original.left, original.top,
                     original.right - original.left,
                     original.bottom - original.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  if (backdrop_ok && options.capture_cursor) {
    DrawMouseCursor(&active_raw, region.left, region.top);
  }
  const CenterGeometry geometry = CenteredGeometry(active_raw);
  RgbaImage transparent_active = ApplyCenteredGeometry(active_raw, geometry);
  RgbaImage transparent_inactive = ApplyCenteredGeometry(inactive_raw, geometry);
  if (options.custom_canvas) {
    transparent_active = CenterOnCanvas(transparent_active,
                                        options.canvas_width,
                                        options.canvas_height);
    transparent_inactive = CenterOnCanvas(transparent_inactive,
                                          options.canvas_width,
                                          options.canvas_height);
  }

  const bool want_active = options.save_active_dark ||
      options.save_active_light || options.save_active_transparent;
  const bool want_inactive = options.save_inactive_dark ||
      options.save_inactive_light || options.save_inactive_transparent;
  if (want_active) {
    SaveVariant(VariantPath(dir, title, "A"), transparent_active, result);
  }
  if (want_inactive) {
    SaveVariant(VariantPath(dir, title, "B"), transparent_inactive, result);
  }
  if (options.save_mask) {
    const int corner = ::MulDiv(8, static_cast<int>(WindowDpi(hwnd)), 96);
    SaveVariant(VariantPath(dir, title, "mask"),
                MakeMask(transparent_active, corner), result);
  }
  if (result && result->paths.empty()) {
    SaveVariant(VariantPath(dir, title, "A"), transparent_active, result);
  }
  if (result && result->paths.empty()) {
    Note(&diag, "PNG write failed");
    if (diagnostic) *diagnostic = diag;
    return Status::Error(keys::kLogErrorImageWrite);
  }
  if (options.save_to_clipboard) CopyToClipboard(transparent_active);

  if (resized) {
    ::SetWindowPos(hwnd, 0, original.left, original.top,
                   original.right - original.left,
                   original.bottom - original.top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
  }
  if (diagnostic) *diagnostic = diag;
  return Status::Ok();
}

}
