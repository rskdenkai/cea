#include "os_version.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace cea {
namespace {

std::string Lower(std::string text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] >= 'A' && text[i] <= 'Z') text[i] += 32;
  }
  return text;
}

bool Contains(const std::string& text, const char* needle) {
  return text.find(needle) != std::string::npos;
}

std::string RegString(HKEY key, const wchar_t* name) {
  DWORD type = 0;
  DWORD size = 0;
  if (::RegQueryValueExW(key, name, 0, &type, 0, &size) != ERROR_SUCCESS ||
      type != REG_SZ || size < sizeof(wchar_t)) return std::string();
  std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, 0);
  if (::RegQueryValueExW(key, name, 0, &type,
                          reinterpret_cast<LPBYTE>(buffer.data()),
                          &size) != ERROR_SUCCESS) return std::string();
  return WideToUtf8(buffer.data());
}

std::string ServerDisplayName(const OsVersion& v) {
  if (v.major == 10 && v.minor == 0) {
    if (v.build >= 26100) return "Windows Server 2025";
    if (v.build >= 20348) return "Windows Server 2022";
    if (v.build >= 17763) return "Windows Server 2019";
    return "Windows Server 2016";
  }
  if (v.major == 6) {
    if (v.minor == 3) return "Windows Server 2012 R2";
    if (v.minor == 2) return "Windows Server 2012";
    if (v.minor == 1) return "Windows Server 2008 R2";
    return "Windows Server 2008";
  }
  if (v.major == 5) {
    if (v.minor == 2) return "Windows Server 2003";
    return "Windows 2000 Server";
  }
  return "Windows Server";
}

/*
 A build below the RTM build of its major.minor is a preview by definition
 (6.2.8102 Developer Preview, 10.0.10074 Consumer Preview, ...). Insider
 flights after RTM need the registry branch / product name to be recognized.
*/
bool IsPreviewBuild(const OsVersion& v) {
  struct Threshold { unsigned int major, minor, build; };
  static const Threshold kRtm[] = {
      {5, 0, 2195}, {5, 1, 2600}, {5, 2, 3790}, {6, 0, 6000},
      {6, 1, 7600}, {6, 2, 9200}, {6, 3, 9600}, {10, 0, 10240}};
  if (v.major == 6 && v.minor == 4) return true;  // Windows 10 Technical Preview
  if (v.build == 0) return false;
  for (std::size_t i = 0; i < sizeof(kRtm) / sizeof(kRtm[0]); ++i) {
    if (v.major == kRtm[i].major && v.minor == kRtm[i].minor)
      return v.build < kRtm[i].build;
  }
  return false;
}

}

OsIdentity DetectOsIdentity() {
  OsIdentity id;
  OSVERSIONINFOEXW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
  typedef long(__stdcall* FnRtlGetVersion)(OSVERSIONINFOW*);
  bool version_ok = false;
  HMODULE ntdll = ::LoadLibraryW(L"ntdll.dll");
  if (ntdll) {
    FnRtlGetVersion fn = reinterpret_cast<FnRtlGetVersion>(
        ::GetProcAddress(ntdll, "RtlGetVersion"));
    if (fn) version_ok = fn(reinterpret_cast<OSVERSIONINFOW*>(&info)) == 0;
    ::FreeLibrary(ntdll);
  }
  if (version_ok) {
    id.version = OsVersion(static_cast<unsigned int>(info.dwMajorVersion),
                           static_cast<unsigned int>(info.dwMinorVersion),
                           static_cast<unsigned int>(info.dwBuildNumber),
                           static_cast<unsigned int>(info.dwPlatformId));
    if (info.wProductType != 0 && info.wProductType != VER_NT_WORKSTATION)
      id.server = true;
    if (info.wSuiteMask & VER_SUITE_WH_SERVER) id.server = true;
  } else {
    /* Win9x has no ntdll and NT 4.0 has no RtlGetVersion; the ANSI structure
       is the only version API both provide, and its platform id distinguishes
       Windows 95/98/ME from NT 4.0 (both report 4.0). */
    OSVERSIONINFOA basic;
    ZeroMemory(&basic, sizeof(basic));
    basic.dwOSVersionInfoSize = sizeof(basic);
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
    const bool basic_ok = ::GetVersionExA(&basic) != FALSE;
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    if (basic_ok) {
      id.version = OsVersion(static_cast<unsigned int>(basic.dwMajorVersion),
                             static_cast<unsigned int>(basic.dwMinorVersion),
                             static_cast<unsigned int>(basic.dwBuildNumber),
                             static_cast<unsigned int>(basic.dwPlatformId));
    }
  }

  std::string product, edition, install, lab, lab_ex;
  HKEY key = 0;
  if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE,
          L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
          0, KEY_READ, &key) == ERROR_SUCCESS) {
    product = RegString(key, L"ProductName");
    edition = RegString(key, L"EditionID");
    install = RegString(key, L"InstallationType");
    lab = RegString(key, L"BuildLab");
    lab_ex = RegString(key, L"BuildLabEx");
    ::RegCloseKey(key);
  }
  const std::string name = Lower(product);
  const std::string branches = Lower(edition + " " + install + " " +
                                     lab + " " + lab_ex);
  if (Contains(branches, "server") || Contains(Lower(install), "server"))
    id.server = true;

  id.prerelease = IsPreviewBuild(id.version) ||
      Contains(name, "preview") || Contains(name, "insider") ||
      Contains(name, "technical") || Contains(name, "beta") ||
      Contains(name, "release candidate") || Contains(name, "ctp") ||
      Contains(branches, "_prerelease") || Contains(branches, "winmain") ||
      Contains(branches, "_beta") || Contains(branches, "winpreview");

  if (id.server) {
    id.name = ServerDisplayName(id.version);
  } else if (Contains(name, "developer preview")) {
    id.name = "Windows Developer Preview";
  } else if (Contains(name, "consumer preview")) {
    id.name = "Windows Consumer Preview";
  } else if (Contains(name, "technical preview")) {
    id.name = "Windows Technical Preview";
  } else if (Contains(name, "insider preview")) {
    id.name = "Windows Insider Preview";
  } else {
    id.name = OsDisplayName(id.version);
    if (id.prerelease) id.name += " Preview";
  }
  return id;
}

