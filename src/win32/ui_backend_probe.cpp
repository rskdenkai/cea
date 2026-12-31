#include "ui_backend_probe.h"

#include "../core/dynamic_library.h"
#include "../core/win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace cea {
namespace win32 {
namespace {

bool Exists(const std::wstring& path) {
  return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring EnvPath(const wchar_t* name) {
  wchar_t buffer[MAX_PATH];
  const DWORD length = ::GetEnvironmentVariableW(name, buffer, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return std::wstring();
  return std::wstring(buffer, length);
}

bool FindExecutable(const char* name) {
  char buffer[MAX_PATH];
  return ::SearchPathA(0, name, 0, MAX_PATH, buffer, 0) != 0;
}

bool IsDotDir(const wchar_t* name) {
  return (name[0] == L'.' && name[1] == L'\0') ||
         (name[0] == L'.' && name[1] == L'.' && name[2] == L'\0');
}

bool HasSubdirMatching(const std::wstring& parent_dir,
                       const std::wstring& suffix) {
  WIN32_FIND_DATAW fd;
  const std::wstring pattern = parent_dir + L"\\*";
  HANDLE h = ::FindFirstFileW(pattern.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return false;
  bool found = false;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
    if (IsDotDir(fd.cFileName)) continue;
    const std::wstring candidate = parent_dir + L"\\" + fd.cFileName + suffix;
    if (Exists(candidate)) {
      found = true;
      break;
    }
  } while (::FindNextFileW(h, &fd));
  ::FindClose(h);
  return found;
}

bool HasMsvcUnderRoot(const std::wstring& vs_root) {
  WIN32_FIND_DATAW year_fd;
  HANDLE yh = ::FindFirstFileW((vs_root + L"\\*").c_str(), &year_fd);
  if (yh == INVALID_HANDLE_VALUE) return false;
  bool found = false;
  do {
    if (!(year_fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
    if (IsDotDir(year_fd.cFileName)) continue;
    const std::wstring year_dir = vs_root + L"\\" + year_fd.cFileName;
    WIN32_FIND_DATAW ed_fd;
    HANDLE eh = ::FindFirstFileW((year_dir + L"\\*").c_str(), &ed_fd);
    if (eh == INVALID_HANDLE_VALUE) continue;
    do {
      if (!(ed_fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
      if (IsDotDir(ed_fd.cFileName)) continue;
      const std::wstring msvc_dir =
          year_dir + L"\\" + ed_fd.cFileName + L"\\VC\\Tools\\MSVC";
      if (HasSubdirMatching(msvc_dir, L"\\bin\\Hostx64\\x64\\cl.exe") ||
          HasSubdirMatching(msvc_dir, L"\\bin\\Hostx86\\x86\\cl.exe")) {
        found = true;
        break;
      }
    } while (::FindNextFileW(eh, &ed_fd));
    ::FindClose(eh);
    if (found) break;
  } while (::FindNextFileW(yh, &year_fd));
  ::FindClose(yh);
  return found;
}

}

UiBackendInfo::UiBackendInfo()
    : win10_or_later(false), windows_app_runtime(false),
      cpp_winrt_headers(false), winappsdk_dev_headers(false),
      msvc_toolchain(false) {}

bool UiBackendInfo::CanUseWinUi() const {
  return win10_or_later && windows_app_runtime && cpp_winrt_headers &&
         winappsdk_dev_headers && msvc_toolchain;
}

UiBackendInfo ProbeUiBackend(const OsVersion& version, std::string* diagnostic) {
  UiBackendInfo info;
  info.win10_or_later = version.IsAtLeast(10, 0);
  if (diagnostic) diagnostic->clear();

  DynamicLibrary bootstrap;
  info.windows_app_runtime =
      bootstrap.Open("Microsoft.WindowsAppRuntime.Bootstrap.dll");

  const std::wstring kits = L"C:\\Program Files (x86)\\Windows Kits\\10\\Include";
  info.cpp_winrt_headers = HasSubdirMatching(kits, L"\\cppwinrt\\winrt");

  const std::wstring profile = EnvPath(L"USERPROFILE");
  if (!profile.empty()) {
    const std::wstring nuget = profile + L"\\.nuget\\packages";
    const bool has_sdk_pkg = Exists(nuget + L"\\microsoft.windowsappsdk");
    const bool has_winui_meta =
        HasSubdirMatching(nuget + L"\\microsoft.windowsappsdk.winui",
                          L"\\metadata\\Microsoft.UI.Xaml.winmd");
    info.winappsdk_dev_headers = has_sdk_pkg && has_winui_meta;
    if (!info.windows_app_runtime) {
      info.windows_app_runtime =
          Exists(nuget + L"\\microsoft.windowsappsdk.runtime");
    }
  }

  info.msvc_toolchain =
      FindExecutable("cl.exe") || !EnvPath(L"VCToolsInstallDir").empty() ||
      HasMsvcUnderRoot(L"C:\\Program Files (x86)\\Microsoft Visual Studio") ||
      HasMsvcUnderRoot(L"C:\\Program Files\\Microsoft Visual Studio");

  if (diagnostic) {
    diagnostic->append(info.CanUseWinUi() ? "winui toolchain ready"
                                          : "winui unavailable");
    if (!info.windows_app_runtime)
      diagnostic->append(" (no WindowsAppRuntime)");
    if (!info.cpp_winrt_headers)
      diagnostic->append(" (no C++/WinRT headers)");
    if (!info.winappsdk_dev_headers)
      diagnostic->append(" (no WindowsAppSDK dev headers)");
    if (!info.msvc_toolchain) diagnostic->append(" (no MSVC toolchain)");
  }
  return info;
}

}
}
