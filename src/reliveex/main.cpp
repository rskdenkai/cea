#include "app.h"

#include "../core/app_paths.h"
#include "../core/diag_log.h"
#include "../core/main_window.h"
#include "../core/single_instance.h"
#include "../core/status.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace {

// ReliveEX is an experimental front end with its own entry point: CEA.exe
// still dispatches the three product lines and is not touched by this build.
const wchar_t kLine[] = L"ReliveEX";

}

int main(int argc, char** argv) {
  cea::InstallCrashHandler();
  std::string diag;
  const cea::AppPaths paths = cea::ResolveAppPaths(&diag);
  const cea::OsVersion version = cea::reliveex::ReadReliveExOsVersion(&diag);
  cea::DiagLogf("RELIVEEX", "start os=%u.%u.%u platform=%u exe_dir=%s",
                version.major, version.minor, version.build, version.platform,
                paths.exe_dir.c_str());
  cea::SetReliveExMainWindow();
  if (!cea::AcquireSingleInstance(kLine)) {
    cea::ActivateExistingInstance(kLine);
    return 0;
  }
  cea::reliveex::ReliveExApp app;
  const cea::Status boot = app.Bootstrap(
      paths.locale_root, paths.config_path, version, argc, argv, &diag);
  if (!boot.ok) {
    cea::DiagLogf("RELIVEEX", "bootstrap failed: %s", boot.detail.c_str());
    ::MessageBoxA(0, "Unable to start ReliveEX.", "Crazy Error Asseter",
                  MB_OK | MB_ICONERROR);
    return 1;
  }
  return app.Run();
}
