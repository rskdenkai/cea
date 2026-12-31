#include "desktop_icons_win.h"

#include "capture_naming.h"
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
#include <objbase.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <functional>
#include <string>
#include <vector>

namespace cea {
namespace {

const UINT kWmSpawnWorker = 0x052C;
const DWORD kDwmwaCloaked = 14;
const int kNoiseFloor = 4;
void PumpFor(DWORD ms);

#ifndef CAPTUREBLT
#define CAPTUREBLT 0x40000000
#endif
#ifndef WS_EX_NOACTIVATE
#define WS_EX_NOACTIVATE 0x08000000L
#endif
#ifndef WS_EX_LAYERED
#define WS_EX_LAYERED 0x00080000L
#endif
#ifndef LWA_ALPHA
#define LWA_ALPHA 0x00000002
#endif

typedef HRESULT(WINAPI* FnDwmGetWindowAttribute)(HWND, DWORD, void*, DWORD);
typedef HRESULT(WINAPI* FnDwmIsCompositionEnabled)(BOOL*);
typedef HRESULT(WINAPI* FnDwmFlush)();
typedef BOOL(WINAPI* FnSetLayeredWindowAttributes)(HWND, COLORREF, BYTE, DWORD);

struct DwmApi {
  DynamicLibrary lib;
  FnDwmGetWindowAttribute get_attr;
  FnDwmIsCompositionEnabled is_enabled;
  FnDwmFlush flush;

  DwmApi() : get_attr(0), is_enabled(0), flush(0) {
    if (!lib.Open("dwmapi.dll")) return;
    get_attr = lib.ProcAs<FnDwmGetWindowAttribute>("DwmGetWindowAttribute");
    is_enabled = lib.ProcAs<FnDwmIsCompositionEnabled>("DwmIsCompositionEnabled");
    flush = lib.ProcAs<FnDwmFlush>("DwmFlush");
  }

  bool CompositionActive() const {
    if (!is_enabled) return false;
    BOOL en = FALSE;
    return SUCCEEDED(is_enabled(&en)) && en;
  }

  bool IsCloaked(HWND hwnd) const {
    if (!get_attr) return false;
    int cloaked = 0;
    return SUCCEEDED(get_attr(hwnd, kDwmwaCloaked, &cloaked, sizeof(cloaked))) &&
           cloaked != 0;
  }

  void TryFlush() const {
    if (flush) flush();
  }
};

struct RecordedWindow {
  HWND hwnd;
  bool was_maximized;
};

bool IsSkipClass(const std::wstring& cls) {
  return cls == L"Progman" || cls == L"WorkerW" || cls == L"Shell_TrayWnd" ||
         cls == L"SecondaryTrayWnd" || cls == L"Button" ||
         cls == L"DV2ControlHost" || cls == L"SysShadow" ||
         cls == L"Windows.UI.Core.CoreWindow";
}

std::wstring WindowClass(HWND hwnd) {
  wchar_t buf[128];
  buf[0] = L'\0';
  ::GetClassNameW(hwnd, buf, 128);
  return std::wstring(buf);
}

struct EnumMinData {
  std::vector<RecordedWindow>* list;
  const DwmApi* dwm;
  DWORD own_pid;
};

BOOL CALLBACK EnumMinimizeProc(HWND hwnd, LPARAM param) {
  EnumMinData* data = reinterpret_cast<EnumMinData*>(param);
  if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return TRUE;

  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid == data->own_pid) return TRUE;
  if (data->dwm && data->dwm->IsCloaked(hwnd)) return TRUE;
  if (IsSkipClass(WindowClass(hwnd))) return TRUE;

  const LONG_PTR ex = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) ||
      (ex & WS_EX_NOACTIVATE) != 0) {
    return TRUE;
  }

  RECT rc;
  if (::GetWindowRect(hwnd, &rc) && (rc.right <= rc.left || rc.bottom <= rc.top)) {
    return TRUE;
  }

  RecordedWindow rec;
  rec.hwnd = hwnd;
  rec.was_maximized = (::IsZoomed(hwnd) != FALSE);
  data->list->push_back(rec);
  return TRUE;
}

void MinimizeAllTopLevel(std::vector<RecordedWindow>* out_list,
                         const DwmApi& dwm) {
  EnumMinData data = {out_list, &dwm, ::GetCurrentProcessId()};
  ::EnumWindows(&EnumMinimizeProc, reinterpret_cast<LPARAM>(&data));
  for (std::size_t i = 0; i < out_list->size(); ++i) {
    ::ShowWindow((*out_list)[i].hwnd, SW_MINIMIZE);
  }
}

void WaitForDesktopClear(const std::vector<RecordedWindow>& list,
                         const DwmApi& dwm, DWORD timeout_ms) {
  const DWORD start = ::GetTickCount();
  for (;;) {
    bool pending = false;
    for (std::size_t i = 0; i < list.size(); ++i) {
      const HWND h = list[i].hwnd;
      if (::IsWindow(h) && ::IsWindowVisible(h) && !::IsIconic(h)) {
        pending = true;
        break;
      }
    }
    if (!pending || ::GetTickCount() - start >= timeout_ms) break;
    PumpFor(80);
  }
  dwm.TryFlush();
  PumpFor(200);
}

void RestoreAllTopLevel(const std::vector<RecordedWindow>& list) {
  for (std::size_t i = list.size(); i > 0; --i) {
    const RecordedWindow& rec = list[i - 1];
    if (!::IsWindow(rec.hwnd)) continue;
    if (rec.was_maximized) {
      ::ShowWindow(rec.hwnd, SW_SHOWMAXIMIZED);
    } else if (::IsIconic(rec.hwnd)) {
      ::ShowWindow(rec.hwnd, SW_RESTORE);
    }
  }
}

struct EnumTaskbarData {
  std::vector<RECT>* rects;
  DWORD tray_pid;
  RECT primary_rect;
  bool has_primary;
};

BOOL CALLBACK EnumTaskbarProc(HWND hwnd, LPARAM param) {
  EnumTaskbarData* data = reinterpret_cast<EnumTaskbarData*>(param);
  if (!::IsWindowVisible(hwnd)) return TRUE;
  const std::wstring cls = WindowClass(hwnd);
  RECT rc;
  if (!::GetWindowRect(hwnd, &rc) || rc.right <= rc.left || rc.bottom <= rc.top) {
    return TRUE;
  }
  if (cls == L"Shell_TrayWnd" || cls == L"SecondaryTrayWnd") {
    data->rects->push_back(rc);
  } else if (cls == L"Button" && data->has_primary && data->tray_pid != 0) {
    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (pid == data->tray_pid && w > 0 && w <= 220 && h > 0 && h <= 220) {
      RECT exp = data->primary_rect;
      ::InflateRect(&exp, 16, 16);
      RECT inter;
      if (::IntersectRect(&inter, &exp, &rc)) {
        data->rects->push_back(rc);
      }
    }
  }
  return TRUE;
}

std::vector<RECT> CollectTaskbarRects() {
  std::vector<RECT> rects;
  HWND tray = ::FindWindowW(L"Shell_TrayWnd", 0);
  EnumTaskbarData data;
  data.rects = &rects;
  data.tray_pid = 0;
  data.has_primary = false;
  ZeroMemory(&data.primary_rect, sizeof(data.primary_rect));
  if (tray) {
    ::GetWindowThreadProcessId(tray, &data.tray_pid);
    if (::IsWindowVisible(tray) && ::GetWindowRect(tray, &data.primary_rect)) {
      data.has_primary = true;
    }
  }
  ::EnumWindows(&EnumTaskbarProc, reinterpret_cast<LPARAM>(&data));
  return rects;
}

