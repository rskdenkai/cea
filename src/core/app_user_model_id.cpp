#include "app_user_model_id.h"

#include "aumid_registry.h"
#include "dynamic_library.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {

Status SetExplicitAppUserModelId(const std::string& aumid,
                                 std::string* diagnostic) {
  if (aumid.empty()) return Status::Ok();
  DynamicLibrary shell;
  if (!shell.Open("shell32.dll")) {
    if (diagnostic) *diagnostic = "shell32.dll unavailable";
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("shell32.dll"));
  }
  typedef long(__stdcall* FnSetAppId)(const wchar_t*);
  FnSetAppId fn = shell.ProcAs<FnSetAppId>("SetCurrentProcessExplicitAppUserModelID");
  if (!fn) {
    if (diagnostic) *diagnostic = "SetCurrentProcessExplicitAppUserModelID missing";
    return Status::Error(keys::kLogErrorGetProcAddress,
                         std::string("SetCurrentProcessExplicitAppUserModelID"));
  }
  const std::wstring wide = Utf8ToWide(ClampAumid(aumid));
  const long hr = fn(wide.c_str());
  if (hr != 0) {
    if (diagnostic) *diagnostic = "SetCurrentProcessExplicitAppUserModelID failed";
    return Status::Error(keys::kLogErrorGeneric);
  }
  return Status::Ok();
}

}
