#include "capture_win.h"

#include "capture_naming.h"
#include "image_buffer.h"
#include "png_writer.h"
#include "text_io.h"
#include "ui_keys.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vector>

namespace cea {
namespace {

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

// An explicit 32bpp DIB section avoids CreateCompatibleBitmap + GetDIBits depth conversion, which returns black or striped frames on Win2000 16/24bpp drivers.
bool GrabRect(HDC screen, int left, int top, int width, int height,
              RgbaImage* out) {
  if (!screen || !out || width <= 0 || height <= 0) return false;
  HDC mem = ::CreateCompatibleDC(screen);
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = width;
  bi.bmiHeader.biHeight = -height;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = 0;
  HBITMAP bitmap = mem
      ? ::CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, 0, 0) : 0;
  if (!mem || !bitmap || !bits) {
    if (bitmap) ::DeleteObject(bitmap);
    if (mem) ::DeleteDC(mem);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bitmap);
  const BOOL blt = ::BitBlt(mem, 0, 0, width, height, screen, left, top,
                            SRCCOPY);
  ::SelectObject(mem, old);
  if (blt) {
    const unsigned char* bgra = static_cast<const unsigned char*>(bits);
    *out = RgbaImage(static_cast<unsigned int>(width),
                     static_cast<unsigned int>(height));
    const std::size_t count = out->pixels.size();
    for (std::size_t i = 0; i < count; i += 4) {
      out->pixels[i + 0] = bgra[i + 2];
      out->pixels[i + 1] = bgra[i + 1];
      out->pixels[i + 2] = bgra[i + 0];
      out->pixels[i + 3] = 255;
    }
  }
  ::DeleteObject(bitmap);
  ::DeleteDC(mem);
  return blt != FALSE;
}

}

Status CaptureToPng(const std::string& output_dir, const std::string& base_name,
                    bool foreground_window, std::string* out_path,
                    std::string* diagnostic, void* target_hwnd) {
  int left = 0;
  int top = 0;
  int width = 0;
  int height = 0;

  if (foreground_window) {
    HWND target = target_hwnd ? static_cast<HWND>(target_hwnd)
                              : ::GetForegroundWindow();
    if (target == 0) {
      Note(diagnostic, "no foreground window");
      return Status::Error(keys::kLogErrorCaptureFailed);
    }
    RECT rect;
    ZeroMemory(&rect, sizeof(rect));
    if (!::GetWindowRect(target, &rect)) {
      Note(diagnostic, "GetWindowRect failed");
      return Status::Error(keys::kLogErrorCaptureFailed);
    }
    left = rect.left;
    top = rect.top;
    width = rect.right - rect.left;
    height = rect.bottom - rect.top;
  } else {
    width = ::GetSystemMetrics(SM_CXSCREEN);
    height = ::GetSystemMetrics(SM_CYSCREEN);
  }
  if (width <= 0 || height <= 0) {
    Note(diagnostic, "invalid capture size");
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  HDC screen = ::GetDC(0);
  if (screen == 0) return Status::Error(keys::kLogErrorCaptureFailed);
  RgbaImage image;
  const bool grabbed = GrabRect(screen, left, top, width, height, &image);
  ::ReleaseDC(0, screen);
  if (!grabbed) {
    Note(diagnostic, "BitBlt failed");
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  const std::string tick =
      std::to_string(static_cast<unsigned long>(::GetTickCount()));
  SetCurrentCaptureSource(foreground_window ? (target_hwnd
      ? static_cast<HWND>(target_hwnd) : ::GetForegroundWindow()) : 0);
  const std::string dir = CategorizedDir(
      output_dir, CategoryForWindow(
          foreground_window ? (target_hwnd
              ? reinterpret_cast<void*>(target_hwnd)
              : reinterpret_cast<void*>(::GetForegroundWindow())) : 0,
          width, height));
  const std::string name = ScreenCaptureFileName(base_name, false, tick);
  const std::string path = JoinPath(dir, name);
  std::string err;
  if (!WritePngRgba(path, image, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageWrite, path);
  }
  if (out_path) *out_path = path;
  return Status::Ok();
}


Status CaptureTaskbarToPng(const std::string& output_dir,
                           const std::string& base_name,
                           std::string* out_path, std::string* diagnostic) {
  HWND taskbar = ::FindWindowW(L"Shell_TrayWnd", 0);
  if (!taskbar || !::IsWindowVisible(taskbar)) {
    Note(diagnostic, "taskbar window not found");
    return Status::Error(keys::kLogErrorCaptureFailed);
  }
  RECT rect;
  ZeroMemory(&rect, sizeof(rect));
  if (!::GetWindowRect(taskbar, &rect)) {
    Note(diagnostic, "GetWindowRect failed");
    return Status::Error(keys::kLogErrorCaptureFailed);
  }
  const int width = rect.right - rect.left;
  const int height = rect.bottom - rect.top;
  if (width <= 0 || height <= 0) return Status::Error(keys::kLogErrorCaptureFailed);

  HDC screen = ::GetDC(0);
  if (!screen) return Status::Error(keys::kLogErrorCaptureFailed);
  RgbaImage image;
  const bool grabbed = GrabRect(screen, rect.left, rect.top, width, height,
                                &image);
  ::ReleaseDC(0, screen);
  if (!grabbed) {
    Note(diagnostic, "BitBlt failed");
    return Status::Error(keys::kLogErrorCaptureFailed);
  }
  const std::string tick =
      std::to_string(static_cast<unsigned long>(::GetTickCount()));
  SetCurrentCaptureSource(taskbar);
  const std::string dir = CategorizedDir(
      output_dir, kCategoryExplorer);
  const std::string name = ScreenCaptureFileName(base_name, true, tick);
  const std::string path = JoinPath(dir, name);
  std::string err;
  if (!WritePngRgba(path, image, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageWrite, path);
  }
  if (out_path) *out_path = path;
  return Status::Ok();
}

}