RECT GetCaptureBounds(bool all_screens) {
  RECT rc = {0, 0, 0, 0};
  if (all_screens) {
    const int x = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int w = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int h = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w > 0 && h > 0) {
      rc.left = x;
      rc.top = y;
      rc.right = x + w;
      rc.bottom = y + h;
      return rc;
    }
  }
  rc.right = ::GetSystemMetrics(SM_CXSCREEN);
  rc.bottom = ::GetSystemMetrics(SM_CYSCREEN);
  return rc;
}

bool CaptureBoundsToRgba(const RECT& bounds, RgbaImage* out) {
  const int w = bounds.right - bounds.left;
  const int h = bounds.bottom - bounds.top;
  if (w <= 0 || h <= 0 || !out) return false;

  HDC screen_dc = ::GetDC(0);
  if (!screen_dc) return false;
  HDC mem_dc = ::CreateCompatibleDC(screen_dc);
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = 0;
  // An explicit 32bpp DIB section avoids unreliable depth conversion on Win2000 16/24bpp drivers.
  HBITMAP bmp = mem_dc
      ? ::CreateDIBSection(screen_dc, &bi, DIB_RGB_COLORS, &bits, 0, 0) : 0;
  if (!mem_dc || !bmp || !bits) {
    if (bmp) ::DeleteObject(bmp);
    if (mem_dc) ::DeleteDC(mem_dc);
    ::ReleaseDC(0, screen_dc);
    return false;
  }

  HGDIOBJ old_obj = ::SelectObject(mem_dc, bmp);
  BOOL blt_ok = ::BitBlt(mem_dc, 0, 0, w, h, screen_dc, bounds.left,
                         bounds.top, SRCCOPY | CAPTUREBLT);
  // CAPTUREBLT may be rejected by early drivers on a screen DC; fall back to SRCCOPY.
  if (!blt_ok) blt_ok = ::BitBlt(mem_dc, 0, 0, w, h, screen_dc,
                                 bounds.left, bounds.top, SRCCOPY);
  ::SelectObject(mem_dc, old_obj);

  bool ok = false;
  if (blt_ok) {
    const unsigned char* bgra = static_cast<const unsigned char*>(bits);
    *out = RgbaImage(static_cast<unsigned int>(w), static_cast<unsigned int>(h));
    const std::size_t count = out->pixels.size();
    for (std::size_t i = 0; i < count; i += 4) {
      out->pixels[i + 0] = bgra[i + 2];
      out->pixels[i + 1] = bgra[i + 1];
      out->pixels[i + 2] = bgra[i + 0];
      out->pixels[i + 3] = 255;
    }
    ok = true;
  }

  ::DeleteObject(bmp);
  ::DeleteDC(mem_dc);
  ::ReleaseDC(0, screen_dc);
  return ok;
}

// Fraction of a 9x9 grid where the white/black backdrops differ. A partially covered backdrop bakes wallpaper into the matte, so require >= 75%.
int BackdropCoverage(const RgbaImage& white_img, const RgbaImage& black_img) {
  if (white_img.width != black_img.width ||
      white_img.height != black_img.height || white_img.Empty()) {
    return 0;
  }
  int diffs[81];
  int count = 0;
  int peak = 0;
  for (unsigned int r = 1; r <= 9; ++r) {
    for (unsigned int c = 1; c <= 9; ++c) {
      const unsigned int x = (white_img.width * c) / 10;
      const unsigned int y = (white_img.height * r) / 10;
      const unsigned char* wp = white_img.At(x, y);
      const unsigned char* bp = black_img.At(x, y);
      const int diff = (static_cast<int>(wp[0]) - static_cast<int>(bp[0])) +
                       (static_cast<int>(wp[1]) - static_cast<int>(bp[1])) +
                       (static_cast<int>(wp[2]) - static_cast<int>(bp[2]));
      diffs[count++] = diff;
      if (diff > peak) peak = diff;
    }
  }
  if (peak < 90 || count == 0) return 0;
  const int threshold = peak * 6 / 10;
  int changed = 0;
  for (int i = 0; i < count; ++i) {
    if (diffs[i] >= threshold) ++changed;
  }
  return changed * 100 / count;
}

// HDR / ICC profiles / night light change the colours GDI returns, so the backdrop is not necessarily (255,255,255)/(0,0,0).
// Difference matting must use the levels measured in the two grabbed frames.
struct BackdropLevels {
  double white[3];
  double black[3];
  double delta_sum;
  bool valid;

  BackdropLevels() : delta_sum(0), valid(false) {
    for (int c = 0; c < 3; ++c) {
      white[c] = 255.0;
      black[c] = 0.0;
    }
  }
};

struct BackdropSample {
  int diff;
  unsigned char white[3];
  unsigned char black[3];
};

bool SampleByDiff(const BackdropSample& a, const BackdropSample& b) {
  return a.diff > b.diff;
}

unsigned char MedianByte(std::vector<unsigned char>* values) {
  if (values->empty()) return 0;
  const std::size_t mid = values->size() / 2;
  std::nth_element(values->begin(), values->begin() + mid, values->end());
  return (*values)[mid];
}

BackdropLevels CalibrateBackdrop(const RgbaImage& white_img,
                                const RgbaImage& black_img) {
  BackdropLevels levels;
  if (white_img.width != black_img.width ||
      white_img.height != black_img.height || white_img.Empty()) {
    return levels;
  }
  std::vector<BackdropSample> samples;
  for (unsigned int r = 1; r <= 9; ++r) {
    for (unsigned int c = 1; c <= 9; ++c) {
      const unsigned int x = (white_img.width * c) / 10;
      const unsigned int y = (white_img.height * r) / 10;
      const unsigned char* wp = white_img.At(x, y);
      const unsigned char* bp = black_img.At(x, y);
      BackdropSample s;
      s.diff = 0;
      for (int ch = 0; ch < 3; ++ch) {
        s.white[ch] = wp[ch];
        s.black[ch] = bp[ch];
        s.diff += static_cast<int>(wp[ch]) - static_cast<int>(bp[ch]);
      }
      samples.push_back(s);
    }
  }
  if (samples.empty()) return levels;
  std::sort(samples.begin(), samples.end(), SampleByDiff);
  const std::size_t k = std::min<std::size_t>(24, samples.size());
  std::vector<unsigned char> values;
  values.reserve(k);
  for (int ch = 0; ch < 3; ++ch) {
    values.clear();
    for (std::size_t i = 0; i < k; ++i) values.push_back(samples[i].white[ch]);
    levels.white[ch] = static_cast<double>(MedianByte(&values));
    values.clear();
    for (std::size_t i = 0; i < k; ++i) values.push_back(samples[i].black[ch]);
    levels.black[ch] = static_cast<double>(MedianByte(&values));
  }
  levels.delta_sum = 0;
  levels.valid = true;
  for (int ch = 0; ch < 3; ++ch) {
    const double delta = levels.white[ch] - levels.black[ch];
    levels.delta_sum += delta;
    if (delta < 60.0) levels.valid = false;
  }
  if (levels.delta_sum < 240.0) levels.valid = false;
  return levels;
}

unsigned char ClampByte(double v) {
  if (v <= 0.0) return 0;
  if (v >= 255.0) return 255;
  return static_cast<unsigned char>(v + 0.5);
}

