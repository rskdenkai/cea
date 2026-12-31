#include "task_dialog.h"

#include "../core/dynamic_library.h"
#include "../core/ui_keys.h"
#include "../core/win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>

#include <string>

namespace cea {
namespace win32 {
namespace {

typedef HRESULT(WINAPI* FnTaskDialogIndirect)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);

const TASKDIALOG_FLAGS kTaskDialogFlags = static_cast<TASKDIALOG_FLAGS>(
    TDF_ALLOW_DIALOG_CANCELLATION);
const TASKDIALOG_COMMON_BUTTON_FLAGS kCommonButtonOk = TDCBF_OK_BUTTON;

const wchar_t* TaskDialogIcon(unsigned int mb_icon) {
  if (mb_icon == 0x30) return TD_WARNING_ICON;
  if (mb_icon == 0x10) return TD_ERROR_ICON;
  if (mb_icon == 0x20) return MAKEINTRESOURCEW(-4);
  if (mb_icon == 0) return 0;
  return TD_INFORMATION_ICON;
}

TASKDIALOG_COMMON_BUTTON_FLAGS TaskDialogButtons(unsigned int mb_buttons) {
  if (mb_buttons == 1) return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON);
  if (mb_buttons == 4) return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_YES_BUTTON | TDCBF_NO_BUTTON);
  if (mb_buttons == 5) return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON);
  return kCommonButtonOk;
}

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

}

Status ShowFallbackMessageBox(const DialogContent& content,
                              const LocaleTable& table, void* parent_hwnd) {
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  ::MessageBoxW(reinterpret_cast<HWND>(parent_hwnd), body.c_str(),
                title.c_str(), MB_OK | MB_ICONINFORMATION);
  return Status::Ok();
}

Status ShowTaskDialog(const DialogContent& content, const LocaleTable& table,
                      const OsVersion& version, void* parent_hwnd,
                      int* out_button, std::string* diagnostic) {
  if (out_button) *out_button = 0;
  if (!caps::HasTaskDialog(version)) {
    Note(diagnostic, "OS below Vista");
    return ShowFallbackMessageBox(content, table, parent_hwnd);
  }
  DynamicLibrary comctl;
  if (!comctl.Open("comctl32.dll")) {
    Note(diagnostic, "comctl32.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("comctl32.dll"));
  }
  FnTaskDialogIndirect fn = comctl.ProcAs<FnTaskDialogIndirect>("TaskDialogIndirect");
  if (fn == 0) {
    Note(diagnostic, "TaskDialogIndirect missing (comctl32 v6 manifest?)");
    return Status::Error(keys::kLogErrorGetProcAddress,
                         std::string("TaskDialogIndirect"));
  }
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring instruction = Utf8ToWide(content.instruction.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));

  TASKDIALOGCONFIG cfg;
  ZeroMemory(&cfg, sizeof(cfg));
  cfg.cbSize = sizeof(cfg);
  cfg.hwndParent = reinterpret_cast<HWND>(parent_hwnd);
  cfg.hInstance = 0;
  cfg.dwFlags = kTaskDialogFlags;
  cfg.dwCommonButtons = TaskDialogButtons(content.button_flags);
  cfg.pszMainIcon = TaskDialogIcon(content.icon_flags);
  cfg.cxWidth = 520;
  cfg.pszWindowTitle = title.c_str();
  cfg.pszMainInstruction = instruction.c_str();
  cfg.pszContent = body.c_str();

  int button = 0;
  int radio = 0;
  BOOL verified = FALSE;
  const HRESULT hr = fn(&cfg, &button, &radio, &verified);
  if (FAILED(hr)) {
    Note(diagnostic, "TaskDialogIndirect failed");
    return Status::Error(keys::kLogErrorGeneric);
  }
  if (out_button) *out_button = button;
  return Status::Ok();
}

Status ShowSimpleTaskDialog(const DialogContent& content, const LocaleTable& table,
                            const OsVersion& version, void* parent_hwnd,
                            int* out_button, std::string* diagnostic) {
  if (out_button) *out_button = 0;
  if (!caps::HasTaskDialog(version)) {
    Note(diagnostic, "OS below Vista");
    return ShowFallbackMessageBox(content, table, parent_hwnd);
  }
  typedef HRESULT(WINAPI* FnTaskDialog)(HWND, HINSTANCE, const wchar_t*,
                                        const wchar_t*, const wchar_t*,
                                        TASKDIALOG_COMMON_BUTTON_FLAGS,
                                        const wchar_t*, int*);
  DynamicLibrary comctl;
  if (!comctl.Open("comctl32.dll")) {
    Note(diagnostic, "comctl32.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("comctl32.dll"));
  }
  FnTaskDialog fn = comctl.ProcAs<FnTaskDialog>("TaskDialog");
  if (!fn) {
    Note(diagnostic, "TaskDialog missing (comctl32 v6 manifest?)");
    return Status::Error(keys::kLogErrorGetProcAddress, std::string("TaskDialog"));
  }
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring instruction = Utf8ToWide(content.instruction.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  int button = 0;
  const HRESULT hr = fn(static_cast<HWND>(parent_hwnd), 0, title.c_str(),
                        instruction.c_str(), body.c_str(),
                        TaskDialogButtons(content.button_flags),
                        TaskDialogIcon(content.icon_flags), &button);
  if (FAILED(hr)) {
    Note(diagnostic, "TaskDialog failed");
    return Status::Error(keys::kLogErrorGeneric);
  }
  if (out_button) *out_button = button;
  return Status::Ok();
}

}
}
