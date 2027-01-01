#include "compat_api.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {
namespace reliveex {
namespace {

typedef HRESULT(WINAPI* FnDwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);
const unsigned long kDwmwaExtendedFrameBounds = 9;
typedef BOOL(WINAPI* FnSetProcessDPIAware)(VOID);

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

}

CompatApi::CompatApi()
    : pfn_dwm_get_window_attribute_(0), pfn_set_process_dpi_aware_(0) {}

void CompatApi::Probe(const OsVersion& version, std::string* diagnostic) {
  pfn_dwm_get_window_attribute_ = 0;
  pfn_set_process_dpi_aware_ = 0;
  dwmapi_.Close();
  user32_.Close();

  if (caps::HasDwm(version)) {
    if (!dwmapi_.Open("dwmapi.dll")) {
      Note(diagnostic, "dwmapi.dll unavailable (pre-Vista or DWM disabled)");
    } else {
      pfn_dwm_get_window_attribute_ =
          dwmapi_.Proc("DwmGetWindowAttribute");
      if (pfn_dwm_get_window_attribute_ == 0) {
        Note(diagnostic, "DwmGetWindowAttribute missing");
      }
    }
  }

  if (caps::HasSetProcessDpiAware(version)) {
    if (!user32_.Open("user32.dll")) {
      Note(diagnostic, "user32.dll unavailable");
    } else {
      pfn_set_process_dpi_aware_ = user32_.Proc("SetProcessDPIAware");
      if (pfn_set_process_dpi_aware_ == 0) {
        Note(diagnostic, "SetProcessDPIAware missing");
      }
    }
  }

}

bool CompatApi::GetExtendedFrameBounds(void* hwnd, CompatRect* out) const {
  if (pfn_dwm_get_window_attribute_ == 0 || hwnd == 0 || out == 0) return false;
  RECT rect;
  ZeroMemory(&rect, sizeof(rect));
  FnDwmGetWindowAttribute fn =
      reinterpret_cast<FnDwmGetWindowAttribute>(pfn_dwm_get_window_attribute_);
  const HRESULT hr = fn(reinterpret_cast<HWND>(hwnd), kDwmwaExtendedFrameBounds,
                        &rect, sizeof(rect));
  if (FAILED(hr)) return false;
  out->left = rect.left;
  out->top = rect.top;
  out->right = rect.right;
  out->bottom = rect.bottom;
  return true;
}

bool CompatApi::TrySetProcessDpiAware() const {
  if (pfn_set_process_dpi_aware_ == 0) return false;
  FnSetProcessDPIAware fn =
      reinterpret_cast<FnSetProcessDPIAware>(pfn_set_process_dpi_aware_);
  return fn() != FALSE;
}

}
}