// W[c] = a*F[c] + (1-a)*Bw[c], B[c] = a*F[c] + (1-a)*Bb[c].
// Hence a = 1 - sum(W-B) / sum(Bw-Bb), and F[c] = (W[c] + B[c] - (1-a)*(Bw[c]+Bb[c])) / (2a).
RgbaImage ComputeDifferenceMatting(const RgbaImage& white_img,
                                   const RgbaImage& black_img,
                                   int noise_floor,
                                   const BackdropLevels& levels) {
  RgbaImage out(white_img.width, white_img.height);
  const std::size_t count = white_img.pixels.size();
  const double delta_sum = levels.delta_sum > 1.0 ? levels.delta_sum : 765.0;
  for (std::size_t i = 0; i < count; i += 4) {
    const double dw =
        (static_cast<double>(white_img.pixels[i + 0]) - black_img.pixels[i + 0]) +
        (static_cast<double>(white_img.pixels[i + 1]) - black_img.pixels[i + 1]) +
        (static_cast<double>(white_img.pixels[i + 2]) - black_img.pixels[i + 2]);
    double a = 255.0 * (1.0 - dw / delta_sum);
    if (a < 0.0) a = 0.0;
    if (a > 255.0) a = 255.0;

    if (a > noise_floor) {
      if (a >= 255.0 - noise_floor) a = 255.0;
      const double an = a / 255.0;
      const double inv = 1.0 / (2.0 * an);
      const double rest = 1.0 - an;
      for (int c = 0; c < 3; ++c) {
        const double bg_sum = rest * (levels.white[c] + levels.black[c]);
        out.pixels[i + c] = ClampByte(
            (black_img.pixels[i + c] + white_img.pixels[i + c] - bg_sum) * inv);
      }
      out.pixels[i + 3] = ClampByte(a);
    }
  }
  return out;
}

void SplitIconsAndTaskbar(const RgbaImage& full, const RECT& bounds,
                          const std::vector<RECT>& screen_taskbars,
                          RgbaImage* out_icons, RgbaImage* out_taskbar) {
  *out_icons = full;
  *out_taskbar = RgbaImage(full.width, full.height);

  RECT img_rc = {0, 0, static_cast<LONG>(full.width), static_cast<LONG>(full.height)};
  for (std::size_t i = 0; i < screen_taskbars.size(); ++i) {
    RECT local;
    local.left = screen_taskbars[i].left - bounds.left;
    local.top = screen_taskbars[i].top - bounds.top;
    local.right = screen_taskbars[i].right - bounds.left;
    local.bottom = screen_taskbars[i].bottom - bounds.top;
    RECT inter;
    if (!::IntersectRect(&inter, &local, &img_rc)) continue;
    for (LONG y = inter.top; y < inter.bottom; ++y) {
      for (LONG x = inter.left; x < inter.right; ++x) {
        const std::size_t off =
            (static_cast<std::size_t>(y) * full.width + static_cast<std::size_t>(x)) * 4;
        for (int c = 0; c < 4; ++c) {
          out_taskbar->pixels[off + c] = full.pixels[off + c];
          out_icons->pixels[off + c] = 0;
        }
      }
    }
  }
}

struct EnumDefViewData {
  HWND host;
  HWND def_view;
};

BOOL CALLBACK EnumDefViewProc(HWND hwnd, LPARAM param) {
  EnumDefViewData* data = reinterpret_cast<EnumDefViewData*>(param);
  HWND dv = ::FindWindowExW(hwnd, 0, L"SHELLDLL_DefView", 0);
  if (dv) {
    data->host = hwnd;
    data->def_view = dv;
    return FALSE;
  }
  return TRUE;
}

HWND FindShellDefView(HWND progman, HWND* out_host) {
  HWND dv = ::FindWindowExW(progman, 0, L"SHELLDLL_DefView", 0);
  if (dv) {
    if (out_host) *out_host = progman;
    return dv;
  }
  EnumDefViewData data = {0, 0};
  ::EnumWindows(&EnumDefViewProc, reinterpret_cast<LPARAM>(&data));
  if (out_host) *out_host = data.host;
  return data.def_view;
}

// Wallpaper Engine renders into its own layer (often a WorkerW child or a NOACTIVATE top-level window).
// It survives window minimization and repaints over any solid backdrop, so hide the layer for the capture.
struct ProcessEntryWCompat {
  DWORD dwSize, cntUsage, th32ProcessID;
  ULONG_PTR th32DefaultHeapID;
  DWORD th32ModuleID, cntThreads, th32ParentProcessID;
  LONG pcPriClassBase;
  DWORD dwFlags;
  wchar_t szExeFile[260];
};

std::wstring LowerCopy(const std::wstring& text) {
  std::wstring out(text);
  for (std::size_t i = 0; i < out.size(); ++i)
    if (out[i] >= L'A' && out[i] <= L'Z') out[i] += L'a' - L'A';
  return out;
}

std::vector<DWORD> WallpaperEnginePids() {
  std::vector<DWORD> pids;
  DynamicLibrary kernel;
  if (!kernel.Open("kernel32.dll")) return pids;
  typedef HANDLE(WINAPI* FnSnapshot)(DWORD, DWORD);
  typedef BOOL(WINAPI* FnFirst)(HANDLE, ProcessEntryWCompat*);
  typedef BOOL(WINAPI* FnNext)(HANDLE, ProcessEntryWCompat*);
  FnSnapshot snapshot = kernel.ProcAs<FnSnapshot>("CreateToolhelp32Snapshot");
  FnFirst first = kernel.ProcAs<FnFirst>("Process32FirstW");
  FnNext next = kernel.ProcAs<FnNext>("Process32NextW");
  if (!snapshot || !first || !next) return pids;
  HANDLE handle = snapshot(0x2, 0);
  if (handle == INVALID_HANDLE_VALUE) return pids;
  ProcessEntryWCompat entry;
  ZeroMemory(&entry, sizeof(entry));
  entry.dwSize = sizeof(entry);
  if (first(handle, &entry)) {
    do {
      const std::wstring name = LowerCopy(std::wstring(entry.szExeFile));
      if (name.find(L"wallpaper") != std::wstring::npos)
        pids.push_back(entry.th32ProcessID);
    } while (next(handle, &entry));
  }
  ::CloseHandle(handle);
  return pids;
}

struct WallpaperEnumCtx {
  std::vector<DWORD> pids;
  std::vector<HWND> found;
};

BOOL CALLBACK EnumWallpaperProc(HWND hwnd, LPARAM param) {
  WallpaperEnumCtx* ctx = reinterpret_cast<WallpaperEnumCtx*>(param);
  if (std::find(ctx->found.begin(), ctx->found.end(), hwnd) != ctx->found.end())
    return TRUE;
  wchar_t cls[128] = {0};
  ::GetClassNameW(hwnd, cls, 128);
  const std::wstring name = LowerCopy(std::wstring(cls));
  bool match = name.find(L"wallpaper") != std::wstring::npos;
  if (!match) {
    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    match = std::find(ctx->pids.begin(), ctx->pids.end(), pid) != ctx->pids.end();
  }
  if (match) ctx->found.push_back(hwnd);
  return TRUE;
}