std::string OsDisplayName(const OsVersion& v) {
  if (v.major == 10 && v.minor == 0)
    return v.build >= 22000 ? "Windows 11" : "Windows 10";
  if (v.major > 10) return "Windows 11";
  if (v.major == 6) {
    if (v.minor == 0) return "Windows Vista";
    if (v.minor == 1) return "Windows 7";
    if (v.minor == 2) return "Windows 8";
    if (v.minor == 3) return "Windows 8.1";
  }
  if (v.major == 5) {
    if (v.minor == 0) return "Windows 2000";
    return "Windows XP";
  }
  if (v.major == 4) {
    const bool nt = v.platform == VER_PLATFORM_WIN32_NT;
    if (nt) return "Windows NT 4.0";
    if (v.minor == 90) return "Windows ME";
    if (v.minor == 10) return "Windows 98";
    return "Windows 95";
  }
  char buffer[64] = {0};
  std::snprintf(buffer, sizeof(buffer), "Windows %u.%u", v.major, v.minor);
  return std::string(buffer);
}

bool OsVersion::IsAtLeast(unsigned int ma, unsigned int mi, unsigned int bu) const {
  if (major != ma) return major > ma;
  if (minor != mi) return minor > mi;
  return build >= bu;
}

namespace caps {

bool HasDwm(const OsVersion& v) { return v.IsAtLeast(6, 0); }

bool HasTaskDialog(const OsVersion& v) {
  return v.IsAtLeast(6, 0);
}

bool HasSetProcessDpiAware(const OsVersion& v) { return v.IsAtLeast(6, 0); }

bool HasPerMonitorDpiV1(const OsVersion& v) {
  return v.IsAtLeast(6, 3);
}

bool HasGetDpiForWindow(const OsVersion& v) {
  return v.IsAtLeast(10, 0, 14393);
}

bool MayHaveWinRtToast(const OsVersion& v) {
  return v.IsAtLeast(6, 2);
}

bool HasLayeredWindowAttributes(const OsVersion& v) { return v.IsAtLeast(5, 0); }

bool SupportsBalloon(const OsVersion& v) {
  return v.IsAtLeast(5, 0);
}

bool HasDesktopIconTextShadow(const OsVersion& v) {
  return v.major == 5 && (v.minor == 1 || v.minor == 2);
}

NotificationPlan PreferredNotification(const OsVersion& v) {
  if (MayHaveWinRtToast(v)) return NotificationPlan::kToast;
  if (SupportsBalloon(v)) return NotificationPlan::kBalloon;
  return NotificationPlan::kMessageBox;
}

bool IsReliveOs(const OsVersion& v) {
  return v.major == 5 || v.major < 5;
}

bool IsReliveExOs(const OsVersion& v) {
  return v.major == 4 &&
         (v.minor == 0 || v.minor == 10 || v.minor == 90);
}

bool IsModernOs(const OsVersion& v) {
  return v.IsAtLeast(10, 0, 17763);
}

RuntimeLine SuggestLine(const OsVersion& v) {
  if (IsReliveOs(v)) return RuntimeLine::kRelive;
  if (IsModernOs(v)) return RuntimeLine::kModern;
  return RuntimeLine::kWin32;
}

const char* RuntimeLineLabel(RuntimeLine line) {
  if (line == RuntimeLine::kModern) return "Modern";
  if (line == RuntimeLine::kWin32) return "Legacy";
  return "Relive";
}

}
}
