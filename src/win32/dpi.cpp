#include "dpi.h"

#include "../core/dynamic_library.h"
#include "../core/os_version.h"
#include "../core/ui_keys.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {
namespace win32 {
namespace {


// Newer DPI APIs are resolved with LoadLibrary/GetProcAddress and degraded by OS floor: shcore (8.1+), user32 SetProcessDPIAware (Vista+), GetDeviceCaps (Win2000+).
typedef HRESULT(WINAPI* FnSetProcessDpiAwareness)(int value);
const int kProcessPerMonitorDpiAware = 2;

typedef BOOL(WINAPI* FnSetProcessDPIAware)(VOID);

// GetDpiForWindow needs Win10 1607+; static DllImport would fail on Win7/8/8.1.
typedef UINT(WINAPI* FnGetDpiForWindow)(HWND);

typedef HRESULT(WINAPI* FnGetDpiForMonitor)(HMONITOR, int, UINT*, UINT*);

unsigned int SystemDpiFromDeviceCaps() {
  HDC dc = ::CreateDCW(L"DISPLAY", 0, 0, 0);
  if (dc == 0) return 96;
  const int dpi = ::GetDeviceCaps(dc, LOGPIXELSX);
  ::DeleteDC(dc);
  return dpi > 0 ? static_cast<unsigned int>(dpi) : 96;
}

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

}

Status InitializeDpi(const std::string& mode, const OsVersion& version,
                     DpiInfo* out, std::string* diagnostic) {
  if (out == 0) return Status::Error(keys::kLogErrorGeneric);
  *out = DpiInfo();
  if (diagnostic) diagnostic->clear();

  if (mode == "off") {
    out->dpi = 96;
    out->source = "off";
    return Status::Ok();
  }

  const bool want_per_monitor =
      (mode == "permonitor") || (mode == "auto" && caps::HasPerMonitorDpiV1(version));

  if (want_per_monitor) {
    DynamicLibrary shcore;
    if (!shcore.Open("shcore.dll")) {
      Note(diagnostic, "shcore.dll unavailable");
      if (mode == "permonitor") {
        out->degraded = true;
        return Status::Error(keys::kLogErrorLoadLibrary, std::string("shcore.dll"));
      }
    } else {
      FnSetProcessDpiAwareness fn =
          shcore.ProcAs<FnSetProcessDpiAwareness>("SetProcessDpiAwareness");
      if (fn == 0) {
        Note(diagnostic, "SetProcessDpiAwareness missing");
        out->degraded = true;
        return Status::Error(keys::kLogErrorGetProcAddress,
                             std::string("SetProcessDpiAwareness"));
      }
      const HRESULT hr = fn(kProcessPerMonitorDpiAware);
      if (FAILED(hr)) {
        Note(diagnostic, "SetProcessDpiAwareness returned failure");
        out->degraded = true;
      }
      out->source = "SetProcessDpiAwareness";
      out->dpi = SystemDpiFromDeviceCaps();
      return Status::Ok();
    }
  }

  if (caps::HasSetProcessDpiAware(version) && mode != "off") {
    DynamicLibrary user32;
    if (user32.Open("user32.dll")) {
      FnSetProcessDPIAware fn = user32.ProcAs<FnSetProcessDPIAware>("SetProcessDPIAware");
      if (fn != 0) {
        fn();
        out->source = "SetProcessDPIAware";
        out->dpi = SystemDpiFromDeviceCaps();
        return Status::Ok();
      }
      Note(diagnostic, "SetProcessDPIAware missing");
      out->degraded = true;
      return Status::Error(keys::kLogErrorGetProcAddress, std::string("SetProcessDPIAware"));
    }
    Note(diagnostic, "user32.dll unavailable");
    out->degraded = true;
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("user32.dll"));
  }

  out->source = "GetDeviceCaps";
  out->dpi = SystemDpiFromDeviceCaps();
  out->degraded = true;
  return Status::Ok();
}

unsigned int QueryWindowDpi(void* hwnd, const OsVersion& version,
                            std::string* diagnostic) {
  HWND h = reinterpret_cast<HWND>(hwnd);

  if (h != 0 && caps::HasGetDpiForWindow(version)) {
    DynamicLibrary user32;
    if (user32.Open("user32.dll")) {
      FnGetDpiForWindow fn = user32.ProcAs<FnGetDpiForWindow>("GetDpiForWindow");
      if (fn != 0) {
        const UINT dpi = fn(h);
        if (dpi > 0) return static_cast<unsigned int>(dpi);
      } else {
        Note(diagnostic, "GetDpiForWindow missing");
      }
    } else {
      Note(diagnostic, "user32.dll unavailable");
    }
  }

  return SystemDpiFromDeviceCaps();
}

}
}