int HideWallpaperEngineWindows(std::vector<HWND>* hidden) {
  WallpaperEnumCtx ctx;
  ctx.pids = WallpaperEnginePids();
  if (ctx.pids.empty()) return 0;
  ::EnumWindows(&EnumWallpaperProc, reinterpret_cast<LPARAM>(&ctx));
  HWND progman = ::FindWindowW(L"Progman", 0);
  if (progman) ::EnumChildWindows(progman, &EnumWallpaperProc,
                                  reinterpret_cast<LPARAM>(&ctx));
  HWND worker = 0;
  while ((worker = ::FindWindowExW(0, worker, L"WorkerW", 0)) != 0)
    ::EnumChildWindows(worker, &EnumWallpaperProc,
                       reinterpret_cast<LPARAM>(&ctx));
  for (std::size_t i = 0; i < ctx.found.size(); ++i) {
    const HWND hwnd = ctx.found[i];
    if (!::IsWindow(hwnd) || !::IsWindowVisible(hwnd)) continue;
    ::ShowWindow(hwnd, SW_HIDE);
    hidden->push_back(hwnd);
  }
  return static_cast<int>(hidden->size());
}

void RestoreWallpaperEngineWindows(const std::vector<HWND>& hidden) {
  for (std::size_t i = hidden.size(); i > 0; --i) {
    if (::IsWindow(hidden[i - 1])) ::ShowWindow(hidden[i - 1], SW_SHOWNA);
  }
}

// An empty visible sibling WorkerW (Win11 24H2+) can cover the backdrop and destroy the matting.
bool EnsureCleanDesktop() {
  HWND progman = ::FindWindowW(L"Progman", 0);
  if (!progman) return false;
  HWND host = 0;
  FindShellDefView(progman, &host);
  if (!host || host == progman) return false;
  HWND sibling = ::FindWindowExW(0, host, L"WorkerW", 0);
  if (!sibling || sibling == progman) return false;
  if (::FindWindowExW(sibling, 0, 0, 0)) return false;
  if (!::IsWindowVisible(sibling)) return false;
  ::ShowWindow(sibling, SW_HIDE);
  return true;
}

// When called on the UI thread, pump messages during waits so the backdrop WM_PAINT / DWM flush runs.
void PumpFor(DWORD ms) {
  const DWORD start = ::GetTickCount();
  MSG msg;
  while (::GetTickCount() - start < ms) {
    while (::PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
    ::Sleep(10);
  }
}

COLORREF g_backdrop_color = RGB(255, 255, 255);

LRESULT CALLBACK BackdropWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_ERASEBKGND) return 1;
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = ::BeginPaint(hwnd, &ps);
    RECT rc;
    if (::GetClientRect(hwnd, &rc)) {
      HBRUSH br = ::CreateSolidBrush(g_backdrop_color);
      ::FillRect(dc, &rc, br);
      ::DeleteObject(br);
    }
    ::EndPaint(hwnd, &ps);
    return 0;
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

HWND FindDesktopListView(HWND progman, HWND* out_def_view);

struct BackdropController {
  HWND hwnd;
  HWND progman;
  HWND def_view;
  HWND target_parent;
  HWND child_workerw;
  bool raised_progman;
  const DwmApi* dwm;

  explicit BackdropController(const DwmApi* d)
      : hwnd(0), progman(0), def_view(0), target_parent(0), child_workerw(0),
        raised_progman(false), dwm(d) {}

  void RedrawTaskbars() const {
    const UINT flags = RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW;
    HWND tray = ::FindWindowW(L"Shell_TrayWnd", 0);
    if (tray) ::RedrawWindow(tray, 0, 0, flags);
  }

  bool ShowBehindIcons(const RECT& bounds, COLORREF color) {
    if (!dwm || !dwm->CompositionActive()) return false;
    progman = ::FindWindowW(L"Progman", 0);
    if (!progman) return false;

    DWORD_PTR res = 0;
    ::SendMessageTimeoutW(progman, kWmSpawnWorker, 0xD, 0x1, SMTO_NORMAL, 1000, &res);
    ::SendMessageTimeoutW(progman, kWmSpawnWorker, 0, 0, SMTO_NORMAL, 1000, &res);

    HWND host = 0;
    def_view = FindShellDefView(progman, &host);
    if (!def_view) return false;

    child_workerw = ::FindWindowExW(progman, 0, L"WorkerW", 0);
    HWND sibling_workerw = ::FindWindowExW(0, host, L"WorkerW", 0);
    raised_progman = (host == progman);
    if (!raised_progman && !sibling_workerw) return false;

    target_parent = raised_progman ? progman : sibling_workerw;
    if (!raised_progman) ::ShowWindow(target_parent, SW_SHOWNA);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &BackdropWndProc;
    wc.hInstance = ::GetModuleHandleW(0);
    wc.lpszClassName = L"CEA_DesktopBackdrop_W";
    ::RegisterClassExW(&wc);

    g_backdrop_color = color;
    const int w = bounds.right - bounds.left;
    const int h = bounds.bottom - bounds.top;
    DWORD ex = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

    hwnd = ::CreateWindowExW(ex, L"CEA_DesktopBackdrop_W", L"", WS_POPUP,
                             bounds.left, bounds.top, w > 1 ? w - 1 : 1,
                             h > 1 ? h - 1 : 1, 0, 0, wc.hInstance, 0);
    if (!hwnd) return false;

    LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    style = (style & ~static_cast<LONG_PTR>(WS_POPUP)) | WS_CHILD |
            WS_CLIPSIBLINGS | WS_VISIBLE;
    ::SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    ::SetParent(hwnd, target_parent);

    if (raised_progman) {
      LONG_PTR check_ex = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
      ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, check_ex | WS_EX_LAYERED);
      check_ex = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
      if ((check_ex & WS_EX_LAYERED) == 0) {
        Close();
        return false;
      }
      DynamicLibrary user32;
      if (user32.Open("user32.dll")) {
        FnSetLayeredWindowAttributes set_lwa =
            user32.ProcAs<FnSetLayeredWindowAttributes>(
                "SetLayeredWindowAttributes");
        if (set_lwa) set_lwa(hwnd, 0, 255, LWA_ALPHA);
      }
    }

    RECT parent_rc;
    int rel_x = 0;
    int rel_y = 0;
    if (::GetWindowRect(target_parent, &parent_rc)) {
      rel_x = bounds.left - parent_rc.left;
      rel_y = bounds.top - parent_rc.top;
    }

