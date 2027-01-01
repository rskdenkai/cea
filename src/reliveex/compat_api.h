#ifndef CEA_RELIVEEX_COMPAT_API_H
#define CEA_RELIVEEX_COMPAT_API_H

#include "../core/dynamic_library.h"
#include "../core/os_version.h"

#include <string>

namespace cea {
namespace reliveex {

struct CompatRect {
  long left;
  long top;
  long right;
  long bottom;
};

class CompatApi {
 public:
  CompatApi();

  void Probe(const OsVersion& version, std::string* diagnostic);

  bool HasDwmExtendedFrameBounds() const { return pfn_dwm_get_window_attribute_ != 0; }
  bool HasProcessDpiAware() const { return pfn_set_process_dpi_aware_ != 0; }

  bool GetExtendedFrameBounds(void* hwnd, CompatRect* out) const;
  bool TrySetProcessDpiAware() const;

 private:
  CompatApi(const CompatApi&);
  CompatApi& operator=(const CompatApi&);

  DynamicLibrary dwmapi_;
  DynamicLibrary user32_;
  void* pfn_dwm_get_window_attribute_;
  void* pfn_set_process_dpi_aware_;
};

}
}

#endif
