#include "dialog_api_win.h"

#include "dynamic_library.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {
namespace {

const char* const kNames[] = {
    "MessageBoxW", "MessageBoxIndirectW", "SHMessageBoxCheck",
    "MsiMessageBox", "WTSSendMessage", "SoftModalMessageBox",
    "TaskDialog", "TaskDialogIndirect"};

// SHMessageBoxCheckW is an ordinal export (191 Unicode) on XP; Vista+ also exposes it by name. Load dynamically.
typedef int(__stdcall* FnShMessageBoxCheck)(HWND, const wchar_t*, const wchar_t*,
                                            unsigned int, int, const wchar_t*);
const unsigned int kOrdShMessageBoxCheckW = 191;
const unsigned int kOrdShMessageBoxCheckA = 185;

typedef int(__stdcall* FnMsiMessageBox)(HWND, const wchar_t*, const wchar_t*,
                                        unsigned int, unsigned int);

typedef int(__stdcall* FnWtsSendMessage)(void*, unsigned long, wchar_t*,
                                         unsigned long, wchar_t*, unsigned long,
                                         unsigned long, unsigned long,
                                         unsigned long*, int);

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

Status SimpleMessageBox(const DialogContent& content, const LocaleTable& table,
                        void* parent, bool indirect, std::string* diagnostic) {
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  HWND hwnd = static_cast<HWND>(parent);
  if (!indirect) {
    ::MessageBoxW(hwnd, body.c_str(), title.c_str(), content.icon_flags | content.button_flags);
    return Status::Ok();
  }
  MSGBOXPARAMSW params;
  ZeroMemory(&params, sizeof(params));
  params.cbSize = sizeof(params);
  params.hwndOwner = hwnd;
  params.hInstance = 0;
  params.lpszText = body.c_str();
  params.lpszCaption = title.c_str();
  params.dwStyle = content.icon_flags | content.button_flags;
  params.lpszIcon = 0;
  params.dwContextHelpId = 0;
  params.lpfnMsgBoxCallback = 0;
  params.dwLanguageId = 0;
  if (::MessageBoxIndirectW(&params) == 0) {
    Note(diagnostic, "MessageBoxIndirectW failed");
    return Status::Error(keys::kLogErrorGeneric);
  }
  return Status::Ok();
}

Status CheckMessageBox(const DialogContent& content, const LocaleTable& table,
                       void* parent, const OsVersion& version,
                       std::string* diagnostic) {
  DynamicLibrary shlwapi;
  if (!shlwapi.Open("shlwapi.dll")) {
    Note(diagnostic, "shlwapi.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("shlwapi.dll"));
  }
  FnShMessageBoxCheck fn = 0;
  if (version.IsAtLeast(6, 0)) {
    fn = shlwapi.ProcAs<FnShMessageBoxCheck>("SHMessageBoxCheckW");
  } else {
    fn = reinterpret_cast<FnShMessageBoxCheck>(
        shlwapi.Ordinal(kOrdShMessageBoxCheckW));
    if (!fn) {
      (void)kOrdShMessageBoxCheckA;
      Note(diagnostic, "SHMessageBoxCheckW ordinal 191 missing");
      return Status::Error(keys::kLogErrorGetProcAddress,
                           std::string("SHMessageBoxCheckW"));
    }
  }
  if (!fn) {
    Note(diagnostic, "SHMessageBoxCheckW missing");
    return Status::Error(keys::kLogErrorGetProcAddress,
                         std::string("SHMessageBoxCheckW"));
  }
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  const std::wstring reg_value = L"CrazyErrorAsseter.CheckOnce";
  fn(static_cast<HWND>(parent), body.c_str(), title.c_str(),
     content.icon_flags | content.button_flags, 0, reg_value.c_str());
  return Status::Ok();
}

Status InstallerMessageBox(const DialogContent& content, const LocaleTable& table,
                           void* parent, std::string* diagnostic) {
  DynamicLibrary msi;
  if (!msi.Open("msi.dll")) {
    Note(diagnostic, "msi.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("msi.dll"));
  }
  FnMsiMessageBox fn = msi.ProcAs<FnMsiMessageBox>("MsiMessageBoxW");
  if (!fn) {
    Note(diagnostic, "MsiMessageBoxW missing");
    return Status::Error(keys::kLogErrorGetProcAddress, std::string("MsiMessageBoxW"));
  }
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  fn(static_cast<HWND>(parent), body.c_str(), title.c_str(),
     content.icon_flags | content.button_flags, 0);
  return Status::Ok();
}

Status SessionMessageBox(const DialogContent& content, const LocaleTable& table,
                         std::string* diagnostic) {
  DynamicLibrary wts;
  if (!wts.Open("wtsapi32.dll")) {
    Note(diagnostic, "wtsapi32.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("wtsapi32.dll"));
  }
  FnWtsSendMessage fn = wts.ProcAs<FnWtsSendMessage>("WTSSendMessageW");
  if (!fn) {
    Note(diagnostic, "WTSSendMessageW missing");
    return Status::Error(keys::kLogErrorGetProcAddress, std::string("WTSSendMessageW"));
  }
  std::wstring title = Utf8ToWide(content.title.Resolve(table));
  std::wstring body = Utf8ToWide(content.content.Resolve(table));
  const unsigned long kCurrentSession = 0xFFFFFFFF;
  unsigned long response = 0;
  fn(0, kCurrentSession, &title[0],
     static_cast<unsigned long>(title.size() * sizeof(wchar_t)), &body[0],
     static_cast<unsigned long>(body.size() * sizeof(wchar_t)),
     content.icon_flags | content.button_flags, 0, &response, 1);
  return Status::Ok();
}

}

const std::vector<std::string>& DialogApiNames() {
  static const std::vector<std::string> names(kNames, kNames + 8);
  return names;
}

namespace {

bool ApiAvailable(const std::string& name, const OsVersion& version) {
  if (name == "MessageBoxW" || name == "MessageBoxIndirectW") return true;
  if (name == "SoftModalMessageBox") return false;
  if (name == "SHMessageBoxCheck") {
    DynamicLibrary shlwapi;
    if (!shlwapi.Open("shlwapi.dll")) return false;
    return version.IsAtLeast(6, 0)
        ? shlwapi.Proc("SHMessageBoxCheckW") != 0
        : shlwapi.Ordinal(kOrdShMessageBoxCheckW) != 0;
  }
  if (name == "MsiMessageBox") {
    DynamicLibrary msi;
    return msi.Open("msi.dll") && msi.Proc("MsiMessageBoxW") != 0;
  }
  if (name == "WTSSendMessage") {
    DynamicLibrary wts;
    return wts.Open("wtsapi32.dll") && wts.Proc("WTSSendMessageW") != 0;
  }
  if (name == "TaskDialog" || name == "TaskDialogIndirect") {
    if (!version.IsAtLeast(6, 0)) return false;
    DynamicLibrary comctl;
    if (!comctl.Open("comctl32.dll")) return false;
    return comctl.Proc(name.c_str()) != 0;
  }
  return false;
}

}

std::vector<std::string> AvailableDialogApis(const OsVersion& version) {
  const std::vector<std::string>& all = DialogApiNames();
  std::vector<std::string> out;
  for (std::size_t i = 0; i < all.size(); ++i) {
    if (ApiAvailable(all[i], version)) out.push_back(all[i]);
  }
  return out;
}

std::vector<std::string> AvailableDialogApis() {
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
  const BOOL ok = ::GetVersionExW(&info);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
  const OsVersion version = ok
      ? OsVersion(info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber)
      : OsVersion(10, 0, 17763);
  return AvailableDialogApis(version);
}

Status ShowDialogApi(const std::string& name, const DialogContent& content,
                     const LocaleTable& table, void* parent_hwnd,
                     const OsVersion& version, std::string* diagnostic) {
  if (name == "MessageBoxW") {
    return SimpleMessageBox(content, table, parent_hwnd, false, diagnostic);
  }
  if (name == "MessageBoxIndirectW") {
    return SimpleMessageBox(content, table, parent_hwnd, true, diagnostic);
  }
  if (name == "SHMessageBoxCheck") {
    return CheckMessageBox(content, table, parent_hwnd, version, diagnostic);
  }
  if (name == "MsiMessageBox") {
    return InstallerMessageBox(content, table, parent_hwnd, diagnostic);
  }
  if (name == "WTSSendMessage") {
    return SessionMessageBox(content, table, diagnostic);
  }
  if (name == "SoftModalMessageBox") {
    // SoftModalMessageBox is undocumented; reject it explicitly.
    Note(diagnostic, "SoftModalMessageBox is undocumented, skipped");
    return Status::Error(keys::kLogUnsupportedOs);
  }
  Note(diagnostic, "dialog type needs modern line");
  return Status::Error(keys::kLogUnsupportedOs);
}

}