    HWND insert_after = raised_progman ? def_view : HWND_TOP;
    ::SetWindowPos(hwnd, insert_after, rel_x, rel_y, w > 1 ? w - 1 : 1,
                   h > 1 ? h - 1 : 1, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ::SetWindowPos(hwnd, insert_after, rel_x, rel_y, w, h,
                   SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);

    if (raised_progman && child_workerw) {
      ::SetWindowPos(child_workerw, hwnd, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    ::ShowWindow(hwnd, SW_SHOWNA);
    SetColor(color);
    return true;
  }

  // Win2000/XP have no DWM: a solid-colour WS_CHILD window below SHELLDLL_DefView replaces the visible background.
  // mode 0 = child of SHELLDLL_DefView; mode 1 = child of the Progman/WorkerW host. Try both, shells differ.
  bool ShowBehindIconsClassic(const RECT& bounds, COLORREF color, int mode) {
    progman = ::FindWindowW(L"Progman", 0);
    if (!progman) return false;
    HWND host = 0;
    def_view = FindShellDefView(progman, &host);
    if (!def_view) return false;
    HWND list_view = FindDesktopListView(progman, &def_view);
    target_parent = (mode == 0 && def_view) ? def_view
                                            : (host ? host : progman);
    HWND insert_after = (mode == 0 && list_view) ? list_view : def_view;
    raised_progman = true;
    child_workerw = 0;

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &BackdropWndProc;
    wc.hInstance = ::GetModuleHandleW(0);
    wc.lpszClassName = L"CEA_DesktopBackdrop_W";
    ::RegisterClassExW(&wc);

    g_backdrop_color = color;
    const int w = bounds.right - bounds.left;
    const int h = bounds.bottom - bounds.top;
    hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                             L"CEA_DesktopBackdrop_W", L"",
                             WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
                             0, 0, w, h, target_parent, 0, wc.hInstance, 0);
    if (!hwnd) return false;

    RECT parent_rc;
    int rel_x = 0, rel_y = 0;
    if (::GetWindowRect(target_parent, &parent_rc)) {
      rel_x = bounds.left - parent_rc.left;
      rel_y = bounds.top - parent_rc.top;
    }
    ::SetWindowPos(hwnd, insert_after, rel_x, rel_y, w, h,
                   SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    ::ShowWindow(hwnd, SW_SHOWNA);
    SetColor(color);
    return true;
  }

  void SetColor(COLORREF color) const {
    if (!hwnd) return;
    g_backdrop_color = color;
    ::RedrawWindow(hwnd, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ::UpdateWindow(hwnd);
    if (raised_progman && child_workerw) {
      ::SetWindowPos(child_workerw, hwnd, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    ::GdiFlush();
    if (dwm) dwm->TryFlush();
    RedrawTaskbars();
  }

  void Close() {
    if (hwnd) {
      ::ShowWindow(hwnd, SW_HIDE);
      ::SetParent(hwnd, 0);
      ::DestroyWindow(hwnd);
      hwnd = 0;
    }
    if (!raised_progman && target_parent && target_parent != progman &&
        ::IsWindow(target_parent)) {
      if (!::FindWindowExW(target_parent, 0, 0, 0)) {
        ::ShowWindow(target_parent, SW_HIDE);
      }
    }
    const UINT rdw = RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                     RDW_UPDATENOW | RDW_FRAME;
    if (child_workerw && ::IsWindow(child_workerw)) {
      ::RedrawWindow(child_workerw, 0, 0, rdw);
    }
    if (progman && ::IsWindow(progman)) {
      ::RedrawWindow(progman, 0, 0, rdw);
    }
    ::InvalidateRect(0, 0, TRUE);
    RedrawTaskbars();
    if (dwm) dwm->TryFlush();
  }
};

const UINT kLvmGetBkColor = 0x1000;
const UINT kLvmSetBkColor = 0x1001;
const UINT kLvmGetTextBkColor = 0x1025;
const UINT kLvmSetTextBkColor = 0x1026;
const UINT kLvmSetExtendedStyle = 0x1036;
const UINT kLvmGetExtendedStyle = 0x1037;
const DWORD kLvsExTransparentBkgnd = 0x00400000;
const DWORD kLvsExTransparentShadowText = 0x00800000;
const COLORREF kClrNone = 0xFFFFFFFF;

DWORD SendLvm(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, DWORD fallback) {
  DWORD_PTR res = 0;
  if (!::SendMessageTimeoutW(hwnd, msg, wp, lp,
                             SMTO_ABORTIFHUNG | SMTO_NORMAL, 1000, &res)) {
    return fallback;
  }
  return static_cast<DWORD>(res);
}

HWND FindDesktopListView(HWND progman, HWND* out_def_view) {
  HWND host = 0;
  HWND def_view = FindShellDefView(progman, &host);
  if (out_def_view) *out_def_view = def_view;
  if (!def_view) return 0;
  HWND list_view = ::FindWindowExW(def_view, 0, L"SysListView32", 0);
  if (list_view) return list_view;
  HWND child = ::FindWindowExW(def_view, 0, 0, 0);
  while (child) {
    HWND nested = ::FindWindowExW(child, 0, L"SysListView32", 0);
    if (nested) return nested;
    child = ::FindWindowExW(def_view, child, 0, 0);
  }
  return 0;
}

struct ListViewBackdrop {
  HWND list_view;
  HWND def_view;
  COLORREF orig_bk;
  COLORREF orig_text_bk;
  DWORD orig_ex_style;
  bool active;

  ListViewBackdrop()
      : list_view(0), def_view(0), orig_bk(0), orig_text_bk(0),
        orig_ex_style(0), active(false) {}

  bool Open() {
    HWND progman = ::FindWindowW(L"Progman", 0);
    if (!progman) return false;
    list_view = FindDesktopListView(progman, &def_view);
    if (!list_view) return false;
    orig_bk = SendLvm(list_view, kLvmGetBkColor, 0, 0, 0x00FFFFFF);
    orig_text_bk = SendLvm(list_view, kLvmGetTextBkColor, 0, 0, kClrNone);
    orig_ex_style = SendLvm(list_view, kLvmGetExtendedStyle, 0, 0, 0);
    // XP draws icon labels with a drop shadow only while the transparent
    // background style stays active; forcing a solid bk colour drops it.
    // Leave those shells to the classic-defview / classic-host strategies.
    if (orig_ex_style & kLvsExTransparentShadowText) return false;
    active = true;
    return true;
  }

  void Redraw() const {
    if (!active) return;
    const UINT flags = RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW |
                       RDW_ALLCHILDREN;
    ::RedrawWindow(list_view, 0, 0, flags);
    if (def_view) ::RedrawWindow(def_view, 0, 0, flags);
    ::GdiFlush();
  }

  void SetColor(COLORREF bk) const {
    if (!active) return;
    if (orig_ex_style & kLvsExTransparentBkgnd) {
      SendLvm(list_view, kLvmSetExtendedStyle, kLvsExTransparentBkgnd, 0, 0);
    }
    SendLvm(list_view, kLvmSetBkColor, 0, static_cast<LPARAM>(bk), 0);
    SendLvm(list_view, kLvmSetTextBkColor, 0,
            static_cast<LPARAM>(kClrNone), 0);
    Redraw();
  }

  void Restore() {
    if (!active) return;
    SendLvm(list_view, kLvmSetBkColor, 0, static_cast<LPARAM>(orig_bk), 0);
    SendLvm(list_view, kLvmSetTextBkColor, 0,
            static_cast<LPARAM>(orig_text_bk), 0);
    if (orig_ex_style & kLvsExTransparentBkgnd) {
      SendLvm(list_view, kLvmSetExtendedStyle, kLvsExTransparentBkgnd,
              static_cast<LPARAM>(kLvsExTransparentBkgnd), 0);
    }
    Redraw();
    active = false;
  }
};

std::wstring TempWallpaperPath(bool white) {
  wchar_t buf[MAX_PATH];
  buf[0] = L'\0';
  ::GetTempPathW(MAX_PATH, buf);
  std::wstring path(buf);
  if (!path.empty() && path[path.size() - 1] != L'\\') path += L'\\';
  path += white ? L"CEA_w2k_white.bmp" : L"CEA_w2k_black.bmp";
  return path;
}

bool WriteSolidBmp(const std::wstring& path, COLORREF color,
                   int size_w = 0, int size_h = 0) {
  const int w = size_w > 0 ? size_w : 8;
  const int h = size_h > 0 ? size_h : 8;
  const DWORD stride = ((w * 3 + 3) / 4) * 4;
  const DWORD pixels_size = stride * h;
  std::vector<unsigned char> data(14 + 40 + pixels_size, 0);
  data[0] = 'B'; data[1] = 'M';
  const DWORD total = static_cast<DWORD>(data.size());
  for (int i = 0; i < 4; ++i) data[2 + i] =
      static_cast<unsigned char>((total >> (8 * i)) & 0xFF);
  for (int i = 0; i < 4; ++i) data[10 + i] =
      static_cast<unsigned char>(((14 + 40) >> (8 * i)) & 0xFF);
  for (int i = 0; i < 4; ++i) data[14 + i] =
      static_cast<unsigned char>((40 >> (8 * i)) & 0xFF);
  for (int i = 0; i < 4; ++i) data[18 + i] =
      static_cast<unsigned char>((w >> (8 * i)) & 0xFF);
  for (int i = 0; i < 4; ++i) data[22 + i] =
      static_cast<unsigned char>((h >> (8 * i)) & 0xFF);
  data[26] = 1;
  data[28] = 24;
  for (int i = 0; i < 4; ++i) data[34 + i] =
      static_cast<unsigned char>((pixels_size >> (8 * i)) & 0xFF);
  const unsigned char b = static_cast<unsigned char>(GetBValue(color));
  const unsigned char g = static_cast<unsigned char>(GetGValue(color));
  const unsigned char r = static_cast<unsigned char>(GetRValue(color));
  for (int y = 0; y < h; ++y) {
    const std::size_t row = 14 + 40 + static_cast<std::size_t>(y) * stride;
    for (int x = 0; x < w; ++x) {
      data[row + x * 3 + 0] = b;
      data[row + x * 3 + 1] = g;
      data[row + x * 3 + 2] = r;
    }
  }
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const BOOL ok = ::WriteFile(file, &data[0], total, &written, 0);
  ::CloseHandle(file);
  return ok && written == total;
}

std::wstring TempFullBmpWallpaperPath(bool white) {
  wchar_t buf[MAX_PATH];
  buf[0] = L'\0';
  ::GetTempPathW(MAX_PATH, buf);
  std::wstring path(buf);
  if (!path.empty() && path[path.size() - 1] != L'\\') path += L'\\';
  path += white ? L"CEA_xp_white_full.bmp" : L"CEA_xp_black_full.bmp";
  return path;
}

// Full-screen BMP wallpapers use SPI_SETDESKWALLPAPER directly. Active Desktop
// is only a fallback for restoring a non-BMP wallpaper. CoInitialize is optional.
const GUID kClsidActiveDesktop = {
    0x75048700UL, 0xEF1F, 0x11D0,
    {0x98, 0x88, 0x00, 0x60, 0x97, 0xDE, 0xAC, 0xF9}};
const GUID kIidActiveDesktop = {
    0xF490EB00UL, 0x1240, 0x11D1,
    {0x98, 0x88, 0x00, 0x60, 0x97, 0xDE, 0xAC, 0xF9}};

// Minimal IActiveDesktop vtable avoids SDK-version guards around shlobj.h.
struct ActiveDesktopVtbl;
struct ActiveDesktop {
  ActiveDesktopVtbl* vtbl;
};
struct ActiveDesktopVtbl {
  HRESULT(__stdcall* QueryInterface)(ActiveDesktop*, const GUID&, void**);
  unsigned long(__stdcall* AddRef)(ActiveDesktop*);
  unsigned long(__stdcall* Release)(ActiveDesktop*);
  HRESULT(__stdcall* ApplyChanges)(ActiveDesktop*, DWORD);
  HRESULT(__stdcall* GetWallpaper)(ActiveDesktop*, wchar_t*, UINT, DWORD);
  HRESULT(__stdcall* SetWallpaper)(ActiveDesktop*, const wchar_t*, DWORD);
};

bool SetActiveDesktopWallpaper(const std::wstring& path) {
  if (path.empty()) return false;
  HRESULT hr = ::CoInitializeEx(0, 0x2);  // COINIT_APARTMENTTHREADED
  const bool owned = SUCCEEDED(hr);
  ActiveDesktop* desktop = 0;
  hr = ::CoCreateInstance(kClsidActiveDesktop, 0, CLSCTX_INPROC_SERVER,
                           kIidActiveDesktop,
                           reinterpret_cast<void**>(&desktop));
  bool ok = false;
  if (SUCCEEDED(hr) && desktop && desktop->vtbl) {
    ok = SUCCEEDED(desktop->vtbl->SetWallpaper(desktop, path.c_str(), 0)) &&
         SUCCEEDED(desktop->vtbl->ApplyChanges(desktop, 0x7 | 0x8));
    desktop->vtbl->Release(desktop);
  }
  if (owned) ::CoUninitialize();
  return ok;
}

bool SetWallpaperFile(const std::wstring& path, bool* active_desktop) {
  if (path.empty()) return false;
  const BOOL spi = ::SystemParametersInfoW(
      SPI_SETDESKWALLPAPER, 0, const_cast<wchar_t*>(path.c_str()),
      SPIF_SENDCHANGE);
  wchar_t current[MAX_PATH * 2];
  current[0] = L'\0';
  ::SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH * 2, current, 0);
  bool matches = false;
  if (current[0]) {
    std::wstring a(path), b(current);
    const auto lower = [](wchar_t c) {
      return static_cast<wchar_t>(::towlower(c));
    };
    std::transform(a.begin(), a.end(), a.begin(), lower);
    std::transform(b.begin(), b.end(), b.begin(), lower);
    matches = a == b;
  }
  if (matches) return spi != FALSE;
  const bool ad = SetActiveDesktopWallpaper(path);
  if (ad && active_desktop) *active_desktop = true;
  return spi != FALSE || ad;
}

struct WallpaperBackup {
  std::wstring orig_path;
  DWORD orig_color;
  bool active;
  bool used_active_desktop;

  WallpaperBackup() : orig_color(0), active(false), used_active_desktop(false) {}

  void Capture() {
    wchar_t buf[MAX_PATH * 2];
    buf[0] = L'\0';
    ::SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH * 2, buf, 0);
    orig_path = buf;
    orig_color = ::GetSysColor(COLOR_DESKTOP);
    active = true;
  }

  void SetSolidColor(COLORREF color) {
    int elem = COLOR_DESKTOP;
    ::SetSysColors(1, &elem, &color);
    const std::wstring file = TempWallpaperPath(GetRValue(color) > 127);
    if (WriteSolidBmp(file, color)) {
      ::SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0,
                              const_cast<wchar_t*>(file.c_str()),
                              SPIF_SENDCHANGE);
    } else {
      ::SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0,
                              const_cast<wchar_t*>(L""), SPIF_SENDCHANGE);
    }
  }

  // Full-screen BMPs need no Active Desktop, so XP keeps drawing icon label
  // shadows while the two calibration backdrops are active.
  void SetSolidFullBmp(COLORREF color) {
    const std::wstring file = TempFullBmpWallpaperPath(GetRValue(color) > 127);
    const int w = ::GetSystemMetrics(SM_CXSCREEN);
    const int h = ::GetSystemMetrics(SM_CYSCREEN);
    if (WriteSolidBmp(file, color, w, h))
      SetWallpaperFile(file, &used_active_desktop);
  }

  void Restore() {
    if (!active) return;
    if (used_active_desktop) SetActiveDesktopWallpaper(orig_path);
    ::SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0,
                            const_cast<wchar_t*>(orig_path.c_str()),
                            SPIF_SENDCHANGE);
    int elem = COLOR_DESKTOP;
    ::SetSysColors(1, &elem, &orig_color);
    ::DeleteFileW(TempWallpaperPath(true).c_str());
    ::DeleteFileW(TempWallpaperPath(false).c_str());
    ::DeleteFileW(TempFullBmpWallpaperPath(true).c_str());
    ::DeleteFileW(TempFullBmpWallpaperPath(false).c_str());
    active = false;
    used_active_desktop = false;
  }
};

