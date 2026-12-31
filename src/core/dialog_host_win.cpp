#include "dialog_host_win.h"

#include "app_paths.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vector>

namespace cea {
namespace {

void Note(std::string* diagnostic, const std::string& text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

std::wstring Quote(const std::wstring& value) {
  std::wstring out(L"\"");
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] == L'"') out += L'\\';
    out += value[i];
  }
  out += L'"';
  return out;
}

bool FileExists(const std::wstring& path) {
  return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring FindHelper() {
  const AppPaths paths = ResolveAppPaths(0);
  std::vector<std::wstring> dirs;
  dirs.push_back(Utf8ToWide(paths.exe_dir));
  const std::wstring exe_dir = Utf8ToWide(paths.exe_dir);
  const std::wstring::size_type slash = exe_dir.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash > 0) {
    dirs.push_back(exe_dir.substr(0, slash));
  }
  dirs.push_back(Utf8ToWide(paths.base_dir));
  for (std::size_t i = 0; i < dirs.size(); ++i) {
    const std::wstring candidate = dirs[i] + L"\\narrowhost.exe";
    if (FileExists(candidate)) return candidate;
  }
  return std::wstring();
}

void AppendFlag(std::wstring* cmd, const wchar_t* name,
                const std::string& value) {
  if (value.empty()) return;
  *cmd += L" --";
  *cmd += name;
  *cmd += L"=";
  *cmd += Quote(Utf8ToWide(value));
}

void AppendIntFlag(std::wstring* cmd, const wchar_t* name, int value) {
  wchar_t buffer[32] = {0};
  ::wsprintfW(buffer, L"%d", value);
  *cmd += L" --";
  *cmd += name;
  *cmd += L"=";
  *cmd += Quote(buffer);
}

}

HeadlessDialogSpec::HeadlessDialogSpec()
    : icon("info"), buttons("ok"), width("narrow"),
      title_icon_index(0), body_icon_index(0) {}

Status ShowHeadlessDialog(const HeadlessDialogSpec& spec, void* parent_hwnd,
                          std::string* diagnostic) {
  if (diagnostic) diagnostic->clear();
  const std::wstring helper = FindHelper();
  if (helper.empty()) {
    Note(diagnostic, "narrowhost.exe not found");
    return Status::Error(keys::kLogErrorLoadLibrary, "narrowhost.exe");
  }

  std::wstring cmd = Quote(helper);
  // Only ShowHeadlessDialog() passes this flag, so narrowhost.exe exits when launched by hand.
  cmd += L" --cea-narrow-host=1";
  AppendFlag(&cmd, L"title", spec.title);
  AppendFlag(&cmd, L"instruction", spec.instruction);
  AppendFlag(&cmd, L"content", spec.content);
  AppendFlag(&cmd, L"icon", spec.icon);
  AppendFlag(&cmd, L"buttons", spec.buttons);
  AppendFlag(&cmd, L"width", spec.width);
  AppendFlag(&cmd, L"api", spec.api);
  AppendFlag(&cmd, L"title-icon-kind", spec.title_icon_kind);
  AppendFlag(&cmd, L"title-icon", spec.title_icon_path);
  AppendIntFlag(&cmd, L"title-icon-index", spec.title_icon_index);
  AppendFlag(&cmd, L"body-icon", spec.body_icon_path);
  AppendIntFlag(&cmd, L"body-icon-index", spec.body_icon_index);
  if (parent_hwnd) {
    wchar_t buffer[32];
    ::wsprintfW(buffer, L"%p", parent_hwnd);
    cmd += L" --parent=";
    cmd += Quote(buffer);
  }

  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  if (!::CreateProcessW(helper.c_str(), &writable[0], 0, 0, FALSE,
                        0, 0, 0, &si, &pi)) {
    Note(diagnostic, "CreateProcessW failed");
    return Status::Error(keys::kLogErrorGeneric);
  }
  ::CloseHandle(pi.hThread);
  ::CloseHandle(pi.hProcess);
  // Fire and forget: the UI thread must never wait for the helper dialog.
  Note(diagnostic, "helper started");
  return Status::Ok();
}

}
