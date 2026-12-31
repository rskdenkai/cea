#ifndef CEA_WIN32_DPI_H
#define CEA_WIN32_DPI_H

#include "../core/os_version.h"
#include "../core/status.h"

#include <string>

namespace cea {
namespace win32 {

// No static imports of newer DPI APIs, or Win7/8/8.1 fail to start.
struct DpiInfo {
  unsigned int dpi;
  std::string source;
  bool degraded;
};

Status InitializeDpi(const std::string& mode, const OsVersion& version,
                     DpiInfo* out, std::string* diagnostic);

unsigned int QueryWindowDpi(void* hwnd, const OsVersion& version,
                            std::string* diagnostic);

}
}

#endif