int MeanRgbSum(const RgbaImage& image) {
  if (image.Empty()) return -1;
  const std::size_t step = image.pixels.size() / 4 > 4096
      ? (image.pixels.size() / 4 / 4096) * 4 : 4;
  double total = 0;
  std::size_t samples = 0;
  for (std::size_t i = 0; i + 3 < image.pixels.size(); i += step) {
    total += image.pixels[i] + image.pixels[i + 1] + image.pixels[i + 2];
    ++samples;
  }
  return samples ? static_cast<int>(total / samples) : -1;
}

unsigned int CountChangedPixels(const RgbaImage& a, const RgbaImage& b) {
  if (a.width != b.width || a.height != b.height || a.Empty()) return 0;
  unsigned int changed = 0;
  for (std::size_t i = 0; i + 3 < a.pixels.size(); i += 4) {
    const int d = static_cast<int>(a.pixels[i]) - b.pixels[i] +
                  static_cast<int>(a.pixels[i + 1]) - b.pixels[i + 1] +
                  static_cast<int>(a.pixels[i + 2]) - b.pixels[i + 2];
    if (d > 45 || d < -45) ++changed;
  }
  return changed;
}

RgbaImage BinaryIconMatting(const RgbaImage& background,
                            const RgbaImage& foreground) {
  RgbaImage out(foreground.width, foreground.height);
  for (std::size_t i = 0; i + 3 < out.pixels.size(); i += 4) {
    const int d =
        static_cast<int>(foreground.pixels[i]) - background.pixels[i] +
        static_cast<int>(foreground.pixels[i + 1]) - background.pixels[i + 1] +
        static_cast<int>(foreground.pixels[i + 2]) - background.pixels[i + 2];
    if (d > 24 || d < -24) {
      out.pixels[i + 0] = foreground.pixels[i + 0];
      out.pixels[i + 1] = foreground.pixels[i + 1];
      out.pixels[i + 2] = foreground.pixels[i + 2];
      out.pixels[i + 3] = 255;
    }
  }
  return out;
}

