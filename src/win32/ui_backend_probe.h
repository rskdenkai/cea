#ifndef CEA_WIN32_UI_BACKEND_PROBE_H
#define CEA_WIN32_UI_BACKEND_PROBE_H

#include "../core/os_version.h"

#include <string>

namespace cea {
namespace win32 {

// CanUseWinUi() requires all four conditions: runtime, MSVC, C++/WinRT and WindowsAppSDK NuGet headers.
struct UiBackendInfo {
  bool win10_or_later;
  bool windows_app_runtime;
  bool cpp_winrt_headers;
  bool winappsdk_dev_headers;
  bool msvc_toolchain;

  UiBackendInfo();
  bool CanUseWinUi() const;
};

UiBackendInfo ProbeUiBackend(const OsVersion& version, std::string* diagnostic);

}
}

#endif