// Last resort: hide the icon list view, grab the bare wallpaper, show it again and treat changed pixels as opaque icons.
// Needs nothing from DWM, the wallpaper API or the shell z-order.
bool ToggleIconLayer(const RECT& bounds, const std::vector<RECT>& taskbars,
                     HWND target, HWND progman, const char* layer,
                     RgbaImage* out, std::string* diagnostic) {
  RgbaImage foreground;
  if (!CaptureBoundsToRgba(bounds, &foreground)) return false;

  ::ShowWindow(target, SW_HIDE);
  const UINT rdw = RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN;
  HWND parent = ::GetParent(target);
  if (parent) ::RedrawWindow(parent, 0, 0, rdw);
  ::RedrawWindow(progman, 0, 0, rdw);
  PumpFor(650);
  RgbaImage background;
  const bool ok = CaptureBoundsToRgba(bounds, &background);
  ::ShowWindow(target, SW_SHOW);
  ::RedrawWindow(progman, 0, 0, rdw);
  PumpFor(300);
  if (!ok) return false;
  const unsigned int changed = CountChangedPixels(foreground, background);
  const std::size_t total =
      static_cast<std::size_t>(foreground.width) * foreground.height;
  if (changed < 64 || changed > total * 7 / 10) {
    if (diagnostic) {
      char buf[128];
      std::snprintf(buf, sizeof(buf), "%s toggle diff unusable (%u px); ",
                    layer, changed);
      diagnostic->append(buf);
    }
    return false;
  }
  *out = BinaryIconMatting(background, foreground);
  RECT img_rc = {0, 0, static_cast<LONG>(out->width),
                 static_cast<LONG>(out->height)};
  for (std::size_t i = 0; i < taskbars.size(); ++i) {
    RECT local;
    local.left = taskbars[i].left - bounds.left;
    local.top = taskbars[i].top - bounds.top;
    local.right = taskbars[i].right - bounds.left;
    local.bottom = taskbars[i].bottom - bounds.top;
    RECT inter;
    if (!::IntersectRect(&inter, &local, &img_rc)) continue;
    for (LONG y = inter.top; y < inter.bottom; ++y) {
      for (LONG x = inter.left; x < inter.right; ++x) {
        const std::size_t off =
            (static_cast<std::size_t>(y) * out->width + x) * 4;
        for (int c = 0; c < 3; ++c) out->pixels[off + c] = foreground.pixels[off + c];
        out->pixels[off + 3] = 255;
      }
    }
  }
  if (diagnostic) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "binary %s fallback (%u px); ",
                  layer, changed);
    diagnostic->append(buf);
  }
  return true;
}

bool CaptureByHidingIcons(const RECT& bounds,
                          const std::vector<RECT>& taskbars,
                          RgbaImage* out, std::string* diagnostic) {
  HWND progman = ::FindWindowW(L"Progman", 0);
  if (!progman) return false;
  HWND def_view = 0;
  HWND list_view = FindDesktopListView(progman, &def_view);
  if (!list_view && !def_view) return false;
  if (list_view && ToggleIconLayer(bounds, taskbars, list_view, progman,
                                  "listview", out, diagnostic)) return true;
  if (def_view && ToggleIconLayer(bounds, taskbars, def_view, progman,
                                  "defview", out, diagnostic)) return true;
  return false;
}

struct BackdropStrategy {
  const char* name;
  DWORD settle_ms;
  std::function<bool()> begin;
  std::function<void(COLORREF)> color;
  std::function<void()> end;
};

}

Status CaptureDesktopIconsTransparent(const std::string& output_dir,
                                      const std::string& base_name,
                                      bool all_screens,
                                      int delay_ms,
                                      DesktopIconCaptureResult* out_result,
                                      std::string* diagnostic,
                                      bool split_icons_and_taskbar,
                                      bool wallpaper_engine_compat,
                                      bool desktop_text_shadow) {
  if (delay_ms < 100) delay_ms = 400;
  const RECT bounds = GetCaptureBounds(all_screens);
  if (bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
    if (diagnostic) *diagnostic = "invalid capture bounds";
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  const bool cleaned = EnsureCleanDesktop();
  if (cleaned && diagnostic) diagnostic->append("cleaned empty WorkerW; ");
  std::vector<HWND> wallpaper_windows;
  const int hidden_wallpapers = wallpaper_engine_compat
      ? HideWallpaperEngineWindows(&wallpaper_windows) : 0;
  if (hidden_wallpapers > 0 && diagnostic) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "hid %d Wallpaper Engine layer(s); ",
                  hidden_wallpapers);
    diagnostic->append(buf);
  }

  DwmApi dwm;
  std::vector<RecordedWindow> minimized;
  MinimizeAllTopLevel(&minimized, dwm);
  PumpFor(450);
  WaitForDesktopClear(minimized, dwm, 1500);

  const std::vector<RECT> taskbars = CollectTaskbarRects();

  BackdropController backdrop(&dwm);
  ListViewBackdrop list_view;
  WallpaperBackup wallpaper;
  RgbaImage white_shot;
  RgbaImage black_shot;
  BackdropLevels accepted_levels;
  bool used_overlay = false;
  bool cap_ok = false;
  RgbaImage full;

  // Ordered from the most faithful matting to the most invasive fallback; each strategy owns a white/black pair.
  std::vector<BackdropStrategy> strategies;
  auto Add = [&](const char* name, DWORD settle, std::function<bool()> begin,
                 std::function<void(COLORREF)> color,
                 std::function<void()> end) {
    BackdropStrategy s = {name, settle, begin, color, end};
    strategies.push_back(s);
  };
  // XP draws icon label shadows only over a real wallpaper. Hijack it with
  // screen-sized pure white/black BMPs first and restore everything before leaving.
  if (desktop_text_shadow) {
    Add("wallpaper-bmp", 1800,
        [&]() {
          wallpaper.Capture();
          wallpaper.SetSolidFullBmp(RGB(255, 255, 255));
          return true;
        },
        [&](COLORREF c) { wallpaper.SetSolidFullBmp(c); },
        [&]() { wallpaper.Restore(); PumpFor(400); });
  }
  Add("overlay", static_cast<DWORD>(delay_ms),
      [&]() { return backdrop.ShowBehindIcons(bounds, RGB(255, 255, 255)); },
      [&](COLORREF c) { backdrop.SetColor(c); },
      [&]() { backdrop.Close(); });
  Add("listview-bkcolor", 600,
      [&]() { return list_view.Open(); },
      [&](COLORREF c) { list_view.SetColor(c); },
      [&]() { list_view.Restore(); });
  Add("classic-defview", 600,
      [&]() {
        return backdrop.ShowBehindIconsClassic(bounds, RGB(255, 255, 255), 0);
      },
      [&](COLORREF c) { backdrop.SetColor(c); },
      [&]() { backdrop.Close(); });
  Add("classic-host", 600,
      [&]() {
        return backdrop.ShowBehindIconsClassic(bounds, RGB(255, 255, 255), 1);
      },
      [&](COLORREF c) { backdrop.SetColor(c); },
      [&]() { backdrop.Close(); });
  Add("wallpaper", 1300,
      [&]() {
        wallpaper.Capture();
        wallpaper.SetSolidColor(RGB(255, 255, 255));
        return true;
      },
      [&](COLORREF c) { wallpaper.SetSolidColor(c); },
      [&]() { wallpaper.Restore(); PumpFor(250); });

  bool stats_reported = false;
  // A slow VM can show the backdrop only partially on the first grab; retry with a longer settle and accept only full coverage.
  const int kMinCoverage = 75;
  for (std::size_t i = 0; i < strategies.size() && !cap_ok; ++i) {
    const BackdropStrategy& s = strategies[i];
    if (!s.begin()) {
      if (diagnostic) {
        diagnostic->append(s.name);
        diagnostic->append(" unavailable; ");
      }
      s.end();
      continue;
    }
    int coverage = 0;
    BackdropLevels levels;
    for (int attempt = 0; attempt < 3 && !cap_ok; ++attempt) {
      const DWORD scaled = s.settle_ms * (attempt + 1);
      const DWORD settle = scaled > 1200 ? 1200 : scaled;
      s.color(RGB(255, 255, 255));
      PumpFor(settle);
      RgbaImage w, b;
      const bool w_ok = CaptureBoundsToRgba(bounds, &w);
      if (w_ok && !stats_reported) {
        stats_reported = true;
        if (diagnostic) {
          char buf[96];
          std::snprintf(buf, sizeof(buf), "grab %ux%u mean=%d; ", w.width,
                        w.height, MeanRgbSum(w));
          diagnostic->append(buf);
        }
      }
      s.color(RGB(0, 0, 0));
      PumpFor(settle);
      const bool b_ok = CaptureBoundsToRgba(bounds, &b);
      coverage = (w_ok && b_ok) ? BackdropCoverage(w, b) : 0;
      levels = (w_ok && b_ok) ? CalibrateBackdrop(w, b) : BackdropLevels();
      if (w_ok && b_ok && coverage >= kMinCoverage && levels.valid) {
        white_shot = w;
        black_shot = b;
        accepted_levels = levels;
        cap_ok = true;
      }
      if (!w_ok || !b_ok || coverage == 0) break;
    }
    s.end();
    if (cap_ok) {
      const std::string used = s.name;
      used_overlay = used != "wallpaper" && used != "wallpaper-bmp";
      if (diagnostic) {
        char buf[192];
        std::snprintf(buf, sizeof(buf),
                      "%s backdrop ok (%d%% cover, white=(%d,%d,%d) "
                      "black=(%d,%d,%d) delta=%.0f); ",
                      s.name, coverage,
                      static_cast<int>(accepted_levels.white[0]),
                      static_cast<int>(accepted_levels.white[1]),
                      static_cast<int>(accepted_levels.white[2]),
                      static_cast<int>(accepted_levels.black[0]),
                      static_cast<int>(accepted_levels.black[1]),
                      static_cast<int>(accepted_levels.black[2]),
                      accepted_levels.delta_sum);
        diagnostic->append(buf);
      }
    } else if (diagnostic) {
      char buf[128];
      std::snprintf(buf, sizeof(buf), "%s backdrop %s (%d%% cover); ", s.name,
                    coverage > 0 ? "partial" : "ignored", coverage);
      diagnostic->append(buf);
    }
  }

  bool produced = cap_ok;
  if (produced) {
    full = ComputeDifferenceMatting(white_shot, black_shot, kNoiseFloor,
                                    accepted_levels);
  } else {
    used_overlay = false;
    produced = CaptureByHidingIcons(bounds, taskbars, &full, diagnostic);
  }
  RestoreWallpaperEngineWindows(wallpaper_windows);
  RestoreAllTopLevel(minimized);

  if (!produced || full.Empty()) {
    if (diagnostic) {
      if (!diagnostic->empty() && diagnostic->at(diagnostic->size() - 1) != ' ')
        diagnostic->append("; ");
      diagnostic->append("dual-background and icon-toggle capture failed");
    }
    return Status::Error(keys::kLogErrorCaptureFailed);
  }
  RgbaImage icons;
  RgbaImage taskbar;
  SplitIconsAndTaskbar(full, bounds, taskbars, &icons, &taskbar);

  const std::string stem = base_name.empty() ? "capture" : base_name;
  // Desktop is owned by explorer.exe, so it belongs in the Explorer category.
  const std::string dir = CategorizedDir(output_dir, kCategoryExplorer);
  const std::string full_path = JoinPath(dir, DesktopCaptureFileName(stem, "full"));
  const std::string icons_path = JoinPath(dir, DesktopCaptureFileName(stem, "icons"));
  const std::string taskbar_path =
      JoinPath(dir, DesktopCaptureFileName(stem, "taskbar"));

  std::string err;
  if (!WritePngRgba(full_path, full, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageWrite, full_path);
  }
  if (split_icons_and_taskbar &&
      !WritePngRgba(icons_path, icons, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageWrite, icons_path);
  }
  if (split_icons_and_taskbar && !taskbars.empty()) {
    WritePngRgba(taskbar_path, taskbar, &err);
  }

  if (out_result) {
    out_result->full_path = full_path;
    out_result->icons_path = split_icons_and_taskbar ? icons_path : std::string();
    out_result->taskbar_path =
        (split_icons_and_taskbar && !taskbars.empty()) ? taskbar_path
                                                      : std::string();
    out_result->used_overlay_backdrop = used_overlay;
    out_result->minimized_count = static_cast<unsigned int>(minimized.size());
  }
  return Status::Ok();
}

}
