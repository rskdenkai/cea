#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include "../../src/core/app_paths.h"
#include "../../src/core/app_user_model_id.h"
#include "../../src/core/aumid_registry.h"
#include "../../src/core/capture_win.h"
#include "../../src/core/capture_naming.h"
#include "../../src/core/compose_pipeline.h"
#include "../../src/core/credit_list.h"
#include "../../src/core/embedded_assets.h"
#include "../../src/core/desktop_icon_flow_win.h"
#include "../../src/core/overlay_select_win.h"
#include "../../src/core/window_capture_win.h"
#include "../../src/core/desktop_icons_win.h"
#include "../../src/core/dialog_api_win.h"
#include "../../src/core/dialog_custom_win.h"
#include "../../src/core/dialog_host_win.h"
#include "../../src/core/diag_log.h"
#include "../../src/core/special_dialog_win.h"
#include "../../src/core/dynamic_library.h"
#include "../../src/core/system_language.h"
#include "../../src/core/hotkey.h"
#include "../../src/core/icon_picker_win.h"
#include "../../src/core/message_loop_win.h"
#include "../../src/core/os_version.h"
#include "../../src/core/text_io.h"
#include "../../src/core/toast_xml.h"
#include "../../src/core/toast_presets.h"
#include "../../src/core/ui_keys.h"
#include "../../src/core/uac_sign.h"
#include "../../src/core/win_text.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
// commdlg.h defines FindText, which breaks the C++/WinRT projection.
#undef FindText
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Networking.Connectivity.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace winrt::CEA_modern::implementation {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;
using namespace Microsoft::UI::Xaml::Media::Imaging;
using namespace Microsoft::UI::Xaml::Shapes;

namespace {

Microsoft::UI::Xaml::Duration FadeDuration() {
  return Microsoft::UI::Xaml::DurationHelper::FromTimeSpan(
      std::chrono::milliseconds(180));
}

struct InstalledApp {
  std::wstring name;
  std::wstring icon;
  std::wstring aumid;
};

std::wstring RegText(HKEY key, const wchar_t* value) {
  DWORD type = 0, size = 0;
  if (::RegQueryValueExW(key, value, 0, &type, 0, &size) != ERROR_SUCCESS ||
      (type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t))
    return std::wstring();
  std::wstring data(size / sizeof(wchar_t) + 1, L'\0');
  if (::RegQueryValueExW(key, value, 0, &type,
                         reinterpret_cast<LPBYTE>(&data[0]), &size) !=
      ERROR_SUCCESS)
    return std::wstring();
  std::size_t length = 0;
  while (length < data.size() && data[length] != L'\0') ++length;
  data.resize(length);
  return data;
}

std::wstring ExistingIconPath(std::wstring text) {
  while (!text.empty() && (text[0] == L'"' || text[0] == L' '))
    text.erase(text.begin());
  const std::size_t quote = text.find(L'"');
  if (quote != std::wstring::npos) text.resize(quote);
  const std::size_t comma = text.rfind(L',');
  if (comma != std::wstring::npos && comma + 1 < text.size()) {
    bool numeric = true;
    for (std::size_t i = comma + 1; i < text.size(); ++i)
      if (!std::iswdigit(text[i])) numeric = false;
    if (numeric) text.resize(comma);
  }
  while (!text.empty() && text[text.size() - 1] == L' ')
    text.erase(text.size() - 1);
  return ::GetFileAttributesW(text.c_str()) == INVALID_FILE_ATTRIBUTES
             ? std::wstring() : text;
}

void AppendDesktopApps(std::vector<InstalledApp>* apps) {
  const struct { HKEY root; const wchar_t* path; } kRoots[] = {
      {HKEY_LOCAL_MACHINE,
       L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"},
      {HKEY_LOCAL_MACHINE,
       L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"},
      {HKEY_CURRENT_USER,
       L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"}};
  for (auto const& root : kRoots) {
    HKEY parent = 0;
    if (::RegOpenKeyExW(root.root, root.path, 0, KEY_READ, &parent) !=
        ERROR_SUCCESS) continue;
    wchar_t name[256] = {0};
    for (DWORD i = 0;; ++i) {
      DWORD length = 256;
      if (::RegEnumKeyExW(parent, i, name, &length, 0, 0, 0, 0) !=
          ERROR_SUCCESS) break;
      HKEY key = 0;
      if (::RegOpenKeyExW(parent, name, 0, KEY_READ, &key) != ERROR_SUCCESS)
        continue;
      DWORD system = 0, size = sizeof(system);
      ::RegQueryValueExW(key, L"SystemComponent", 0, 0,
                         reinterpret_cast<LPBYTE>(&system), &size);
      const std::wstring display = RegText(key, L"DisplayName");
      const std::wstring parent_name = RegText(key, L"ParentDisplayName");
      const std::wstring release = RegText(key, L"ReleaseType");
      if (!system && !display.empty() && parent_name.empty() &&
          release.find(L"Update") == std::wstring::npos) {
        InstalledApp app;
        app.name = display;
        app.icon = ExistingIconPath(RegText(key, L"DisplayIcon"));
        apps->push_back(app);
      }
      ::RegCloseKey(key);
    }
    ::RegCloseKey(parent);
  }
}

// MSIX logos are logical URIs; the file may carry a scale/targetsize qualifier.
std::wstring ResolveLogo(const std::wstring& path) {
  if (path.empty()) return std::wstring();
  if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return path;
  const std::size_t dot = path.rfind(L'.');
  if (dot == std::wstring::npos) return std::wstring();
  static const wchar_t* const kQualifiers[] = {
      L".scale-200", L".scale-100", L".scale-150", L".targetsize-256",
      L".targetsize-48", L".scale-400"};
  for (auto const& qualifier : kQualifiers) {
    const std::wstring candidate =
        path.substr(0, dot) + qualifier + path.substr(dot);
    if (::GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES)
      return candidate;
  }
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  const std::wstring stem = path.substr(
      slash == std::wstring::npos ? 0 : slash + 1,
      dot - (slash == std::wstring::npos ? 0 : slash + 1));
  if (stem.empty()) return std::wstring();
  const std::wstring pattern = path.substr(0, dot) + L"*";
  WIN32_FIND_DATAW data;
  ZeroMemory(&data, sizeof(data));
  const HANDLE find = ::FindFirstFileW(pattern.c_str(), &data);
  if (find != INVALID_HANDLE_VALUE) {
    std::wstring best;
    DWORD best_size = 0;
    do {
      if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      const std::wstring name(data.cFileName);
      if (name.find(L"contrast-") != std::wstring::npos ||
          name.find(L"altform-") != std::wstring::npos) continue;
      const DWORD size = data.nFileSizeLow;
      if (size > best_size) { best_size = size; best = name; }
    } while (::FindNextFileW(find, &data));
    ::FindClose(find);
    if (!best.empty()) return path.substr(0, slash + 1) + best;
  }
  return std::wstring();
}

void AppendStoreApps(std::vector<InstalledApp>* apps) {
  try {
    winrt::Windows::Management::Deployment::PackageManager manager;
    wchar_t windows[MAX_PATH] = {0};
    const DWORD win_len = ::GetWindowsDirectoryW(windows, MAX_PATH);
    const std::wstring win = win_len > 0 && win_len < MAX_PATH
        ? std::wstring(windows, win_len) : std::wstring();
    for (auto const& package :
         manager.FindPackagesForUser(winrt::hstring{})) {
      if (package.IsFramework() || package.IsResourcePackage()) continue;
      std::wstring name(package.DisplayName().c_str());
      if (name.empty() || name.find(L"ms-resource") != std::wstring::npos)
        name = std::wstring(package.Id().Name().c_str());
      if (name.empty()) continue;
      std::wstring relative(package.Logo().Path().c_str());
      for (auto& ch : relative) if (ch == L'/') ch = L'\\';
      while (!relative.empty() && relative[0] == L'\\')
        relative.erase(relative.begin());
      std::wstring icon;
      if (!relative.empty()) {
        std::vector<std::wstring> roots;
        try {
          roots.push_back(std::wstring(package.InstalledLocation().Path().c_str()));
        } catch (...) {
          roots.push_back(std::wstring());
        }
        if (!win.empty()) {
          roots.push_back(win + L"\\" +
                          std::wstring(package.Id().Name().c_str()));
        }
        wchar_t program_files[MAX_PATH] = {0};
        const DWORD pf_len = ::GetEnvironmentVariableW(
            L"ProgramFiles", program_files, MAX_PATH);
        if (pf_len > 0 && pf_len < MAX_PATH) {
          roots.push_back(std::wstring(program_files, pf_len) +
                          L"\\WindowsApps\\" +
                          std::wstring(package.Id().FullName().c_str()));
        }
        for (auto const& root : roots) {
          if (root.empty()) continue;
          const std::wstring full = root +
              (root[root.size() - 1] == L'\\' ? L"" : L"\\") + relative;
          icon = ResolveLogo(full);
          if (!icon.empty()) break;
        }
      }
      std::wstring aumid;
      try {
        for (auto const& entry : package.GetAppListEntries()) {
          const std::wstring id(entry.AppUserModelId().c_str());
          if (!id.empty()) { aumid = id; break; }
        }
      } catch (...) {
      }
      if (aumid.empty()) {
        aumid = std::wstring(package.Id().FamilyName().c_str()) + L"!App";
      }
      apps->push_back({name, icon, aumid});
    }
  } catch (...) {
  }
}

const std::vector<InstalledApp>& InstalledApps() {
  static const std::vector<InstalledApp> cached = [] {
    std::vector<InstalledApp> list;
    AppendDesktopApps(&list);
    AppendStoreApps(&list);
    std::stable_sort(list.begin(), list.end(),
        [](InstalledApp const& a, InstalledApp const& b) {
          return cea::LocaleCompare(a.name, b.name) < 0;
        });
    std::vector<InstalledApp> unique;
    for (auto const& app : list) {
      if (!unique.empty() && cea::LocaleCompare(unique.back().name, app.name) == 0) {
        if (unique.back().icon.empty() && !app.icon.empty())
          unique.back().icon = app.icon;
        if (unique.back().aumid.empty() && !app.aumid.empty())
          unique.back().aumid = app.aumid;
        continue;
      }
      unique.push_back(app);
    }
    return unique;
  }();
  return cached;
}

std::string ReplaceToken(const std::string& text, const std::string& from,
                         const std::string& to) {
  std::string out;
  std::size_t cursor = 0;
  for (;;) {
    const std::string::size_type hit = text.find(from, cursor);
    if (hit == std::string::npos) {
      out.append(text, cursor, std::string::npos);
      return out;
    }
    out.append(text, cursor, hit - cursor);
    out += to;
    cursor = hit + from.size();
  }
}

std::string ExpandToastPresetPaths(const std::string& xml) {
  if (xml.find("%EXEPATH%") == std::string::npos) return xml;
  wchar_t module[MAX_PATH] = {0};
  const DWORD length = ::GetModuleFileNameW(nullptr, module, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return xml;
  const std::wstring full(module, length);
  const std::size_t slash = full.find_last_of(L"\\/");
  std::string dir = cea::WideToUtf8(
      slash == std::wstring::npos ? std::wstring() : full.substr(0, slash));
  for (std::size_t i = 0; i < dir.size(); ++i)
    if (dir[i] == '\\') dir[i] = '/';
  std::string out = ReplaceToken(xml, "%EXEPATH%",
                                 dir + "/Assets/toast");
  for (std::size_t i = 0; i < out.size(); ++i)
    if (out[i] == '\\') out[i] = '/';
  return out;
}

winrt::hstring ToHString(std::string const& utf8) {
  return winrt::hstring(cea::Utf8ToWide(utf8));
}

std::string FromHString(winrt::hstring const& text) {
  return cea::WideToUtf8(std::wstring(text.c_str(), text.size()));
}

struct CeaVersion {
  int part[3] = {0, 0, 0};
  int suffix = 100;
};

CeaVersion ParseCeaVersion(const std::string& text) {
  CeaVersion v;
  std::size_t i = 0;
  if (i < text.size() && (text[i] == 'v' || text[i] == 'V')) ++i;
  for (int slot = 0; slot < 3 && i < text.size(); ++slot) {
    if (text[i] < '0' || text[i] > '9') break;
    int value = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      value = value * 10 + (text[i] - '0');
      ++i;
    }
    v.part[slot] = value;
    if (i < text.size() && text[i] == '.') ++i;
    else break;
  }
  while (i < text.size() &&
         !((text[i] >= 'a' && text[i] <= 'z') ||
           (text[i] >= 'A' && text[i] <= 'Z'))) ++i;
  const std::size_t tag_begin = i;
  while (i < text.size() &&
         ((text[i] >= 'a' && text[i] <= 'z') ||
          (text[i] >= 'A' && text[i] <= 'Z'))) ++i;
  if (i > tag_begin) {
    std::string tag = text.substr(tag_begin, i - tag_begin);
    for (std::size_t j = 0; j < tag.size(); ++j) {
      if (tag[j] >= 'A' && tag[j] <= 'Z')
        tag[j] = static_cast<char>(tag[j] - 'A' + 'a');
    }
    int number = 0;
    bool has_number = false;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
      number = number * 10 + (text[i] - '0');
      ++i;
      has_number = true;
    }
    if (tag == "rc" && has_number) v.suffix = 26 + number;
    else if (tag.size() == 1) v.suffix = tag[0] - 'a' + 1;
  }
  return v;
}

int CompareCeaVersion(const CeaVersion& a, const CeaVersion& b) {
  for (int i = 0; i < 3; ++i) {
    if (a.part[i] != b.part[i]) return a.part[i] < b.part[i] ? -1 : 1;
  }
  if (a.suffix != b.suffix) return a.suffix < b.suffix ? -1 : 1;
  return 0;
}

std::string LatestReleaseTag(const std::string& json) {
  const std::string key = "\"tag_name\"";
  std::string best;
  CeaVersion best_version;
  std::size_t pos = 0;
  for (;;) {
    pos = json.find(key, pos);
    if (pos == std::string::npos) break;
    pos += key.size();
    const std::size_t colon = json.find(':', pos);
    if (colon == std::string::npos) break;
    const std::size_t begin = json.find('"', colon);
    if (begin == std::string::npos) break;
    const std::size_t end = json.find('"', begin + 1);
    if (end == std::string::npos) break;
    const std::string tag = json.substr(begin + 1, end - begin - 1);
    const CeaVersion version = ParseCeaVersion(tag);
    if (best.empty() || CompareCeaVersion(version, best_version) > 0) {
      best = tag;
      best_version = version;
    }
    pos = end + 1;
  }
  return best;
}

void MakeTitleOnlyDialog(Microsoft::UI::Xaml::Controls::ContentDialog const& dialog) {
  dialog.Resources().Insert(
      box_value(winrt::hstring(L"ContentDialogMinHeight")),
      box_value(static_cast<double>(0)));
}

std::vector<std::string> AvailableLanguageCodes(
    const std::string& locale_root) {
  return cea::AvailableLocaleCodes(locale_root);
}

std::string LanguageDisplayName(const std::string& code,
                                const std::string& locale_root) {
  return cea::LocaleDisplayName(code, locale_root);
}

const char* const kImageKinds[] = {"none", "inline", "hero", "logo_circle",
                                   "logo_square"};
const char* const kToastScenarios[] = {"", "alarm", "reminder", "incomingCall"};
const char* const kToastDurations[] = {"", "short", "long"};
const char* const kDialogIcons[] = {"none", "info", "warning", "error",
                                    "question", "custom"};
const char* const kDialogButtons[] = {"ok", "okcancel", "yesno", "retrycancel"};

int IndexOf(const char* const* values, std::size_t count,
            std::string const& value) {
  for (std::size_t i = 0; i < count; ++i) {
    if (value == values[i]) return static_cast<int>(i);
  }
  return 0;
}

cea::OsVersion CurrentOsVersion() {
  typedef long(__stdcall* FnRtlGetVersion)(OSVERSIONINFOW*);
  cea::DynamicLibrary ntdll;
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
  if (ntdll.Open("ntdll.dll")) {
    FnRtlGetVersion fn = ntdll.ProcAs<FnRtlGetVersion>("RtlGetVersion");
    if (fn && fn(&info) == 0) {
      return cea::OsVersion(static_cast<unsigned int>(info.dwMajorVersion),
                            static_cast<unsigned int>(info.dwMinorVersion),
                            static_cast<unsigned int>(info.dwBuildNumber));
    }
  }
  return cea::OsVersion(10, 0, 0);
}

std::wstring LeafName(const std::wstring& path) {
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  std::wstring leaf =
      (slash == std::wstring::npos) ? path : path.substr(slash + 1);
  const std::wstring::size_type dot = leaf.rfind(L'.');
  if (dot != std::wstring::npos) leaf = leaf.substr(0, dot);
  return leaf;
}

HWND OwnerWindow() {
  HWND hwnd = ::GetActiveWindow();
  return hwnd ? hwnd : ::GetForegroundWindow();
}

HWND AppWindowHandle() {
  struct Search {
    DWORD pid;
    HWND found;
  } search = {::GetCurrentProcessId(), 0};
  ::EnumWindows(
      [](HWND hwnd, LPARAM data) -> BOOL {
        Search* s = reinterpret_cast<Search*>(data);
        wchar_t name[64] = {0};
        ::GetClassNameW(hwnd, name, 64);
        if (::lstrcmpW(name, L"WinUIDesktopWin32WindowClass") != 0) return TRUE;
        wchar_t title[128] = {0};
        ::GetWindowTextW(hwnd, title, 128);
        if (::lstrcmpW(title, L"Crazy Error Asseter") != 0) return TRUE;
        DWORD owner = 0;
        ::GetWindowThreadProcessId(hwnd, &owner);
        if (owner != s->pid) return TRUE;
        s->found = hwnd;
        return FALSE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

typedef HRESULT(WINAPI* FnDwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);

std::wstring DefaultCaptureDirWide() {
  wchar_t desktop[MAX_PATH] = {0};
  if (FAILED(::SHGetFolderPathW(0, CSIDL_DESKTOPDIRECTORY, 0,
                                SHGFP_TYPE_CURRENT, desktop))) {
    return std::wstring();
  }
  return std::wstring(desktop) + L"\\CEA";
}

bool SystemPrefersDark() {
  HKEY key = 0;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
          L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
          0, KEY_READ, &key) != ERROR_SUCCESS) return false;
  DWORD value = 1;
  DWORD size = sizeof(value);
  ::RegQueryValueExW(key, L"AppsUseLightTheme", 0, 0,
                     reinterpret_cast<LPBYTE>(&value), &size);
  ::RegCloseKey(key);
  return value == 0;
}

void ApplyTitlebarTheme(HWND hwnd, const std::string& mode) {
  if (!hwnd) return;
  const bool dark = mode == "on" || (mode == "auto" && SystemPrefersDark());
  cea::DynamicLibrary dwmapi;
  if (!dwmapi.Open("dwmapi.dll")) return;
  FnDwmSetWindowAttribute fn =
      dwmapi.ProcAs<FnDwmSetWindowAttribute>("DwmSetWindowAttribute");
  if (!fn) return;
  BOOL immersive = dark ? TRUE : FALSE;
  fn(hwnd, 20, &immersive, sizeof(immersive));
  const DWORD kDefault = 0xFFFFFFFF;
  COLORREF caption = dark ? RGB(0x20, 0x20, 0x20) : kDefault;
  COLORREF text = dark ? RGB(0xFF, 0xFF, 0xFF) : kDefault;
  fn(hwnd, 35, &caption, sizeof(caption));
  fn(hwnd, 36, &text, sizeof(text));
}

WNDPROC g_original_wnd_proc = nullptr;
std::string g_titlebar_mode = "auto";

const unsigned int kTrayUid = 3;
const unsigned int kTrayCallbackMessage = WM_APP + 3;
const int kTrayMenuOpen = 0x9003;
const int kTrayMenuExit = 0x9004;
bool g_tray_added = false;
bool g_tray_exiting = false;
bool g_close_exits = false;
bool g_confirm_exit = true;
std::function<void()> g_confirm_exit_hook;
HWND g_tray_hwnd = nullptr;
std::wstring g_tray_open_text = L"Open";
std::wstring g_tray_exit_text = L"Exit";

bool TrayNotify(DWORD action) {
  NOTIFYICONDATAW nid;
  ZeroMemory(&nid, sizeof(nid));
  nid.cbSize = sizeof(nid);
  nid.hWnd = g_tray_hwnd;
  nid.uID = kTrayUid;
  if (action == NIM_ADD) {
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayCallbackMessage;
    nid.hIcon = reinterpret_cast<HICON>(::LoadImageW(
        ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (!nid.hIcon) nid.hIcon = ::LoadIconW(0, IDI_APPLICATION);
    ::lstrcpynW(nid.szTip, L"Crazy Error Asseter", 128);
  }
  return ::Shell_NotifyIconW(action, &nid) != FALSE;
}

void AddTrayIcon() {
  if (g_tray_added || !g_tray_hwnd) return;
  g_tray_added = TrayNotify(NIM_ADD);
}

void RemoveTrayIcon() {
  if (!g_tray_added) return;
  TrayNotify(NIM_DELETE);
  g_tray_added = false;
}

void ExitApplication(HWND hwnd) {
  g_tray_exiting = true;
  RemoveTrayIcon();
  if (hwnd) ::PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

void RestoreMainWindow(HWND hwnd) {
  if (::IsIconic(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
  ::ShowWindow(hwnd, SW_SHOW);
  ::SetForegroundWindow(hwnd);
}

winrt::Microsoft::UI::Xaml::Window g_tray_menu_window = nullptr;
winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer g_tray_anim_timer = nullptr;
HWND g_tray_menu_hwnd = nullptr;
WNDPROC g_tray_menu_original_proc = nullptr;
std::atomic<bool> g_tray_menu_content_ready{false};

struct TrayAnimState {
  std::chrono::steady_clock::time_point start;
};

LRESULT CALLBACK TrayMenuWndProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam);

void RequestTrayMenuClose() {
  if (g_tray_anim_timer) {
    try { g_tray_anim_timer.Stop(); } catch (...) {}
    g_tray_anim_timer = nullptr;
  }
  if (g_tray_menu_hwnd && ::IsWindow(g_tray_menu_hwnd))
    ::PostMessageW(g_tray_menu_hwnd, WM_CLOSE, 0, 0);
}

bool CursorOutsideTrayMenu(HWND hwnd) {
  POINT pt = {0, 0};
  RECT r = {0, 0, 0, 0};
  if (!::GetCursorPos(&pt) || !::GetWindowRect(hwnd, &r)) return false;
  return pt.x < r.left || pt.x >= r.right || pt.y < r.top || pt.y >= r.bottom;
}

LRESULT CALLBACK TrayMenuWndProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam) {
  if (message == WM_ACTIVATE && LOWORD(wparam) == WA_INACTIVE) {
    RequestTrayMenuClose();
    return 0;
  }
  if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
      message == WM_MBUTTONDOWN || message == WM_NCLBUTTONDOWN ||
      message == WM_NCRBUTTONDOWN) {
    if (CursorOutsideTrayMenu(hwnd)) {
      RequestTrayMenuClose();
      return 0;
    }
  }
  if (message == WM_KEYDOWN && wparam == VK_ESCAPE) {
    RequestTrayMenuClose();
    return 0;
  }
  return ::CallWindowProcW(g_tray_menu_original_proc, hwnd, message,
                           wparam, lparam);
}

void AnimateTrayMenuIn(HWND menu_hwnd, int x, int y, int rise_px) {
  if (g_tray_anim_timer) {
    try { g_tray_anim_timer.Stop(); } catch (...) {}
    g_tray_anim_timer = nullptr;
  }
  if (!menu_hwnd || !::IsWindow(menu_hwnd)) return;
  auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
  auto timer = queue ? queue.CreateTimer() : nullptr;
  if (!timer) {
    ::SetLayeredWindowAttributes(menu_hwnd, RGB(0, 0, 0), 255, LWA_COLORKEY);
    return;
  }
  const auto enqueued = std::chrono::steady_clock::now();
  auto state = std::make_shared<TrayAnimState>();
  timer.Interval(std::chrono::milliseconds(16));
  timer.Tick([menu_hwnd, x, y, rise_px, enqueued, state](auto&& sender, auto&&) {
    auto self = sender.template as<
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer>();
    if (!::IsWindow(menu_hwnd)) { self.Stop(); return; }
    const auto now = std::chrono::steady_clock::now();
    if (!g_tray_menu_content_ready.load() &&
        std::chrono::duration<double>(now - enqueued).count() < 0.5) {
      ::SetLayeredWindowAttributes(menu_hwnd, RGB(0, 0, 0), 0,
                                   LWA_COLORKEY | LWA_ALPHA);
      return;
    }
    if (state->start.time_since_epoch().count() == 0) {
      state->start = now;
      ::SetWindowPos(menu_hwnd, HWND_TOPMOST, x, y + rise_px, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    }
    const double elapsed = std::chrono::duration<double>(
        now - state->start).count();
    const double p = elapsed < 0.25 ? elapsed / 0.25 : 1.0;
    const double q = 1.0 - p;
    const double eased = 1.0 - q * q * q;
    const int offset = static_cast<int>(rise_px * (1.0 - eased));
    ::SetWindowPos(menu_hwnd, HWND_TOPMOST, x, y + offset, 0, 0,
                   SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    const double alpha = p * 3.0;
    ::SetLayeredWindowAttributes(
        menu_hwnd, RGB(0, 0, 0),
        static_cast<BYTE>(255 * (alpha > 1.0 ? 1.0 : alpha)),
        LWA_COLORKEY | LWA_ALPHA);
    if (p >= 1.0) {
      self.Stop();
      ::SetLayeredWindowAttributes(menu_hwnd, RGB(0, 0, 0), 255, LWA_COLORKEY);
    }
  });
  g_tray_anim_timer = timer;
  timer.Start();
}

void ShowWinuiTrayMenu(HWND hwnd) {
  g_tray_menu_content_ready.store(false);
  if (g_tray_menu_window) {
    try { g_tray_menu_window.Close(); } catch (...) {}
    g_tray_menu_window = nullptr;
  }
  using namespace Microsoft::UI::Xaml;
  using namespace Microsoft::UI::Xaml::Controls;
  using namespace Microsoft::UI::Xaml::Media;
  namespace Windowing = winrt::Microsoft::UI::Windowing;

  auto make_color = [](unsigned char r, unsigned char g, unsigned char b,
                       unsigned char a = 255) {
    winrt::Windows::UI::Color c;
    c.A = a; c.R = r; c.G = g; c.B = b;
    return c;
  };
  auto make_thickness = [](double v) {
    Thickness t;
    t.Left = v; t.Top = v; t.Right = v; t.Bottom = v;
    return t;
  };
  auto make_radius = [](double v) {
    CornerRadius r;
    r.TopLeft = v; r.TopRight = v; r.BottomRight = v; r.BottomLeft = v;
    return r;
  };

  Window window;
  StackPanel rows;
  rows.Orientation(Orientation::Vertical);
  rows.Spacing(0);
  rows.Padding(make_thickness(2));

  auto add_item = [&](const wchar_t* glyph, const std::wstring& text,
                      std::function<void()> action) {
    Button button;
    StackPanel line;
    line.Orientation(Orientation::Horizontal);
    line.Spacing(8);
    FontIcon icon;
    icon.FontFamily(FontFamily(L"Segoe MDL2 Assets"));
    icon.Glyph(glyph);
    icon.FontSize(12);
    icon.Foreground(SolidColorBrush(make_color(255, 255, 255)));
    icon.VerticalAlignment(VerticalAlignment::Center);
    line.Children().Append(icon);
    TextBlock label;
    label.Text(text);
    label.FontSize(12);
    label.Foreground(SolidColorBrush(make_color(255, 255, 255)));
    label.VerticalAlignment(VerticalAlignment::Center);
    line.Children().Append(label);
    button.Content(line);
    button.Height(28);
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    button.HorizontalContentAlignment(HorizontalAlignment::Left);
    button.Padding(make_thickness(6));
    button.Background(SolidColorBrush(make_color(0, 0, 0, 0)));
    button.BorderThickness(make_thickness(0));
    button.CornerRadius(make_radius(4));
    button.Click([weak = winrt::make_weak(window), action, hwnd](auto&&, auto&&) {
      if (auto w = weak.get()) w.Close();
      action();
    });
    rows.Children().Append(button);
  };
  add_item(L"\xE8A7", g_tray_open_text,
           [hwnd]() { RestoreMainWindow(hwnd); });
  add_item(L"\xE7E8", g_tray_exit_text,
           [hwnd]() { ExitApplication(hwnd); });

  Border surface;
  surface.Background(SolidColorBrush(make_color(44, 44, 44)));
  surface.CornerRadius(make_radius(6));
  surface.Child(rows);
  surface.Loaded([](auto&&, auto&&) {
    auto queue =
        winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
    if (queue) {
      queue.TryEnqueue([]() { g_tray_menu_content_ready.store(true); });
    } else {
      g_tray_menu_content_ready.store(true);
    }
  });
  window.Content(surface);
  g_tray_menu_window = window;
  window.Closed([](auto&&, auto&&) {
    if (g_tray_anim_timer) {
      try { g_tray_anim_timer.Stop(); } catch (...) {}
      g_tray_anim_timer = nullptr;
    }
    if (::GetCapture() == g_tray_menu_hwnd) ::ReleaseCapture();
    g_tray_menu_hwnd = nullptr;
    g_tray_menu_window = nullptr;
  });

  auto app_window = window.AppWindow();
  auto presenter = Windowing::OverlappedPresenter::CreateForContextMenu();
  app_window.SetPresenter(presenter);
  HWND menu_hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(app_window.Id());
  if (menu_hwnd) {
    g_tray_menu_hwnd = menu_hwnd;
    g_tray_menu_original_proc = reinterpret_cast<WNDPROC>(
        ::SetWindowLongPtrW(menu_hwnd, GWLP_WNDPROC,
                            reinterpret_cast<LONG_PTR>(TrayMenuWndProc)));
    LONG ex = ::GetWindowLongW(menu_hwnd, GWL_EXSTYLE);
    ex |= WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    ex &= ~WS_EX_APPWINDOW;
    ::SetWindowLongW(menu_hwnd, GWL_EXSTYLE, ex);
    ::SetLayeredWindowAttributes(menu_hwnd, RGB(0, 0, 0), 0,
                                LWA_COLORKEY | LWA_ALPHA);
    ::SetWindowPos(menu_hwnd, 0, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                   SWP_FRAMECHANGED);
  }

  HDC dc = ::GetDC(0);
  const int dpi = dc ? ::GetDeviceCaps(dc, LOGPIXELSX) : 96;
  if (dc) ::ReleaseDC(0, dc);
  const int scale = dpi > 0 ? dpi : 96;
  winrt::Windows::Graphics::SizeInt32 size;
  const int menu_h = ::MulDiv(64, scale, 96);
  const int rise_px = ::MulDiv(20, scale, 96);
  size.Width = ::MulDiv(92, scale, 96);
  size.Height = menu_h;
  app_window.Resize(size);

  POINT pt = {0, 0};
  ::GetCursorPos(&pt);
  RECT work = {0, 0, ::GetSystemMetrics(SM_CXSCREEN),
               ::GetSystemMetrics(SM_CYSCREEN)};
  MONITORINFO mi = {sizeof(mi)};
  HMONITOR monitor = ::MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  if (monitor && ::GetMonitorInfoW(monitor, &mi)) work = mi.rcWork;
  int x = pt.x;
  int y = pt.y - menu_h;
  if (y < work.top) y = pt.y;
  if (x + size.Width > work.right) x = work.right - size.Width;
  if (x < work.left) x = work.left;
  if (y + menu_h > work.bottom) y = work.bottom - menu_h;
  if (y < work.top) y = work.top;
  winrt::Windows::Graphics::PointInt32 position;
  position.X = x;
  position.Y = y;
  app_window.Move(position);
  window.Activate();
  if (menu_hwnd) {
    LONG ex = ::GetWindowLongW(menu_hwnd, GWL_EXSTYLE) | WS_EX_TOPMOST;
    ::SetWindowLongW(menu_hwnd, GWL_EXSTYLE, ex);
    ::SetWindowPos(menu_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ::SetCapture(menu_hwnd);
  }

  AnimateTrayMenuIn(menu_hwnd, x, y, rise_px);
}

void ShowClassicTrayMenu(HWND hwnd) {
  HMENU menu = ::CreatePopupMenu();
  if (!menu) return;
  ::AppendMenuW(menu, MF_STRING, kTrayMenuOpen, g_tray_open_text.c_str());
  ::AppendMenuW(menu, MF_STRING, kTrayMenuExit, g_tray_exit_text.c_str());
  POINT pt = {0, 0};
  ::GetCursorPos(&pt);
  ::SetForegroundWindow(hwnd);
  ::TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x, pt.y, 0,
                   hwnd, 0);
  ::PostMessageW(hwnd, WM_NULL, 0, 0);
  ::DestroyMenu(menu);
}

void ShowTrayMenu(HWND hwnd) {
  ::SetForegroundWindow(hwnd);
  try {
    ShowWinuiTrayMenu(hwnd);
  } catch (...) {
    ShowClassicTrayMenu(hwnd);
  }
}
int g_min_width = 0;
int g_min_height = 0;
int g_base_width = 0;
int g_base_height = 0;
int g_max_width = 0;
int g_max_height = 0;
cea::AppConfig* g_geometry_config = nullptr;
std::string g_geometry_config_path;

/*
 The dialog page's two-column grids hold 200 DIP ComboBoxes (MinWidth=200)
 with 12 DIP spacing. Adding card padding (2*16), ScrollViewer padding (2*24)
 and the compact nav rail (48) needs 540 DIP; below that WinUI clips the
 right-hand drop-down chevrons and their popup lists. 540 DIP is 675 px at
 125% DPI, i.e. ~96% of the 560 DIP default (the 672 px reference window).
*/
constexpr int kModernMinWidthDip = 540;
constexpr int kModernMinScale = 96;

void ApplyModernWindowGeometry() {
  HWND hwnd = AppWindowHandle();
  if (!hwnd || !g_geometry_config || g_base_width <= 0) return;
  int scale = g_geometry_config->window_scale;
  if (scale < kModernMinScale) scale = kModernMinScale;
  if (scale > 150) scale = 150;
  int w = g_base_width * scale / 100;
  if (w < g_min_width) w = g_min_width;
  if (g_max_width > 0 && w > g_max_width) w = g_max_width;
  int h = g_geometry_config->window_height > 0
      ? g_geometry_config->window_height : g_base_height;
  if (h < g_min_height) h = g_min_height;
  if (g_max_height > 0 && h > g_max_height) h = g_max_height;
  RECT outer = {0, 0, 0, 0}, client = {0, 0, 0, 0};
  ::GetWindowRect(hwnd, &outer);
  ::GetClientRect(hwnd, &client);
  const int chrome_x = (outer.right - outer.left) - client.right;
  const int chrome_y = (outer.bottom - outer.top) - client.bottom;
  ::SetWindowPos(hwnd, nullptr, 0, 0, w + chrome_x, h + chrome_y,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

LRESULT CALLBACK TitlebarWndProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam) {
  if (message == WM_SYSCOMMAND && (wparam & 0xFFF0) == SC_CLOSE) {
    if (g_tray_added && !g_tray_exiting && !g_close_exits) {
      ::ShowWindow(hwnd, SW_HIDE);
      cea::ScheduleUacCertificateCleanup();
      return 0;
    }
    if (g_close_exits && g_confirm_exit && g_confirm_exit_hook &&
        !g_tray_exiting) {
      g_confirm_exit_hook();
      return 0;
    }
  }
  if (message == WM_CLOSE) {
    if (g_tray_added && !g_tray_exiting && !g_close_exits) {
      ::ShowWindow(hwnd, SW_HIDE);
      cea::ScheduleUacCertificateCleanup();
      return 0;
    }
    if (g_close_exits && g_confirm_exit && g_confirm_exit_hook &&
        !g_tray_exiting) {
      g_confirm_exit_hook();
      return 0;
    }
  }
  if (message == kTrayCallbackMessage) {
    const unsigned int event = LOWORD(lparam);
    if (event == WM_LBUTTONDBLCLK || event == WM_LBUTTONUP) {
      RestoreMainWindow(hwnd);
    } else if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
      ShowTrayMenu(hwnd);
    }
    return 0;
  }
  if (message == WM_COMMAND && HIWORD(wparam) == 0) {
    const int id = LOWORD(wparam);
    if (id == kTrayMenuOpen) {
      RestoreMainWindow(hwnd);
      return 0;
    }
    if (id == kTrayMenuExit) {
      ExitApplication(hwnd);
      return 0;
    }
  }
  if (message == WM_DESTROY) {
    RemoveTrayIcon();
    g_confirm_exit_hook = nullptr;
    g_tray_hwnd = nullptr;
    cea::UnregisterUserAppIdentities(nullptr);
    cea::CleanupUacSamples();
    cea::CleanupUacCertificates();
    /*
     WinUI keeps the DispatcherQueue (and the single-instance mutex) alive after
     the last window closes; a real exit lets an elevated replacement start.
    */
    ::ExitProcess(0);
  }
  if (message == WM_SETTINGCHANGE && lparam) {
    const wchar_t* name = reinterpret_cast<const wchar_t*>(lparam);
    if (name && ::lstrcmpiW(name, L"ImmersiveColorSet") == 0) {
      ApplyTitlebarTheme(hwnd, g_titlebar_mode);
    }
  } else if (message == WM_GETMINMAXINFO && g_min_width > 0) {
    MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lparam);
    info->ptMinTrackSize.x = g_min_width;
    info->ptMinTrackSize.y = g_min_height;
    RECT work = {0, 0, 0, 0};
    if (::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
      if (work.right > work.left) info->ptMaxTrackSize.x = work.right - work.left;
      if (work.bottom > work.top) info->ptMaxTrackSize.y = work.bottom - work.top;
    }
  }
  if (message == WM_EXITSIZEMOVE && g_geometry_config && g_base_width > 0) {
    RECT client = {0, 0, 0, 0};
    if (::GetClientRect(hwnd, &client) && client.right > 0) {
      int scale = client.right * 100 / g_base_width;
      if (scale < kModernMinScale) scale = kModernMinScale;
      if (scale > 150) scale = 150;
      g_geometry_config->window_scale = scale;
      g_geometry_config->window_height = client.bottom;
      std::string diag;
      cea::SaveConfig(g_geometry_config_path, *g_geometry_config, &diag);
    }
  }
  return ::CallWindowProcW(g_original_wnd_proc, hwnd, message, wparam, lparam);
}

std::wstring PickFilePath(const std::wstring& title, const wchar_t* filter) {
  wchar_t selected[MAX_PATH] = {0};
  OPENFILENAMEW ofn;
  ZeroMemory(&ofn, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = OwnerWindow();
  ofn.lpstrFilter = filter;
  ofn.lpstrFile = selected;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrTitle = title.c_str();
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!::GetOpenFileNameW(&ofn)) return std::wstring();
  return std::wstring(selected);
}

bool PickIconSpec(const std::wstring& title, const std::string& current,
                  std::string* path, int* index) {
  std::string seed;
  int start = 0;
  cea::ParseIconSpec(current, &seed, &start);
  std::string chosen;
  int selected = start;
  const cea::IconPickResult picked =
      cea::PickSystemIcon(nullptr, seed, start, &chosen, &selected);
  if (picked == cea::kIconPickCancelled) return false;
  if (picked == cea::kIconPickOk) {
    *path = chosen;
    *index = selected;
    return true;
  }
  const std::wstring file = PickFilePath(
      title, L"Icon resources\0*.ico;*.exe;*.dll;*.icl\0All files\0*.*\0");
  if (file.empty()) return false;
  *path = cea::WideToUtf8(file);
  *index = 0;
  return true;
}

std::wstring PickSaveFilePath(
    const std::wstring& title,
    const wchar_t* filter = L"PNG\0*.png\0All files\0*.*\0",
    const wchar_t* def_ext = L"png") {
  wchar_t selected[MAX_PATH] = {0};
  OPENFILENAMEW ofn;
  ZeroMemory(&ofn, sizeof(ofn));
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = OwnerWindow();
  ofn.lpstrFilter = filter;
  ofn.lpstrFile = selected;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrTitle = title.c_str();
  ofn.lpstrDefExt = def_ext;
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!::GetSaveFileNameW(&ofn)) return std::wstring();
  return std::wstring(selected);
}

std::wstring TemplateFilter(const std::string& format) {
  const std::wstring ext = cea::Utf8ToWide(format);
  std::wstring out;
  out += ext; out += L'\0';
  out += L"*."; out += ext; out += L'\0';
  out += L"All files"; out += L'\0';
  out += L"*.*"; out += L'\0';
  return out;
}

std::string TemplateFormatOfPath(const std::wstring& path) {
  const std::wstring::size_type dot = path.find_last_of(L'.');
  std::string ext = cea::WideToUtf8(
      dot == std::wstring::npos ? std::wstring() : path.substr(dot + 1));
  for (std::size_t i = 0; i < ext.size(); ++i)
    if (ext[i] >= 'A' && ext[i] <= 'Z') ext[i] = static_cast<char>(ext[i] + 32);
  return ext == "ahk" || ext == "vbs" ? ext : "ini";
}

std::string NormalizeDirForCompare(std::string s) {
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '/') s[i] = '\\';
    else if (s[i] >= 'A' && s[i] <= 'Z') s[i] = static_cast<char>(s[i] + 32);
  }
  while (s.size() > 3 && s[s.size() - 1] == '\\') s.erase(s.size() - 1);
  return s;
}

std::string DesktopDirectory() {
  wchar_t path[MAX_PATH] = {0};
  if (FAILED(::SHGetFolderPathW(0, CSIDL_DESKTOPDIRECTORY, 0,
                                SHGFP_TYPE_CURRENT, path))) return std::string();
  return cea::WideToUtf8(path);
}

std::wstring PickFolderPath(const std::wstring& title) {
  BROWSEINFOW bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.hwndOwner = OwnerWindow();
  bi.lpszTitle = title.c_str();
  bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE pidl = ::SHBrowseForFolderW(&bi);
  if (!pidl) return std::wstring();
  wchar_t selected[MAX_PATH] = {0};
  const bool ok = ::SHGetPathFromIDListW(pidl, selected) != FALSE;
  return ok ? std::wstring(selected) : std::wstring();
}

int CALLBACK EnumFontProc(const LOGFONTW* font, const TEXTMETRICW*, DWORD,
                         LPARAM data) {
  auto* names = reinterpret_cast<std::vector<std::wstring>*>(data);
  if (font->lfFaceName[0] && font->lfFaceName[0] != L'@') {
    names->push_back(font->lfFaceName);
  }
  return 1;
}

std::vector<std::wstring> SystemFontFaces() {
  std::vector<std::wstring> names;
  HDC dc = ::GetDC(0);
  if (!dc) return names;
  LOGFONTW lf;
  ZeroMemory(&lf, sizeof(lf));
  lf.lfCharSet = DEFAULT_CHARSET;
  ::EnumFontFamiliesExW(dc, &lf, EnumFontProc,
                        reinterpret_cast<LPARAM>(&names), 0);
  ::ReleaseDC(0, dc);
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());
  return names;
}

const char* const kButtonKeys[] = {"ok", "cancel", "yes", "no", "retry",
                                   "apply", "browse", "close", "help",
                                   "ignore"};

bool HasToken(std::string const& set, const char* token) {
  std::string::size_type start = 0;
  while (start <= set.size()) {
    const std::string::size_type bar = set.find('|', start);
    const std::string part = set.substr(
        start, bar == std::string::npos ? std::string::npos : bar - start);
    if (part == token) return true;
    if (bar == std::string::npos) break;
    start = bar + 1;
  }
  return false;
}

std::vector<std::string> LegalDialogButtons(
    int mode, const std::vector<std::string>& apis, int api_index) {
  if (mode == 2) {
    return {"ok", "cancel", "yes", "no", "retry", "apply", "browse",
            "close", "help", "ignore"};
  }
  const std::string api =
      (api_index >= 0 && api_index < static_cast<int>(apis.size()))
          ? apis[api_index] : std::string();
  if (api == "TaskDialog" || api == "TaskDialogIndirect") {
    return {"ok", "cancel", "yes", "no", "retry", "close"};
  }
  return {"ok", "cancel", "yes", "no", "retry", "ignore"};
}

void SelectIconIndex(ComboBox const& combo, int wanted) {
  const int count = static_cast<int>(combo.Items().Size());
  combo.SelectedIndex(count == 0 ? -1 : (wanted >= 0 && wanted < count ? wanted : 0));
}

// WinRT async callbacks resume on a thread-pool thread; marshal every XAML write back to the UI DispatcherQueue.
winrt::Microsoft::UI::Dispatching::DispatcherQueue CurrentUiQueue() {
  return winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
}

void Enqueue(
    winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
    std::function<void()> const& work) {
  if (queue) queue.TryEnqueue(work);
  else work();
}

/*
 Registry, certificate and temp-file cleanup has nothing to do with the first
 frame, so it must not hold up the UI thread during startup.
*/
DWORD WINAPI StartupMaintenanceThread(void*) {
  std::string diag;
  cea::UnregisterUserAppIdentities(&diag);
  cea::CleanupUacCertificates();
  cea::CleanupUacSamples();
  cea::PrepareUacCertificate();
  return 0;
}

void RunStartupMaintenance() {
  HANDLE thread = ::CreateThread(0, 0, StartupMaintenanceThread, 0, 0, 0);
  if (thread) ::CloseHandle(thread);
  else StartupMaintenanceThread(nullptr);
}

void LoadAvatarBytes(ImageBrush const& brush,
                     std::vector<unsigned char> const& bytes) {
  const auto queue = CurrentUiQueue();
  auto stream = winrt::Windows::Storage::Streams::InMemoryRandomAccessStream();
  auto writer = winrt::Windows::Storage::Streams::DataWriter(stream);
  writer.WriteBytes(winrt::array_view<uint8_t const>(bytes.data(),
                                       static_cast<uint32_t>(bytes.size())));
  auto store = writer.StoreAsync();
  store.Completed([brush, stream, writer, queue](auto const&,
                                                  auto const& status) {
    if (status != winrt::Windows::Foundation::AsyncStatus::Completed) return;
    Enqueue(queue, [brush, stream, writer, queue]() {
      stream.Seek(0);
      BitmapImage bitmap;
      auto load = bitmap.SetSourceAsync(stream);
      load.Completed([brush, bitmap, queue](auto const&, auto const& s) {
        if (s != winrt::Windows::Foundation::AsyncStatus::Completed) return;
        Enqueue(queue, [brush, bitmap]() { brush.ImageSource(bitmap); });
      });
    });
  });
}

void LoadImageBytes(Microsoft::UI::Xaml::Controls::Image const& image,
                    std::vector<unsigned char> const& bytes) {
  const auto queue = CurrentUiQueue();
  auto stream = winrt::Windows::Storage::Streams::InMemoryRandomAccessStream();
  auto writer = winrt::Windows::Storage::Streams::DataWriter(stream);
  writer.WriteBytes(winrt::array_view<uint8_t const>(bytes.data(),
                                       static_cast<uint32_t>(bytes.size())));
  auto store = writer.StoreAsync();
  store.Completed([image, stream, writer, queue](auto const&,
                                                  auto const& status) {
    if (status != winrt::Windows::Foundation::AsyncStatus::Completed) return;
    Enqueue(queue, [image, stream, writer, queue]() {
      stream.Seek(0);
      BitmapImage bitmap;
      auto load = bitmap.SetSourceAsync(stream);
      load.Completed([image, bitmap, queue](auto const&, auto const& s) {
        if (s != winrt::Windows::Foundation::AsyncStatus::Completed) return;
        Enqueue(queue, [image, bitmap]() { image.Source(bitmap); });
      });
    });
  });
}

void LoadAvatar(ImageBrush const& brush, std::wstring const& path) {
  std::vector<unsigned char> bytes;
  if (!cea::ReadEmbeddedAssetByName(cea::WideToUtf8(path), &bytes)) {
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, 0,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) return;
    const DWORD size = ::GetFileSize(file, 0);
    bytes.resize(size, 0);
    DWORD read = 0;
    ::ReadFile(file, bytes.data(), size, &read, 0);
    ::CloseHandle(file);
    bytes.resize(read);
  }
  if (bytes.empty()) return;
  LoadAvatarBytes(brush, bytes);
}

std::map<HWND, WNDPROC> g_dialog_procs;

LRESULT CALLBACK DialogWindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                  LPARAM lparam) {
  auto it = g_dialog_procs.find(hwnd);
  WNDPROC original = it == g_dialog_procs.end() ? 0 : it->second;
  if (message == WM_NCHITTEST && original) {
    const LRESULT hit = ::CallWindowProcW(original, hwnd, message, wparam, lparam);
    return hit == HTCLIENT ? HTCAPTION : hit;
  }
  if (message == WM_NCDESTROY && original) {
    ::SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                        reinterpret_cast<LONG_PTR>(original));
    g_dialog_procs.erase(hwnd);
  }
  return ::CallWindowProcW(original ? original : ::DefWindowProcW, hwnd,
                           message, wparam, lparam);
}

std::map<std::string, std::vector<int>>& ComboOrders() {
  static std::map<std::string, std::vector<int>> orders;
  return orders;
}

std::wstring HStringWide(winrt::hstring const& value) {
  return std::wstring(value.c_str(), value.size());
}

std::string ComboName(ComboBox const& combo) {
  return cea::WideToUtf8(HStringWide(combo.Name()));
}

bool ComboSortable(std::string const& name) {
  static const char* const exempt[] = {
      "LanguageCombo", "DarkModeCombo", "CloseActionCombo", "TargetCombo",
      "CaptureMethodCombo", "HotkeyKeyCombo", "DialogModeCombo",
      "DialogFontFaceCombo", "DialogTitleIconKindCombo",
      "DialogBodyIconKindCombo", "DialogTitleIconIndexCombo",
      "DialogBodyIconIndexCombo", "SpecialStopIconIndexCombo",
      "SpecialStopTitleIconIndexCombo", "SpecialStopCountCombo",
      "UacSignCombo", "ToastPresetCombo", "DialogTemplateFormatCombo",
      "LayoutDirectionCombo"};
  for (auto const& item : exempt) if (name == item) return false;
  return true;
}

int ComboSourceIndex(ComboBox const& combo, int selected) {
  if (selected < 0) return selected;
  auto it = ComboOrders().find(ComboName(combo));
  if (it == ComboOrders().end() ||
      selected >= static_cast<int>(it->second.size())) return selected;
  return it->second[static_cast<std::size_t>(selected)];
}

int ComboDisplayIndex(ComboBox const& combo, int source) {
  auto it = ComboOrders().find(ComboName(combo));
  if (it == ComboOrders().end()) return source;
  for (std::size_t i = 0; i < it->second.size(); ++i)
    if (it->second[i] == source) return static_cast<int>(i);
  return source;
}

void FillCombo(ComboBox const& combo, std::vector<winrt::hstring> const& items) {
  const int selected = combo.SelectedIndex();
  combo.Items().Clear();
  const std::string name = ComboName(combo);
  std::vector<int> order(items.size());
  bool numeric = !items.empty();
  for (std::size_t i = 0; i < items.size(); ++i) {
    order[i] = static_cast<int>(i);
    const std::wstring text = HStringWide(items[i]);
    for (auto ch : text) if (!std::iswdigit(ch)) numeric = false;
  }
  const bool sortable = ComboSortable(name) && !numeric && items.size() > 1;
  std::vector<int> pinned, rest;
  for (std::size_t i = 0; i < order.size(); ++i) {
    const int index = order[i];
    if (cea::IsDynamicComboLabel(HStringWide(items[static_cast<std::size_t>(index)])))
      pinned.push_back(index);
    else
      rest.push_back(index);
  }
  if (sortable) {
    std::stable_sort(rest.begin(), rest.end(),
        [&items](int a, int b) {
          return cea::LocaleCompare(HStringWide(items[static_cast<std::size_t>(a)]),
                                    HStringWide(items[static_cast<std::size_t>(b)])) < 0;
        });
  }
  order.clear();
  order.insert(order.end(), pinned.begin(), pinned.end());
  order.insert(order.end(), rest.begin(), rest.end());
  if (name == "SpecialBsodColorCombo") {
    const int custom = cea::SpecialBsodColorCount();
    auto it = std::find(order.begin(), order.end(), custom);
    if (it != order.end()) {
      order.erase(it);
      order.insert(order.begin(), custom);
    }
  }
  for (auto index : order) {
    combo.Items().Append(box_value(items[static_cast<std::size_t>(index)]));
  }
  if (sortable || !pinned.empty()) ComboOrders()[name] = order;
  else ComboOrders().erase(name);
  combo.SelectedIndex(selected >= 0 && selected < static_cast<int>(items.size())
                          ? selected : 0);
}

TextBlock MakeHeader(winrt::hstring const& text) {
  TextBlock header;
  header.Text(text);
  header.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
  return header;
}

template <typename T>
void SetHeader(T const& control, winrt::hstring const& text) {
  control.Header(MakeHeader(text));
}

template <typename T>
void NormalizeHeaderValue(T const& control) {
  auto value = control.Header();
  if (!value) return;
  auto property =
      value.template try_as<winrt::Windows::Foundation::IPropertyValue>();
  if (!property ||
      property.Type() != winrt::Windows::Foundation::PropertyType::String) return;
  control.Header(MakeHeader(property.GetString()));
}

void NormalizeHeaders(DependencyObject const& parent) {
  const int count = VisualTreeHelper::GetChildrenCount(parent);
  for (int i = 0; i < count; ++i) {
    DependencyObject child = VisualTreeHelper::GetChild(parent, i);
    if (auto box = child.try_as<TextBox>()) NormalizeHeaderValue(box);
    else if (auto combo = child.try_as<ComboBox>()) NormalizeHeaderValue(combo);
    NormalizeHeaders(child);
  }
}

std::vector<winrt::hstring> IconChoices(std::string const& path) {
  std::vector<winrt::hstring> items;
  std::vector<std::string> const choices = cea::IconIndexChoices(path);
  for (std::size_t i = 0; i < choices.size(); ++i) {
    items.push_back(ToHString(choices[i]));
  }
  if (items.empty()) items.push_back(ToHString(std::string("0")));
  return items;
}

int SpecialColorIndex(std::string const& id) {
  for (int i = 0; i < cea::SpecialBsodColorCount(); ++i) {
    if (id == cea::SpecialBsodColorIds()[i]) return i;
  }
  return cea::SpecialBsodColorCount();
}

std::vector<winrt::hstring> SpecialColorItems(cea::LocaleTable const& table) {
  std::vector<winrt::hstring> items;
  for (int i = 0; i < cea::SpecialBsodColorCount(); ++i) {
    items.push_back(winrt::hstring(cea::Utf8ToWide(table.Get(
        cea::SpecialBsodColorLabelKey(cea::SpecialBsodColorIds()[i])))));
  }
  items.push_back(winrt::hstring(
      cea::Utf8ToWide(table.Get(cea::keys::kWindowDialogIconCustom))));
  return items;
}

bool InstructionSupported(int mode, std::string const& api,
                          std::string const& special_type) {
  if (mode == 2) return true;
  if (mode == 1)
    return special_type == "stopped" || special_type == "not_responding";
  return api == "TaskDialog" || api == "TaskDialogIndirect";
}

std::vector<std::string> SplitLabels(std::string const& text, int limit) {
  std::vector<std::string> out(static_cast<std::size_t>(limit));
  std::string::size_type start = 0;
  int i = 0;
  while (i < limit) {
    const std::string::size_type bar = text.find('|', start);
    out[static_cast<std::size_t>(i)] = text.substr(
        start, bar == std::string::npos ? std::string::npos : bar - start);
    if (bar == std::string::npos) break;
    start = bar + 1;
    ++i;
  }
  return out;
}

std::vector<winrt::hstring> LocalizedItems(
    cea::LocaleTable const& table, std::initializer_list<const char*> keys) {
  std::vector<winrt::hstring> items;
  for (const char* key : keys) {
    items.push_back(winrt::hstring(cea::Utf8ToWide(table.Get(key))));
  }
  return items;
}

const int kTdShieldBlueBar = 65535 - 4;
const int kTdShieldYellowBar = 65535 - 5;
const int kTdShieldRedBar = 65535 - 6;
const int kTdShieldGreenBar = 65535 - 7;
const int kTdShieldGrayBar = 65535 - 8;

struct ModernBarData {
  int update_icon_id;
};

HRESULT CALLBACK ModernTaskDialogCallback(HWND hwnd, UINT msg, WPARAM, LPARAM,
                                          LONG_PTR ref_data) {
  if (msg == TDN_CREATED && ref_data != 0) {
    const auto* data = reinterpret_cast<const ModernBarData*>(ref_data);
    ::SendMessageW(hwnd, TDM_UPDATE_ICON, TDIE_ICON_MAIN,
                   static_cast<LPARAM>(data->update_icon_id));
  }
  return S_OK;
}

}

MainWindow::MainWindow() {
  InitializeComponent();
  g_confirm_exit_hook = [this]() { ConfirmExitDialog(); };
  Title(L"Crazy Error Asseter");
  if (!CurrentOsVersion().IsAtLeast(10, 0, 22000)) {
    Microsoft::UI::Xaml::Controls::FontIcon fallback;
    fallback.Glyph(L"\uECAA");
    NavDialog().Icon(fallback);
  }
  ApplyWindowIcon();
  RunStartupMaintenance();
  ui_queue_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
  LoadState();
  AttachToastLiveEvents();
  ui_queue_.TryEnqueue([this]() {
    try {
      AttachResetButtons();
    } catch (...) {
    }
  });
  initializing_ = false;
  const wchar_t* cmd = ::GetCommandLineW();
  const wchar_t* resume = cmd ? ::wcsstr(cmd, L"--cea-page=") : nullptr;
  if (resume && ::wcsncmp(resume + 11, L"uac", 3) == 0) {
    NavView().SelectedItem(NavUac());
    UpdateUacAdminHint();
    ShowPageTag(L"uac");
  } else if (resume && ::wcsncmp(resume + 11, L"settings", 8) == 0) {
    NavView().SelectedItem(NavSettings());
    ShowPageTag(L"settings");
  } else {
    NavView().SelectedItem(NavHome());
  }
  ApplyHotkey();
  SetStatus(locale_.Get(cea::keys::kLogReady));
  ui_queue_.TryEnqueue(
      winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
      [this]() {
        try { ScheduleInstalledApps(); } catch (...) {}
      });
}

MainWindow::~MainWindow() {
  StopHotkey();
  cea::UnregisterUserAppIdentities(nullptr);
  cea::CleanupUacSamples();
  cea::CleanupUacCertificates();
}

void MainWindow::UpdateHotkeyConfig() {
  std::lock_guard<std::mutex> lock(hotkey_mutex_);
  hotkey_config_ = config_;
}

bool MainWindow::OnBackgroundHotkey(void* context) {
  MainWindow* self = static_cast<MainWindow*>(context);
  cea::AppConfig config;
  {
    std::lock_guard<std::mutex> lock(self->hotkey_mutex_);
    config = self->hotkey_config_;
  }

  std::string produced, diag;
  cea::Status result;
  if (config.capture_target == "desktop_icons") {
    result = cea::CaptureDesktopIconsWithTray(
        nullptr, nullptr, config.output_dir, config.output_name, 400,
        &produced, &diag, true, true);
  } else {
    void* target = cea::PickCaptureTarget(config.keep_cea_visible);
    cea::WindowShotResult shot;
    cea::WindowShotOptions shot_options = config.window_shot;
    shot_options.include_cea_window = config.keep_cea_visible;
    result = cea::CaptureWindowVariants(config.output_dir, config.output_name,
                                        target, shot_options, &shot,
                                        &diag);
    produced = shot.primary_path;
  }

  auto queue = self->ui_queue_;
  if (queue) {
    const bool ok = result.ok;
    queue.TryEnqueue([self, ok, produced]() {
      self->SetStatus(ok
          ? self->locale_.Format(cea::keys::kLogSaved, produced)
          : self->locale_.Get(cea::keys::kLogErrorCaptureFailed));
      if (ok) self->ShowCaptureNotification(produced);
    });
  }
  return true;
}

void MainWindow::StopHotkey() {
  if (hotkey_running_ && hotkey_thread_id_ != 0) {
    const unsigned long id = hotkey_thread_id_;
    for (int attempt = 0; attempt < 30; ++attempt) {
      if (::PostThreadMessageW(id, WM_QUIT, 0, 0)) break;
      ::Sleep(10);
    }
  }
  if (hotkey_thread_.joinable()) hotkey_thread_.join();
  hotkey_running_ = false;
  hotkey_thread_id_ = 0;
  hotkey_registered_.clear();
}

void MainWindow::ApplyHotkey() {
  cea::HotkeyCombo combo;
  std::string error;
  if (!cea::ParseHotkey(config_.hotkey, &combo, &error)) {
    StopHotkey();
    return;
  }
  UpdateHotkeyConfig();
  if (hotkey_running_ && hotkey_registered_ == config_.hotkey) return;
  StopHotkey();
  hotkey_registered_ = config_.hotkey;
  hotkey_running_ = true;
  hotkey_thread_ = std::thread([this, combo]() {
    hotkey_thread_id_ = static_cast<unsigned long>(::GetCurrentThreadId());
    std::string diag;
    cea::RunHotkeyLoop(combo, &MainWindow::OnBackgroundHotkey, this, &diag);
  });
  while (hotkey_thread_id_ == 0) ::Sleep(1);
  SetStatus(locale_.Format(cea::keys::kLogHotkeyOn,
                           cea::HotkeyToString(combo)));
}

void MainWindow::ApplyWindowIcon() {
  HWND hwnd = AppWindowHandle();
  if (!hwnd) return;
  if (!g_original_wnd_proc) {
    g_original_wnd_proc = reinterpret_cast<WNDPROC>(
        ::SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                            reinterpret_cast<LONG_PTR>(&TitlebarWndProc)));
  }
  g_tray_hwnd = hwnd;
  AddTrayIcon();
  LONG style = ::GetWindowLongW(hwnd, GWL_STYLE);
  style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
  ::SetWindowLongW(hwnd, GWL_STYLE, style);

  typedef unsigned int(WINAPI* FnGetDpiForWindow)(HWND);
  unsigned int dpi = 0;
  cea::DynamicLibrary user32;
  if (user32.Open("user32.dll")) {
    FnGetDpiForWindow fn = user32.ProcAs<FnGetDpiForWindow>("GetDpiForWindow");
    if (fn) dpi = fn(hwnd);
  }
  if (dpi < 96) {
    HDC dc = ::GetDC(0);
    if (dc) {
      dpi = static_cast<unsigned int>(::GetDeviceCaps(dc, LOGPIXELSX));
      ::ReleaseDC(0, dc);
    }
  }
  if (dpi < 96) dpi = 96;
  const int width = ::MulDiv(560, static_cast<int>(dpi), 96);
  const int height = ::MulDiv(820, static_cast<int>(dpi), 96);
  g_base_width = width;
  g_base_height = height;
  /*
   Keep enough room for the 200 DIP combo boxes in the two-column grids;
   otherwise the right-hand drop-down button is clipped on narrow windows.
  */
  g_min_width = ::MulDiv(kModernMinWidthDip, static_cast<int>(dpi), 96);
  /*
   400 DIP is ~49% of the 820 DIP default, matching the smallest usable
   client area at 125% DPI (501 px of a 1025 px default window).
  */
  g_min_height = ::MulDiv(400, static_cast<int>(dpi), 96);
  g_max_width = width * 150 / 100;
  RECT work = {0, 0, 0, 0};
  if (::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0) &&
      work.bottom > work.top)
    g_max_height = work.bottom - work.top;
  const int screen_w = ::GetSystemMetrics(SM_CXSCREEN);
  const int screen_h = ::GetSystemMetrics(SM_CYSCREEN);
  ::SetWindowPos(hwnd, nullptr, (screen_w - width) / 2, (screen_h - height) / 2,
                 width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  HICON icon = reinterpret_cast<HICON>(::LoadImageW(
      ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
      LR_DEFAULTCOLOR | LR_DEFAULTSIZE));
  if (!icon) return;
  ::SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
  ::SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
}

void MainWindow::LoadState() {
  std::string diag;
  const cea::AppPaths paths = cea::ResolveAppPaths(&diag);
  locale_root_ = paths.locale_root;
  res_root_ = paths.res_root;
  config_path_ = paths.config_path;

  std::string err;
  cea::LoadConfig(config_path_, &config_, &err);
  if (!cea::IsSupportedLanguage(config_.language)) {
    config_.language = "auto";
  }
  if (!LoadLanguage(config_.language)) {
    LoadLanguage("en-US");
  }
  cea::ApplyOutputPolicy(config_);
  ApplyUiFont();
  if (!config_.toast.aumid.empty()) {
    cea::SetExplicitAppUserModelId(config_.toast.aumid, &diag);
  }
  ApplyTheme();
  ApplyTexts();
  SyncControlsFromConfig();
  ApplyRtlLayout();
  ApplyAnimationSettings();
  const cea::OsIdentity os = cea::DetectOsIdentity();
  SetStatus(locale_.Format(cea::keys::kLogOsBranch, os.name,
      cea::caps::RuntimeLineLabel(cea::caps::RuntimeLine::kModern)));
  if (os.prerelease) SetStatus(locale_.Get(cea::keys::kLogOsPrerelease));
  if (os.server) SetStatus(locale_.Get(cea::keys::kLogOsServer));
  g_geometry_config = &config_;
  g_geometry_config_path = config_path_;
  ApplyModernWindowGeometry();
}

int MainWindow::LanguageIndexFor(std::string const& lang) const {
  for (std::size_t i = 1; i < language_codes_.size(); ++i) {
    if (language_codes_[i] == lang) return static_cast<int>(i);
  }
  return 0;
}

std::string MainWindow::LanguageCodeAt(int index) const {
  if (index > 0 && index < static_cast<int>(language_codes_.size()))
    return language_codes_[index];
  return "auto";
}

void MainWindow::RebuildLanguageCombo() {
  const bool previous = suppress_events_;
  suppress_events_ = true;
  std::vector<std::string> codes = AvailableLanguageCodes(locale_root_);
  language_codes_.clear();
  language_codes_.push_back("auto");
  for (std::size_t i = 0; i < codes.size(); ++i)
    language_codes_.push_back(codes[i]);

  const cea::LayoutDirection dir = cea::ConfigLayoutDirection(config_);
  const bool ui_rtl = dir == cea::kLayoutForceRtl ||
      (dir == cea::kLayoutByLanguage && cea::IsRtlLanguage(config_.language));
  LanguageCombo().Items().Clear();
  for (std::size_t i = 0; i < language_codes_.size(); ++i) {
    ComboBoxItem item;
    item.Tag(box_value(ToHString(language_codes_[i])));
    item.Content(box_value(ToHString(i == 0
        ? locale_.Get(cea::keys::kSettingsFollowSystem)
        : LanguageDisplayName(language_codes_[i], locale_root_))));
    const bool rtl = i == 0 ? ui_rtl : cea::IsRtlLanguage(language_codes_[i]);
    item.FlowDirection(rtl ? FlowDirection::RightToLeft
                           : FlowDirection::LeftToRight);
    LanguageCombo().Items().Append(item);
  }
  LanguageCombo().SelectedIndex(LanguageIndexFor(config_.language));
  suppress_events_ = previous;
}

bool MainWindow::LoadLanguage(std::string const& lang) {
  std::string err;
  const std::string path = cea::JoinPath(locale_root_, cea::LocaleFileName(lang));
  if (!locale_.LoadFromFile(path, &err)) return false;
  locale_.StripAccelerators();
  config_.language = lang;
  return true;
}

void MainWindow::ApplyCustomNameVisibility() {
  CustomNamePanel().Visibility(config_.custom_file_name
      ? Visibility::Visible : Visibility::Collapsed);
}

void MainWindow::ApplyUiFont() {
  const std::string list = config_.system_font ? std::string() :
      cea::UiFontFamilyList(config_.language, locale_.Get("font"),
                            locale_.Get("font-fallback"));
  if (list.empty()) {
    NavView().ClearValue(Control::FontFamilyProperty());
    StatusText().ClearValue(TextBlock::FontFamilyProperty());
    return;
  }
  const FontFamily family(winrt::hstring(cea::Utf8ToWide(list)));
  NavView().FontFamily(family);
  StatusText().FontFamily(family);
}

void MainWindow::ApplyTheme() {
  ElementTheme theme = ElementTheme::Default;
  if (config_.dark_mode == "on") theme = ElementTheme::Dark;
  else if (config_.dark_mode == "off") theme = ElementTheme::Light;
  RootGrid().RequestedTheme(theme);
  g_titlebar_mode = config_.dark_mode;
  ApplyTitlebarTheme(AppWindowHandle(), g_titlebar_mode);
}

void MainWindow::ApplyRtlLayout() {
  const cea::LayoutDirection dir = cea::ConfigLayoutDirection(config_);
  const bool rtl = dir == cea::kLayoutForceRtl ||
      (dir == cea::kLayoutByLanguage && cea::IsRtlLanguage(config_.language));
  RootGrid().FlowDirection(rtl ? FlowDirection::RightToLeft
                               : FlowDirection::LeftToRight);
}

void MainWindow::ApplyTexts() {
  suppress_events_ = true;
  Title(L"Crazy Error Asseter");

  NavHome().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavHome))));
  NavCapture().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavCapture))));
  NavToast().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavToast))));
  NavDialog().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavDialog))));
  NavUac().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavUac))));
  NavSettings().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavSettings))));
  NavAbout().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowNavAbout))));

  HomeTitleText().Text(ToHString(cea::keys::kAppBrand));
  HomeSubtitleText().Text(ToHString(locale_.Get(cea::keys::kHomeSubtitle)));

  CardCaptureTitle().Text(ToHString(locale_.Get(cea::keys::kWindowNavCapture)));
  CardToastTitle().Text(ToHString(locale_.Get(cea::keys::kWindowNavToast)));
  CardDialogTitle().Text(ToHString(locale_.Get(cea::keys::kWindowNavDialog)));
  CardIconsTitle().Text(ToHString(locale_.Get(cea::keys::kCaptureDesktopIcons)));
  CardComposeTitle().Text(ToHString(locale_.Get(cea::keys::kWindowCompose)));
  CardSettingsTitle().Text(ToHString(locale_.Get(cea::keys::kSettingsTitle)));

  CardCaptureDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardCaptureDesc)));
  CardToastDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardToastDesc)));
  CardDialogDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardDialogDesc)));
  CardIconsDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardIconsDesc)));
  CardComposeDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardComposeDesc)));
  CardSettingsDesc().Text(ToHString(locale_.Get(cea::keys::kWindowCardSettingsDesc)));

  BtnCardCapture().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardOpenCapture))));
  BtnCardToast().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardOpenToast))));
  BtnCardDialog().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardOpenDialog))));
  BtnQuickDesktopIcons().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardCaptureIcons))));
  BtnCardCompose().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardMergeBmps))));
  BtnCardSettings().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCardOpenSettings))));

  LabelCaptureHeader().Text(ToHString(locale_.Get(cea::keys::kWindowCaptureOptions)));
  HotkeyGroupHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsGroupHotkey)));
  SetHeader(HotkeyKeyCombo(), ToHString(locale_.Get(cea::keys::kHotkeyKey)));
  std::vector<winrt::hstring> hotkey_keys;
  hotkey_keys.push_back(winrt::hstring(L"PRINTSCREEN"));
  hotkey_keys.push_back(winrt::hstring(L"ESC"));
  hotkey_keys.push_back(winrt::hstring(L"SPACE"));
  hotkey_keys.push_back(winrt::hstring(L"TAB"));
  hotkey_keys.push_back(winrt::hstring(L"ENTER"));
  hotkey_keys.push_back(winrt::hstring(L"BACKSPACE"));
  for (int f = 1; f <= 12; ++f) {
    hotkey_keys.push_back(winrt::hstring(L"F" + std::to_wstring(f)));
  }
  for (char c = 'A'; c <= 'Z'; ++c) {
    hotkey_keys.push_back(winrt::hstring(std::wstring(1, static_cast<wchar_t>(c))));
  }
  FillCombo(HotkeyKeyCombo(), hotkey_keys);
  SetHeader(TargetCombo(), ToHString(locale_.Get(cea::keys::kWindowCaptureTarget)));
  TaskbarSeparateCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCaptureTaskbar))));
  KeepCeaCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kCaptureKeepCea))));
  ToastIconHintText().Text(ToHString(locale_.Get(cea::keys::kToastPageIconFallback)));
  SetHeader(CaptureMethodCombo(), ToHString(locale_.Get(cea::keys::kWindowCaptureMethod)));
  IconsDelayHeader().Text(ToHString(locale_.Get(cea::keys::kWindowCaptureIconsDelay)));
  HotkeyCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowHotkeyEnable))));
  BtnCaptureNow().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowCaptureNow))));
  ComposeSectionHeader().Text(ToHString(locale_.Get(cea::keys::kComposeTitle)));
  SetHeader(WhiteImageBox(), ToHString(locale_.Get(cea::keys::kComposeWhite)));
  SetHeader(BlackImageBox(), ToHString(locale_.Get(cea::keys::kComposeBlack)));
  SetHeader(ComposeOutputBox(), ToHString(locale_.Get(cea::keys::kComposeOutput)));
  BtnBrowseWhite().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnBrowseBlack().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnBrowseComposeOutput().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnComposeExport().Content(box_value(ToHString(locale_.Get(cea::keys::kComposeExport))));

  LabelUacHeader().Text(ToHString(locale_.Get(cea::keys::kUacTitle)));
  UacSubtitleText().Text(ToHString(locale_.Get(cea::keys::kUacSubtitle)));
  SetHeader(UacDisplayNameBox(), ToHString(locale_.Get(cea::keys::kUacPageDisplayName)));
  SetHeader(UacPublisherBox(), ToHString(locale_.Get(cea::keys::kUacPagePublisher)));
  SetHeader(UacSignCombo(), ToHString(locale_.Get(cea::keys::kUacPageSign)));
  SetHeader(UacFileNameBox(), ToHString(locale_.Get(cea::keys::kUacPageFileName)));
  SetHeader(UacParametersBox(), ToHString(locale_.Get(cea::keys::kUacPageParameters)));
  SetHeader(UacOutputDirBox(), ToHString(locale_.Get(cea::keys::kUacPageOutputDir)));
  BtnBrowseUacOutputDir().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SetHeader(UacIconBox(), ToHString(locale_.Get(cea::keys::kUacPageIcon)));
  BtnBrowseUacIcon().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnGenerateUac().Content(box_value(ToHString(locale_.Get(cea::keys::kUacPageGenerate))));
  UacHintText().Text(ToHString(locale_.Get(cea::keys::kUacPageHint)));
  UacAdminHintText().Text(ToHString(locale_.Get(cea::keys::kUacPageAdminHint)));
  BtnUacRestartAdmin().Content(
      box_value(ToHString(locale_.Get(cea::keys::kWindowRestartElevated))));
  UpdateUacAdminHint();
  FillCombo(UacSignCombo(), LocalizedItems(locale_, {
      cea::keys::kUacPageUnsigned, cea::keys::kUacPageSigned,
      cea::keys::kUacPageBlocked}));

  LabelToastHeader().Text(ToHString(locale_.Get(cea::keys::kWindowGroupToast)));
  SetHeader(ToastSourceBox(), ToHString(locale_.Get(cea::keys::kWindowToastSource)));
  BtnPickApp().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowToastPickApp))));
  SetHeader(ToastAumidBox(), ToHString(locale_.Get(cea::keys::kWindowToastAumid)));
  SetHeader(ToastAttributionBox(),
            ToHString(locale_.Get(cea::keys::kToastPageAttribution)));
  BtnClearRegistrations().Content(box_value(
      ToHString(locale_.Get(cea::keys::kToastPageUnregister))));
  SetHeader(ToastTitleBox(), ToHString(locale_.Get(cea::keys::kWindowToastTitle)));
  SetHeader(ToastBodyBox(), ToHString(locale_.Get(cea::keys::kWindowToastBody)));
  SetHeader(ToastButton1Box(), ToHString(locale_.Get(cea::keys::kWindowToastButton1)));
  SetHeader(ToastButton2Box(), ToHString(locale_.Get(cea::keys::kWindowToastButton2)));
  SetHeader(ToastImage1Box(), ToHString(locale_.Get(cea::keys::kWindowToastImage1)));
  SetHeader(ToastImage2Box(), ToHString(locale_.Get(cea::keys::kWindowToastImage2)));
  ToastIconHeader().Text(ToHString(locale_.Get(cea::keys::kWindowToastIcon)));
  BtnBrowseIcon().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowToastBrowseIcon))));
  BtnBrowseImage1().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnBrowseImage2().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  g_tray_open_text = cea::Utf8ToWide(locale_.Get(cea::keys::kTrayOpen));
  g_tray_exit_text = cea::Utf8ToWide(locale_.Get(cea::keys::kTrayExit));
  NavExit().Content(box_value(ToHString(locale_.Get(cea::keys::kTrayExit))));
  BtnUseAppIcon().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowToastUseAppIcon))));
  BtnExportXml().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowToastXmlButton))));
  BtnPreviewToast().Content(box_value(ToHString(locale_.Get(cea::keys::kWindowToastGenerateButton))));
  BtnLoadToastXml().Content(box_value(ToHString(locale_.Get(cea::keys::kToastPageLoadXml))));
  SetHeader(ToastPresetCombo(), ToHString(locale_.Get(cea::keys::kToastPagePreset)));
  std::vector<winrt::hstring> presets;
  presets.push_back(ToHString(locale_.Get(cea::keys::kToastPagePresetAuto)));
  for (unsigned int i = 0; i < cea::ToastPresetCount(); ++i)
    presets.push_back(ToHString(cea::ToastPresetName(i)));
  FillCombo(ToastPresetCombo(), presets);
  SetHeader(ToastAppListCombo(),
            ToHString(locale_.Get(cea::keys::kToastPageAppList)));
  if (apps_loaded_) {
    FillInstalledApps();
  } else {
    FillCombo(ToastAppListCombo(), std::vector<winrt::hstring>{
        ToHString(locale_.Get(cea::keys::kWindowToastKindNone))});
  }
  SetHeader(ToastScenarioCombo(), ToHString(locale_.Get(cea::keys::kToastPageScenario)));
  SetHeader(ToastDurationCombo(), ToHString(locale_.Get(cea::keys::kToastPageDuration)));
  SetHeader(ToastDropdownBox(), ToHString(locale_.Get(cea::keys::kToastPageDropdown)));
  SetHeader(ToastProgressValueBox(), ToHString(locale_.Get(cea::keys::kToastPageProgressValue)));
  SetHeader(ToastProgressStatusBox(), ToHString(locale_.Get(cea::keys::kToastPageProgressStatus)));
  SetHeader(ToastLaunchBox(), ToHString(locale_.Get(cea::keys::kToastPageLaunch)));
  SetHeader(ToastXmlBox(), ToHString(locale_.Get(cea::keys::kToastPageXml)));
  ToastSilentCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kToastPageSilent))));
  ToastMoreOptionsCheck().Content(box_value(
      ToHString(locale_.Get(cea::keys::kToastPageMoreOptions))));
  ToastShowAttributionCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kToastPageShowAttribution))));
  FillCombo(ToastScenarioCombo(), LocalizedItems(locale_, {
      cea::keys::kToastPageScenarioDefault, cea::keys::kToastPageScenarioAlarm,
      cea::keys::kToastPageScenarioReminder, cea::keys::kToastPageScenarioCall}));
  FillCombo(ToastDurationCombo(), LocalizedItems(locale_, {
      cea::keys::kToastPageScenarioDefault, cea::keys::kToastPageDurationShort,
      cea::keys::kToastPageDurationLong}));

  LabelDialogHeader().Text(ToHString(locale_.Get(cea::keys::kWindowGroupDialog)));
  SetHeader(DialogModeCombo(), ToHString(locale_.Get(cea::keys::kWindowDialogMode)));
  SetHeader(DialogApiCombo(), ToHString(locale_.Get(cea::keys::kWindowDialogApiType)));
  SetHeader(DialogTitleBox(), ToHString(locale_.Get(cea::keys::kWindowDialogTitle)));
  SetHeader(DialogInstructionBox(), ToHString(locale_.Get(cea::keys::kWindowDialogInstruction)));
  SetHeader(DialogContentBox(), ToHString(locale_.Get(cea::keys::kWindowDialogContent)));
  SetHeader(DialogTitleIconKindCombo(), ToHString(locale_.Get(cea::keys::kDialogTitleIcon)));
  SetHeader(DialogBodyIconKindCombo(), ToHString(locale_.Get(cea::keys::kDialogBodyIcon)));
  SetHeader(DialogBarCombo(), ToHString(locale_.Get(cea::keys::kWindowDialogBar)));
  BtnPreviewDialog().Content(box_value(ToHString(locale_.Get(cea::keys::kDialogGenerate))));
  BtnDialogExportTpl().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonExportTemplate))));
  BtnDialogImportTpl().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonImportTemplate))));
  SetHeader(DialogTemplateFormatCombo(),
            ToHString(locale_.Get(cea::keys::kDialogTemplateFormat)));
  FillCombo(DialogTemplateFormatCombo(), LocalizedItems(locale_, {
      cea::keys::kDialogTemplateIni, cea::keys::kDialogTemplateAhk,
      cea::keys::kDialogTemplateVbs}));
  BtnResetDialogCustom().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogButtonReset))));

  LabelSettingsHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsTitle)));
  CaptureSubtitleText().Text(ToHString(locale_.Get(cea::keys::kCaptureSubtitle)));
  ToastSubtitleText().Text(ToHString(locale_.Get(cea::keys::kToastSubtitle)));
  DialogSubtitleText().Text(ToHString(locale_.Get(cea::keys::kDialogSubtitle)));
  SettingsSubtitleText().Text(ToHString(locale_.Get(cea::keys::kSettingsSubtitle)));
  GeneralHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsGroupGeneral)));
  FilesHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsGroupFiles)));
  ShotOptionsHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsShotOptions)));
  SetHeader(OutputDirBox(), ToHString(locale_.Get(cea::keys::kSettingsOutputDir)));
  BtnBrowseOutput().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SortCheck().Content(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsSort))));
  CustomNameCheck().Content(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsCustomFileName))));
  SetHeader(FileNamePatternBox(),
      ToHString(locale_.Get(cea::keys::kSettingsFileNamePattern)));
  SetHeader(DesktopNamePatternBox(),
      ToHString(locale_.Get(cea::keys::kSettingsDesktopNamePattern)));
  SetHeader(FileNameTimeFormatBox(),
      ToHString(locale_.Get(cea::keys::kSettingsFileNameTimeFormat)));
  SetHeader(FileNameFocusedBox(),
      ToHString(locale_.Get(cea::keys::kSettingsFileNameFocused)));
  SetHeader(FileNameUnfocusedBox(),
      ToHString(locale_.Get(cea::keys::kSettingsFileNameUnfocused)));
  SetHeader(LanguageCombo(), ToHString(locale_.Get(cea::keys::kSettingsLanguage)));
  RebuildLanguageCombo();
  SetHeader(DarkModeCombo(), ToHString(locale_.Get(cea::keys::kShotColorMode)));
  SetHeader(CloseActionCombo(),
      ToHString(locale_.Get(cea::keys::kSettingsCloseAction)));
  EnableAnimationsCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kSettingsEnableAnimations))));
  ConfirmExitCheck().Content(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsConfirmExit))));
  ShowLogCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kSettingsShowLog))));
  ShotNotifyCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kSettingsNotifyOnCapture))));
  LogHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsLogHeader)));
  BtnClearLog().Content(box_value(ToHString(locale_.Get(cea::keys::kSettingsLogClear))));
  BtnExportLog().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonExportLog))));
  AdvancedHeader().Text(ToHString(locale_.Get(cea::keys::kSettingsAdvancedGroup)));
  BtnPrepareLocale().Content(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsAdvancedPrepareLocale))));
  BtnResetSettings().Content(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsAdvancedReset))));
  BtnSystemFont().Content(box_value(ToHString(locale_.Get(
      config_.system_font ? cea::keys::kSettingsAdvancedSystemFontOff
                          : cea::keys::kSettingsAdvancedSystemFont))));
  LayoutDirectionCombo().Header(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsLayoutDirection))));
  if (NameHintPanel().Visibility() == Visibility::Visible)
    ShowNameHint(name_hint_desktop_);
  else name_hint_desktop_ = false;

  LabelShotHeader().Text(ToHString(locale_.Get(cea::keys::kShotOptions)));
  ShotOutputActiveCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kShotOutputActive))));
  ShotOutputInactiveCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kShotOutputInactive))));
  ShotMaskCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kShotOutputMask))));
  ShotCursorCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kShotCursor))));
  ShotClipboardCheck().Content(box_value(ToHString(locale_.Get(cea::keys::kShotClipboard))));

  AboutAppNameText().Text(ToHString(cea::keys::kAppBrand));
  {
    std::vector<unsigned char> icon_bytes;
    if (cea::ReadEmbeddedAssetByName("Square150x150Logo.scale-200.png",
                                     &icon_bytes)) {
      LoadImageBytes(AboutAppIcon(), icon_bytes);
    }
  }
  AboutIntroText().Text(ToHString(locale_.Get(cea::keys::kAboutIntro)));
  const std::string version = cea::EmbeddedVersion();
  AboutVersionText().Text(ToHString(locale_.Get(cea::keys::kAboutVersion) +
      (version.empty() ? std::string() : " " + version)));
  AboutProjectHomeLink().Content(
      box_value(ToHString(locale_.Get(cea::keys::kAboutProjectHome))));
  AboutCheckUpdateLink().Content(
      box_value(ToHString(locale_.Get(cea::keys::kAboutCheckUpdate))));
  AboutAuthorsHeader().Text(ToHString(locale_.Get(cea::keys::kAboutAuthors)));
  AboutTrailblazersHeader().Text(ToHString(locale_.Get(cea::keys::kAboutTrailblazers)));
  AboutContributorsHeader().Text(ToHString(locale_.Get(cea::keys::kAboutContributors)));
  AboutThanksHeader().Text(ToHString(locale_.Get(cea::keys::kAboutThanks)));

  const std::string translator = locale_.Get(cea::keys::kMetaTranslator);
  LanguageTranslatorText().Text(
      ToHString(locale_.Format(cea::keys::kWindowLanguageTranslator, translator)));

  FillCombo(TargetCombo(), LocalizedItems(locale_, {
      cea::keys::kCaptureWindow, cea::keys::kCaptureDesktop}));
  FillCombo(CaptureMethodCombo(), LocalizedItems(locale_, {
      cea::keys::kWindowCaptureMethodOverlay,
      cea::keys::kWindowCaptureMethodFocus}));
  FillCombo(DarkModeCombo(), LocalizedItems(locale_, {
      cea::keys::kSettingsFollowSystem, cea::keys::kShotColorDark,
      cea::keys::kShotColorLight}));
  FillCombo(CloseActionCombo(), LocalizedItems(locale_, {
      cea::keys::kSettingsCloseActionExit,
      cea::keys::kSettingsCloseActionTray}));
  FillCombo(LayoutDirectionCombo(), LocalizedItems(locale_, {
      cea::keys::kSettingsLayoutByLanguage,
      cea::keys::kSettingsLayoutForceLtr,
      cea::keys::kSettingsLayoutForceRtl}));
  FillCombo(ToastKind1Combo(), LocalizedItems(locale_, {
      cea::keys::kWindowToastKindNone, cea::keys::kWindowToastKindInline,
      cea::keys::kWindowToastKindHero, cea::keys::kWindowToastKindCircle,
      cea::keys::kWindowToastKindSquare}));
  FillCombo(ToastKind2Combo(), LocalizedItems(locale_, {
      cea::keys::kWindowToastKindNone, cea::keys::kWindowToastKindInline,
      cea::keys::kWindowToastKindHero, cea::keys::kWindowToastKindCircle,
      cea::keys::kWindowToastKindSquare}));
  FillCombo(DialogModeCombo(), LocalizedItems(locale_, {
      cea::keys::kWindowDialogModeMagicBox,
      cea::keys::kSpecialMode,
      cea::keys::kWindowDialogModeContent}));
  api_names_ = cea::AvailableDialogApis();
  special_type_ids_ = cea::AvailableSpecialTypes(CurrentOsVersion());
  if (delay_auto_placeholder_) {
    IconsDelayBox().Text(
        ToHString(locale_.Get(cea::keys::kWindowCaptureDelayAuto)));
  }
  if (icon_follow_placeholder_) {
    ToastIconBox().Text(
        ToHString(locale_.Get(cea::keys::kWindowToastUseAppIcon)));
  }
  FillCombo(DialogButtonsCombo(), LocalizedItems(locale_, {
      cea::keys::kWindowDialogButtonsOk,
      cea::keys::kWindowDialogButtonsOkCancel,
      cea::keys::kWindowDialogButtonsYesNo,
      cea::keys::kWindowDialogButtonsRetryCancel}));
  DialogButtonsCombo().Header(nullptr);
  FillCombo(DialogBarCombo(), LocalizedItems(locale_, {
      cea::keys::kWindowDialogBarNone, cea::keys::kWindowDialogBarBlue,
      cea::keys::kWindowDialogBarYellow, cea::keys::kWindowDialogBarRed,
      cea::keys::kWindowDialogBarGreen, cea::keys::kWindowDialogBarGray}));
  const std::vector<winrt::hstring> icon_kinds = LocalizedItems(locale_, {
      cea::keys::kWindowDialogIconNone, cea::keys::kWindowDialogIconInfo,
      cea::keys::kWindowDialogIconWarning, cea::keys::kWindowDialogIconError,
      cea::keys::kWindowDialogIconQuestion, cea::keys::kWindowDialogIconCustom});
  FillCombo(DialogTitleIconKindCombo(), icon_kinds);
  FillCombo(DialogBodyIconKindCombo(), icon_kinds);
  DialogButtonsHeader().Text(ToHString(locale_.Get(cea::keys::kWindowDialogButtons)));
  BtnSetOk().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonOk))));
  BtnSetCancel().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonCancel))));
  BtnSetYes().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonYes))));
  BtnSetNo().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonNo))));
  BtnSetRetry().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonRetry))));
  BtnSetApply().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonApply))));
  BtnSetBrowse().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  BtnSetClose().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonClose))));
  BtnSetHelp().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonHelp))));
  BtnSetIgnore().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonIgnore))));
  DialogButtonsCustomCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogButtonsCustom))));
  DialogShowExternalCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogWindowDraggable))));
  DialogShowTitlebarCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogShowTitleBar))));
  DialogShowTitleCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogShowTitle))));
  DialogShowInstructionCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogShowInstruction))));
  DialogShowContentCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogShowContent))));
  BtnDialogButtonAdd().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogButtonAdd))));
  FillFontCombo();

  SetHeader(DialogWidthCombo(), ToHString(locale_.Get(cea::keys::kDialogTitlebarWidth)));
  SetHeader(DialogTitleIconBox(), ToHString(locale_.Get(cea::keys::kDialogTitleIcon)));
  BtnBrowseTitleIcon().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SetHeader(DialogTitleIconIndexCombo(), ToHString(locale_.Get(cea::keys::kDialogIconFile)));
  SetHeader(DialogBodyIconBox(), ToHString(locale_.Get(cea::keys::kDialogBodyIcon)));
  BtnBrowseBodyIcon().Content(box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SetHeader(DialogBodyIconIndexCombo(), ToHString(locale_.Get(cea::keys::kDialogIconFile)));
  SetHeader(DialogFontFaceCombo(), ToHString(locale_.Get(cea::keys::kDialogFontFace)));
  SetHeader(DialogFontSizeBox(), ToHString(locale_.Get(cea::keys::kDialogFontSize)));

  SetHeader(SpecialWinverAppBox(), ToHString(locale_.Get(cea::keys::kSpecialProgram)));
  SetHeader(SpecialWinverTextBox(), ToHString(locale_.Get(cea::keys::kSpecialWinverText)));
  SetHeader(SpecialBsodTitleBox(), ToHString(locale_.Get(cea::keys::kWindowDialogTitle)));
  SetHeader(SpecialBsodTextBox(), ToHString(locale_.Get(cea::keys::kWindowDialogContent)));
  SetHeader(SpecialBsodColorCombo(), ToHString(locale_.Get(cea::keys::kSpecialBsodColor)));
  SetHeader(SpecialBsodColorValueBox(), ToHString(locale_.Get(cea::keys::kSpecialBsodColorValue)));
  FillCombo(SpecialBsodColorCombo(), SpecialColorItems(locale_));
  SetHeader(SpecialStopIconBox(), ToHString(locale_.Get(cea::keys::kSpecialStopProgramIcon)));
  BtnBrowseSpecialStopIcon().Content(
      box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SetHeader(SpecialStopTitleIconBox(), ToHString(locale_.Get(cea::keys::kSpecialStopTitleIcon)));
  BtnBrowseSpecialStopTitleIcon().Content(
      box_value(ToHString(locale_.Get(cea::keys::kButtonBrowse))));
  SetHeader(SpecialStopIconIndexCombo(), ToHString(locale_.Get(cea::keys::kDialogIconFile)));
  SetHeader(SpecialStopTitleIconIndexCombo(), ToHString(locale_.Get(cea::keys::kDialogIconFile)));
  SetHeader(SpecialStopCountCombo(), ToHString(locale_.Get(cea::keys::kSpecialStopOptionCount)));
  BtnSpecialAddOption().Content(
      box_value(ToHString(locale_.Get(cea::keys::kDialogButtonAdd))));
  FillCombo(SpecialStopCountCombo(),
      {winrt::hstring(L"1"), winrt::hstring(L"2"), winrt::hstring(L"3"),
       winrt::hstring(L"4"), winrt::hstring(L"5")});
  const std::vector<TextBox> option_boxes = {
      SpecialOption1Box(), SpecialOption2Box(), SpecialOption3Box(),
      SpecialOption4Box(), SpecialOption5Box()};
  for (std::size_t i = 0; i < option_boxes.size(); ++i) {
    SetHeader(option_boxes[i], ToHString(locale_.Format(
        cea::keys::kSpecialStopOption, std::to_string(i + 1))));
    option_boxes[i].PlaceholderText(ToHString(
        cea::SpecialOptionDefault(locale_, static_cast<int>(i + 1))));
  }
  SetHeader(SpecialStopDetailBox(), ToHString(locale_.Get(cea::keys::kSpecialStopDetail)));
  SpecialShowDetailsCheck().Content(
      box_value(ToHString(locale_.Get(cea::keys::kSpecialShowDetails))));

  FillCombo(DialogWidthCombo(), LocalizedItems(locale_, {
      cea::keys::kDialogWidthWide, cea::keys::kDialogWidthNarrow}));
  FillCombo(DialogTitleIconIndexCombo(), IconChoices(config_.dialog_custom.title_icon_path));
  FillCombo(DialogBodyIconIndexCombo(), IconChoices(config_.dialog_custom.body_icon_path));
  FillCreditPanel(AboutAuthorsList(), "author.yaml");
  FillCreditPanel(AboutTrailblazersList(), "trailblazers.yaml");
  FillCreditPanel(AboutThanksList(), "specthanks.yaml");
  FillCreditPanel(AboutContributorsList(), "contributors.yaml");
  AboutAuthorsHeader().Visibility(AboutAuthorsList().Children().Size() > 0
      ? Visibility::Visible : Visibility::Collapsed);
  AboutTrailblazersHeader().Visibility(
      AboutTrailblazersList().Children().Size() > 0
          ? Visibility::Visible : Visibility::Collapsed);
  AboutThanksHeader().Visibility(AboutThanksList().Children().Size() > 0
      ? Visibility::Visible : Visibility::Collapsed);
  AboutContributorsHeader().Visibility(
      AboutContributorsList().Children().Size() > 0
          ? Visibility::Visible : Visibility::Collapsed);
  ApplyAboutColumns(ContentScroll().ViewportWidth() - 128.0);
  ApplyRtlLayout();
  suppress_events_ = false;
}

void MainWindow::FillCreditPanel(Grid const& panel,
                                 std::string const& yaml_file) {
  panel.Children().Clear();
  std::string err;
  std::vector<cea::CreditEntry> entries;
  if (!cea::LoadCreditList(cea::JoinPath(res_root_, yaml_file), &entries, &err)) {
    return;
  }
  const std::string display_lang = config_.language == "auto"
      ? cea::SystemLanguageCode() : config_.language;
  cea::SortCreditList(&entries, display_lang);
  for (auto const& entry : entries) {
    StackPanel row;
    row.Orientation(Orientation::Horizontal);
    row.Spacing(10);

    Ellipse avatar;
    avatar.FlowDirection(FlowDirection::LeftToRight);
    avatar.Width(44);
    avatar.Height(44);
    avatar.VerticalAlignment(VerticalAlignment::Center);
    if (!entry.avatar.empty()) {
      wchar_t module[MAX_PATH] = {0};
      ::GetModuleFileNameW(nullptr, module, MAX_PATH);
      std::wstring exe_dir(module);
      const std::wstring::size_type slash = exe_dir.find_last_of(L"\\/");
      if (slash != std::wstring::npos) exe_dir = exe_dir.substr(0, slash);
      const std::wstring packaged =
          exe_dir + L"\\Assets\\avatar\\" + cea::Utf8ToWide(entry.avatar);
      const std::wstring source = cea::Utf8ToWide(
          cea::JoinPath(cea::JoinPath(res_root_, "avatar"), entry.avatar));
      const std::wstring path =
          ::GetFileAttributesW(packaged.c_str()) != INVALID_FILE_ATTRIBUTES
              ? packaged : source;
      ImageBrush brush;
      brush.Stretch(Stretch::UniformToFill);
      avatar.Fill(brush);
      LoadAvatar(brush, path);
    }
    row.Children().Append(avatar);

    StackPanel text;
    text.Spacing(4);
    text.VerticalAlignment(VerticalAlignment::Center);
    TextBlock name;
    name.Text(ToHString(cea::CreditDisplayName(entry, display_lang)));
    name.FontSize(15);
    name.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    text.Children().Append(name);

    /*
     Only YAML entries with "content" get a description line. Without one the
     text stack is name + links, centered on the 44 px avatar like every row.
    */
    const std::string description =
        cea::CreditDisplayContent(entry, display_lang);
    if (!description.empty()) {
      TextBlock desc;
      desc.Text(ToHString(description));
      desc.FontSize(12);
      desc.Opacity(0.7);
      desc.TextWrapping(TextWrapping::Wrap);
      text.Children().Append(desc);
    }

    std::size_t link_count = entry.url_names.size();
    if (entry.url_links.size() < link_count) link_count = entry.url_links.size();
    if (link_count > 0) {
      StackPanel links;
      links.Orientation(Orientation::Horizontal);
      links.Spacing(4);
      for (std::size_t i = 0; i < link_count; ++i) {
        if (i > 0) {
          TextBlock bar;
          bar.Text(L"|");
          bar.FontSize(12);
          bar.Opacity(0.55);
          bar.VerticalAlignment(VerticalAlignment::Center);
          links.Children().Append(bar);
        }
        HyperlinkButton link;
        link.Content(box_value(ToHString(entry.url_names[i])));
        try {
          link.NavigateUri(
              winrt::Windows::Foundation::Uri(ToHString(entry.url_links[i])));
        } catch (...) {
          continue;
        }
        link.FontSize(12);
        link.Padding(Thickness(0, 0, 0, 0));
        link.Margin(Thickness(0, 0, 0, 0));
        links.Children().Append(link);
      }
      if (links.Children().Size() > 0) text.Children().Append(links);
    }
    row.Children().Append(text);
    panel.Children().Append(row);
  }
}

void MainWindow::SyncControlsFromConfig() {
  suppress_events_ = true;
  dialog_mode_index_ = config_.dialog_mode == "special" ? 1
      : (config_.dialog_mode == "winui" ? 2 : 0);
  dialog_api_index_ = 0;
  for (std::size_t i = 0; i < api_names_.size(); ++i) {
    if (api_names_[i] == config_.dialog_type) {
      dialog_api_index_ = static_cast<int>(i);
      break;
    }
  }
  special_type_index_ = 0;
  for (std::size_t i = 0; i < special_type_ids_.size(); ++i) {
    if (special_type_ids_[i] == config_.special_type) {
      special_type_index_ = static_cast<int>(i);
      break;
    }
  }
  SyncHotkeyControls();
  HotkeyCheck().IsChecked(config_.capture_mode == "hotkey");
  OutputDirBox().Text(ToHString(config_.output_dir));
  ConfirmExitCheck().IsChecked(config_.confirm_exit);
  SortCheck().IsChecked(config_.sort_by_source);
  LayoutDirectionCombo().SelectedIndex(
      static_cast<int>(cea::ConfigLayoutDirection(config_)));
  CustomNameCheck().IsChecked(config_.custom_file_name);
  FileNamePatternBox().Text(ToHString(config_.file_name_pattern));
  DesktopNamePatternBox().Text(ToHString(config_.desktop_name_pattern));
  FileNameTimeFormatBox().Text(ToHString(config_.file_name_time_format));
  FileNameFocusedBox().Text(ToHString(config_.file_name_focused));
  FileNameUnfocusedBox().Text(ToHString(config_.file_name_unfocused));
  ApplyCustomNameVisibility();

  ToastSourceBox().Text(ToHString(config_.toast.source));
  ToastAumidBox().Text(ToHString(cea::ClampAumid(config_.toast.aumid)));
  ToastAttributionBox().Text(ToHString(config_.toast.attribution));
  ToastTitleBox().Text(ToHString(config_.toast.title));
  ToastBodyBox().Text(ToHString(config_.toast.body));
  ToastButton1Box().Text(ToHString(config_.toast.button1));
  ToastButton2Box().Text(ToHString(config_.toast.button2));
  ToastImage1Box().Text(ToHString(config_.toast.image1.path));
  ToastImage2Box().Text(ToHString(config_.toast.image2.path));
  ToastShowAttributionCheck().IsChecked(config_.toast.show_attribution);
  ToastMoreOptionsCheck().IsChecked(config_.toast_more_options);
  ApplyToastOptionVisibility();
  SetToastIconHint(false);
  ToastSilentCheck().IsChecked(config_.toast.silent);
  ToastScenarioCombo().SelectedIndex(ComboDisplayIndex(
      ToastScenarioCombo(),
      IndexOf(kToastScenarios, 4, config_.toast.scenario)));
  ToastDurationCombo().SelectedIndex(ComboDisplayIndex(
      ToastDurationCombo(),
      IndexOf(kToastDurations, 3, config_.toast.duration)));
  ToastDropdownBox().Text(ToHString(config_.toast.dropdown));
  ToastProgressValueBox().Text(ToHString(config_.toast.progress_value));
  ToastProgressStatusBox().Text(ToHString(config_.toast.progress_status));
  ToastLaunchBox().Text(ToHString(config_.toast.launch));
  ToastXmlBox().Text(ToHString(config_.toast_xml));
  SetIconFollowStyle(false);
  ToastIconBox().Text(ToHString(config_.toast.app_icon));

  title_field_is_program_ = dialog_mode_index_ == 1 &&
      (config_.special_type == "stopped" ||
       config_.special_type == "not_responding");
  DialogTitleBox().Text(ToHString(title_field_is_program_
      ? config_.special_program : config_.dialog_title));
  DialogInstructionBox().Text(ToHString(config_.dialog_instruction));
  DialogContentBox().Text(ToHString(config_.dialog_content));

  ShowLogCheck().IsChecked(config_.show_log);
  EnableAnimationsCheck().IsChecked(config_.enable_animations);
  ShotNotifyCheck().IsChecked(config_.notify_on_capture);
  ApplyLogVisibility();
  LanguageCombo().SelectedIndex(LanguageIndexFor(config_.language));
  DarkModeCombo().SelectedIndex(config_.dark_mode == "off" ? 2
      : (config_.dark_mode == "auto" ? 0 : 1));
  CloseActionCombo().SelectedIndex(config_.close_action == "exit" ? 0 : 1);
  g_close_exits = config_.close_action == "exit";
  g_confirm_exit = config_.confirm_exit;

  TargetCombo().SelectedIndex(config_.capture_target == "desktop_icons" ? 1 : 0);
  TaskbarSeparateCheck().IsChecked(config_.desktop_taskbar_separate);
  KeepCeaCheck().IsChecked(config_.keep_cea_visible);
  ApplyCaptureTargetVisibility();
  CaptureMethodCombo().SelectedIndex(config_.capture_method == "focus" ? 1 : 0);
  IconsDelayBox().Text(ToHString(std::to_string(config_.desktop_icons_delay_ms)));
  WhiteImageBox().Text(ToHString(config_.white_image));
  BlackImageBox().Text(ToHString(config_.black_image));
  UacDisplayNameBox().Text(ToHString(config_.uac_display_name));
  UacPublisherBox().Text(ToHString(config_.uac_publisher));
  UacIconBox().Text(ToHString(cea::MakeIconSpec(config_.uac_icon, config_.uac_icon_index)));
  UacFileNameBox().Text(ToHString(config_.uac_file_name));
  UacParametersBox().Text(ToHString(config_.uac_parameters));
  UacOutputDirBox().Text(ToHString(config_.uac_output_dir));
  UacSignCombo().SelectedIndex(ComboDisplayIndex(
      UacSignCombo(),
      config_.uac_blocked_prompt ? 2 : (config_.uac_signed ? 1 : 0)));
  ApplyUacSignState();
  ComposeOutputBox().Text(ToHString(config_.compose_output_path));

  ToastKind1Combo().SelectedIndex(ComboDisplayIndex(
      ToastKind1Combo(), IndexOf(kImageKinds, 5, config_.toast.image1.kind)));
  ToastKind2Combo().SelectedIndex(ComboDisplayIndex(
      ToastKind2Combo(), IndexOf(kImageKinds, 5, config_.toast.image2.kind)));
  DialogModeCombo().SelectedIndex(dialog_mode_index_);
  DialogButtonsCombo().SelectedIndex(ComboDisplayIndex(
      DialogButtonsCombo(), IndexOf(kDialogButtons, 4, config_.dialog_buttons)));
  DialogApiCombo().SelectedIndex(ComboDisplayIndex(
      DialogApiCombo(), dialog_mode_index_ == 1
                            ? special_type_index_ : dialog_api_index_));
  DialogBarCombo().SelectedIndex(
      ComboDisplayIndex(DialogBarCombo(), dialog_bar_index_));
  ApplyDialogModeVisibility();
  DialogTitleIconKindCombo().SelectedIndex(
      IndexOf(kDialogIcons, 6, config_.dialog_title_icon_kind));
  DialogBodyIconKindCombo().SelectedIndex(
      IndexOf(kDialogIcons, 6, config_.dialog_body_icon_kind));
  ApplyDialogIconKindVisibility();
  DialogShowExternalCheck().IsChecked(config_.dialog_show_external);
  DialogShowTitlebarCheck().IsChecked(config_.dialog_show_titlebar);
  DialogShowTitleCheck().IsChecked(config_.dialog_show_title);
  DialogShowInstructionCheck().IsChecked(config_.dialog_show_instruction);
  DialogShowContentCheck().IsChecked(config_.dialog_show_content);
  DialogWidthCombo().SelectedIndex(ComboDisplayIndex(
      DialogWidthCombo(),
      config_.dialog_titlebar_width == "narrow" ? 1 : 0));
  DialogTitleIconBox().Text(ToHString(cea::MakeIconSpec(
      config_.dialog_custom.title_icon_path, config_.dialog_custom.title_icon_index)));
  DialogBodyIconBox().Text(ToHString(cea::MakeIconSpec(
      config_.dialog_custom.body_icon_path, config_.dialog_custom.body_icon_index)));
  SelectIconIndex(DialogTitleIconIndexCombo(),
                  config_.dialog_custom.title_icon_index);
  SelectIconIndex(DialogBodyIconIndexCombo(),
                  config_.dialog_custom.body_icon_index);
  SelectFontFace(config_.dialog_custom.font_face);
  ApplyIconIndexVisibility();
  font_size_auto_placeholder_ = false;
  DialogFontSizeBox().Text(ToHString(std::to_string(config_.dialog_custom.font_size)));
  ApplyButtonSetToControls();
  RebuildDialogButtonList();

  SpecialWinverAppBox().Text(ToHString(config_.special_winver_app));
  SpecialWinverTextBox().Text(ToHString(config_.special_winver_text));
  SpecialBsodTitleBox().Text(ToHString(config_.special_bsod_title));
  SpecialBsodTextBox().Text(ToHString(config_.special_bsod_text.empty()
      ? std::string(cea::DefaultBsodText()) : config_.special_bsod_text));
  SpecialBsodColorCombo().SelectedIndex(ComboDisplayIndex(
      SpecialBsodColorCombo(), SpecialColorIndex(config_.special_bsod_color)));
  SpecialBsodColorValueBox().Text(
      ToHString(config_.special_bsod_custom_color));
  SpecialStopIconBox().Text(ToHString(cea::MakeIconSpec(
      config_.special_stop_icon, config_.special_stop_icon_index)));
  SpecialStopTitleIconBox().Text(ToHString(cea::MakeIconSpec(
      config_.special_stop_title_icon, config_.special_stop_title_icon_index)));
  FillCombo(SpecialStopIconIndexCombo(),
            IconChoices(config_.special_stop_icon));
  FillCombo(SpecialStopTitleIconIndexCombo(),
            IconChoices(config_.special_stop_title_icon));
  SelectIconIndex(SpecialStopIconIndexCombo(),
                  config_.special_stop_icon_index);
  SelectIconIndex(SpecialStopTitleIconIndexCombo(),
                  config_.special_stop_title_icon_index);
  int count = config_.special_stop_option_count;
  if (count < 1 || count > 5) count = 3;
  SpecialStopCountCombo().SelectedIndex(count - 1);
  const std::vector<std::string> labels =
      SplitLabels(config_.special_stop_options, 5);
  const std::vector<TextBox> option_boxes = {
      SpecialOption1Box(), SpecialOption2Box(), SpecialOption3Box(),
      SpecialOption4Box(), SpecialOption5Box()};
  for (std::size_t i = 0; i < option_boxes.size(); ++i) {
    option_boxes[i].Text(ToHString(labels[i]));
  }
  SpecialStopDetailBox().Text(ToHString(config_.special_stop_detail));
  SpecialShowDetailsCheck().IsChecked(config_.special_show_details);

  const cea::WindowShotOptions& shot = config_.window_shot;
  ShotOutputActiveCheck().IsChecked(shot.save_active_transparent ||
                                    shot.save_active_dark ||
                                    shot.save_active_light);
  ShotOutputInactiveCheck().IsChecked(shot.save_inactive_transparent ||
                                      shot.save_inactive_dark ||
                                      shot.save_inactive_light);
  ShotMaskCheck().IsChecked(shot.save_mask);
  ShotCursorCheck().IsChecked(shot.capture_cursor);
  ShotClipboardCheck().IsChecked(shot.save_to_clipboard);

  ApplyDelayAutoPlaceholder();
  ApplyDefaultFontStyles();
  ApplyIconFollowPlaceholder();
  RefreshAutoToastXml();
  suppress_events_ = false;
}

void MainWindow::ReadControlsToConfig() {
  const int current_mode = DialogModeCombo().SelectedIndex();
  dialog_mode_index_ = current_mode >= 0 && current_mode < 3 ? current_mode : 0;
  config_.show_log = ShowLogCheck().IsChecked().GetBoolean();
  config_.notify_on_capture = ShotNotifyCheck().IsChecked().GetBoolean();
  ApplyLogVisibility();
  config_.hotkey = BuildHotkeyFromControls();
  HotkeyPreviewText().Text(
      ToHString(locale_.Format(cea::keys::kHotkeyCurrent, config_.hotkey)));
  config_.capture_mode = HotkeyCheck().IsChecked().GetBoolean() ? "hotkey" : "offline";
  config_.output_dir = FromHString(OutputDirBox().Text());
  config_.confirm_exit = ConfirmExitCheck().IsChecked().GetBoolean();
  config_.sort_by_source =
      SortCheck().IsChecked().GetBoolean();
  if (LayoutDirectionCombo().Items().Size() == 3) {
    const int direction = LayoutDirectionCombo().SelectedIndex();
    config_.force_ltr = direction == cea::kLayoutForceLtr;
    config_.force_rtl = direction == cea::kLayoutForceRtl;
  }
  config_.custom_file_name = CustomNameCheck().IsChecked().GetBoolean();
  config_.file_name_pattern = FromHString(FileNamePatternBox().Text());
  config_.desktop_name_pattern = FromHString(DesktopNamePatternBox().Text());
  config_.file_name_time_format = FromHString(FileNameTimeFormatBox().Text());
  config_.file_name_focused = FromHString(FileNameFocusedBox().Text());
  config_.file_name_unfocused = FromHString(FileNameUnfocusedBox().Text());
  const int target_index = TargetCombo().SelectedIndex();
  config_.capture_target = target_index == 1 ? "desktop_icons" : "window";
  config_.desktop_taskbar_separate = TaskbarSeparateCheck().IsChecked().GetBoolean();
  config_.keep_cea_visible = KeepCeaCheck().IsChecked().GetBoolean();
  ApplyCaptureTargetVisibility();
  config_.capture_method =
      CaptureMethodCombo().SelectedIndex() == 1 ? "focus" : "overlay";
  config_.white_image = FromHString(WhiteImageBox().Text());
  config_.black_image = FromHString(BlackImageBox().Text());
  config_.compose_output_path = FromHString(ComposeOutputBox().Text());
  const std::string delay_text = FromHString(IconsDelayBox().Text());
  char* end = nullptr;
  const long delay = std::strtol(delay_text.c_str(), &end, 10);
  if (end != delay_text.c_str() && delay >= 0 && delay <= 60000) {
    config_.desktop_icons_delay_ms = static_cast<unsigned int>(delay);
  }

  config_.toast.source = FromHString(ToastSourceBox().Text());
  config_.toast.aumid =
      cea::NormalizeUserAumid(FromHString(ToastAumidBox().Text()));
  config_.toast.attribution = FromHString(ToastAttributionBox().Text());
  config_.toast.title = FromHString(ToastTitleBox().Text());
  config_.toast.body = FromHString(ToastBodyBox().Text());
  config_.toast.button1 = FromHString(ToastButton1Box().Text());
  config_.toast.button2 = FromHString(ToastButton2Box().Text());
  config_.toast.image1.path = FromHString(ToastImage1Box().Text());
  config_.toast.image2.path = FromHString(ToastImage2Box().Text());
  const int kind1 = ComboSourceIndex(ToastKind1Combo(),
                                     ToastKind1Combo().SelectedIndex());
  const int kind2 = ComboSourceIndex(ToastKind2Combo(),
                                     ToastKind2Combo().SelectedIndex());
  config_.toast.image1.kind = kImageKinds[kind1 >= 0 && kind1 < 5 ? kind1 : 0];
  config_.toast.image2.kind = kImageKinds[kind2 >= 0 && kind2 < 5 ? kind2 : 0];
  config_.toast.app_icon = icon_follow_placeholder_
      ? config_.toast.app_path : FromHString(ToastIconBox().Text());
  config_.toast.show_attribution =
      ToastShowAttributionCheck().IsChecked().GetBoolean();
  config_.toast_more_options =
      ToastMoreOptionsCheck().IsChecked().GetBoolean();
  config_.toast.silent = ToastSilentCheck().IsChecked().GetBoolean();
  const int scenario = ComboSourceIndex(ToastScenarioCombo(),
                                        ToastScenarioCombo().SelectedIndex());
  const int duration = ComboSourceIndex(ToastDurationCombo(),
                                        ToastDurationCombo().SelectedIndex());
  config_.toast.scenario =
      kToastScenarios[scenario >= 0 && scenario < 4 ? scenario : 0];
  config_.toast.duration =
      kToastDurations[duration >= 0 && duration < 3 ? duration : 0];
  config_.toast.dropdown = FromHString(ToastDropdownBox().Text());
  config_.toast.progress_value = FromHString(ToastProgressValueBox().Text());
  config_.toast.progress_status = FromHString(ToastProgressStatusBox().Text());
  config_.toast.launch = FromHString(ToastLaunchBox().Text());
  const std::string toast_xml_text = FromHString(ToastXmlBox().Text());
  config_.toast_xml = toast_xml_text == auto_toast_xml_ ? "" : toast_xml_text;

  if (title_field_is_program_)
    config_.special_program = FromHString(DialogTitleBox().Text());
  else
    config_.dialog_title = FromHString(DialogTitleBox().Text());
  config_.dialog_instruction = FromHString(DialogInstructionBox().Text());
  config_.dialog_content = FromHString(DialogContentBox().Text());
  const int title_icon_kind = DialogTitleIconKindCombo().SelectedIndex();
  const int body_icon_kind = DialogBodyIconKindCombo().SelectedIndex();
  const int buttons = DialogButtonsComboIndex();
  config_.dialog_title_icon_kind =
      kDialogIcons[title_icon_kind >= 0 && title_icon_kind < 6 ? title_icon_kind : 0];
  config_.dialog_body_icon_kind =
      kDialogIcons[body_icon_kind >= 0 && body_icon_kind < 6 ? body_icon_kind : 1];
  config_.dialog_icon = config_.dialog_body_icon_kind == "custom"
      ? "none" : config_.dialog_body_icon_kind;
  config_.dialog_custom.title_icon_kind = config_.dialog_title_icon_kind;
  ApplyDialogIconKindVisibility();
  config_.dialog_buttons = kDialogButtons[buttons >= 0 && buttons < 4 ? buttons : 0];
  config_.dialog_button_set = CollectButtonSet();
  if (dialog_mode_index_ == 0) config_.dialog_button_set = config_.dialog_buttons;
  config_.dialog_buttons_custom = DialogButtonsCustomCheck().IsChecked().GetBoolean();
  config_.dialog_button_labels = CollectDialogButtonLabels();
  const int mode = DialogModeCombo().SelectedIndex();
  const int bar = ComboSourceIndex(DialogBarCombo(),
                                   DialogBarCombo().SelectedIndex());
  const int api = ComboSourceIndex(DialogApiCombo(),
                                   DialogApiCombo().SelectedIndex());
  const int previous_mode = dialog_mode_index_;
  dialog_mode_index_ = mode >= 0 && mode < 3 ? mode : 0;
  config_.dialog_mode = dialog_mode_index_ == 1 ? "special"
      : (dialog_mode_index_ == 2 ? "winui" : "classic");
  dialog_bar_index_ = bar >= 0 && bar < 6 ? bar : 0;
  if (dialog_mode_index_ == 1) {
    special_type_index_ =
        api >= 0 && api < static_cast<int>(special_type_ids_.size()) ? api : 0;
    config_.special_type =
        special_type_ids_[static_cast<std::size_t>(special_type_index_)];
  } else if (previous_mode != 1) {
    dialog_api_index_ = api >= 0 && api < static_cast<int>(api_names_.size())
                            ? api : 0;
  }

  const int dm = DarkModeCombo().SelectedIndex();
  config_.dark_mode = dm == 1 ? "on" : (dm == 2 ? "off" : "auto");
  config_.close_action = CloseActionCombo().SelectedIndex() == 0
      ? "exit" : "tray";
  g_close_exits = config_.close_action == "exit";
  g_confirm_exit = config_.confirm_exit;
  config_.enable_animations = EnableAnimationsCheck().IsChecked().GetBoolean();

  config_.uac_display_name = FromHString(UacDisplayNameBox().Text());
  config_.uac_publisher = FromHString(UacPublisherBox().Text());
  { std::string p; int i; cea::ParseIconSpec(FromHString(UacIconBox().Text()), &p, &i);
    config_.uac_icon = p; config_.uac_icon_index = i; }
  config_.uac_file_name = FromHString(UacFileNameBox().Text());
  config_.uac_parameters = FromHString(UacParametersBox().Text());
  config_.uac_output_dir = FromHString(UacOutputDirBox().Text());
  const int uac_sign = ComboSourceIndex(UacSignCombo(),
                                       UacSignCombo().SelectedIndex());
  config_.uac_signed = uac_sign == 1;
  config_.uac_blocked_prompt = uac_sign == 2;
  config_.dialog_show_external =
      DialogShowExternalCheck().IsChecked().GetBoolean();
  config_.dialog_show_titlebar =
      DialogShowTitlebarCheck().IsChecked().GetBoolean();
  config_.dialog_show_title = DialogShowTitleCheck().IsChecked().GetBoolean();
  config_.dialog_show_instruction =
      DialogShowInstructionCheck().IsChecked().GetBoolean();
  config_.dialog_show_content =
      DialogShowContentCheck().IsChecked().GetBoolean();
  config_.dialog_titlebar_width =
      ComboSourceIndex(DialogWidthCombo(),
                        DialogWidthCombo().SelectedIndex()) == 1
          ? "narrow" : "wide";
  { std::string p; int i; cea::ParseIconSpec(FromHString(DialogTitleIconBox().Text()), &p, &i);
    config_.dialog_custom.title_icon_path = p; config_.dialog_custom.title_icon_index = i; }
  { std::string p; int i; cea::ParseIconSpec(FromHString(DialogBodyIconBox().Text()), &p, &i);
    config_.dialog_custom.body_icon_path = p; config_.dialog_custom.body_icon_index = i; }
  config_.dialog_custom.font_face = SelectedFontFace();
  ApplyIconIndexVisibility();
  const std::string font_size = FromHString(DialogFontSizeBox().Text());
  config_.dialog_custom.font_size =
      static_cast<int>(std::strtol(font_size.c_str(), 0, 10));

  config_.special_winver_app = FromHString(SpecialWinverAppBox().Text());
  config_.special_winver_text = FromHString(SpecialWinverTextBox().Text());
  config_.special_bsod_title = FromHString(SpecialBsodTitleBox().Text());
  config_.special_bsod_text = FromHString(SpecialBsodTextBox().Text());
  const int color = ComboSourceIndex(SpecialBsodColorCombo(),
                                      SpecialBsodColorCombo().SelectedIndex());
  config_.special_bsod_color =
      color >= 0 && color < cea::SpecialBsodColorCount()
          ? cea::SpecialBsodColorIds()[color]
          : (color == cea::SpecialBsodColorCount() ? "custom" : "blue");
  config_.special_bsod_custom_color =
      FromHString(SpecialBsodColorValueBox().Text());
  { std::string p; int i; cea::ParseIconSpec(FromHString(SpecialStopIconBox().Text()), &p, &i);
    config_.special_stop_icon = p; config_.special_stop_icon_index = i; }
  config_.special_stop_title_icon =
      FromHString(SpecialStopTitleIconBox().Text());
  { std::string p; int i; cea::ParseIconSpec(config_.special_stop_title_icon, &p, &i);
    config_.special_stop_title_icon = p; config_.special_stop_title_icon_index = i; }
  const int option_count = SpecialStopCountCombo().SelectedIndex();
  if (option_count >= 0 && option_count < 5)
      config_.special_stop_option_count = option_count + 1;
  const std::vector<TextBox> option_boxes = {
      SpecialOption1Box(), SpecialOption2Box(), SpecialOption3Box(),
      SpecialOption4Box(), SpecialOption5Box()};
  std::string options;
  for (std::size_t i = 0; i < option_boxes.size(); ++i) {
    if (i) options += "|";
    options += FromHString(option_boxes[i].Text());
  }
  config_.special_stop_options = options;
  config_.special_stop_detail = FromHString(SpecialStopDetailBox().Text());
  config_.special_show_details =
      SpecialShowDetailsCheck().IsChecked().GetBoolean();

  cea::WindowShotOptions& shot = config_.window_shot;
  const bool active = ShotOutputActiveCheck().IsChecked().GetBoolean();
  const bool inactive = ShotOutputInactiveCheck().IsChecked().GetBoolean();
  shot.save_active_dark = false;
  shot.save_inactive_dark = false;
  shot.save_active_light = false;
  shot.save_inactive_light = false;
  shot.save_active_transparent = active;
  shot.save_inactive_transparent = inactive;
  shot.save_mask = ShotMaskCheck().IsChecked().GetBoolean();
  shot.capture_cursor = ShotCursorCheck().IsChecked().GetBoolean();
  shot.save_to_clipboard = ShotClipboardCheck().IsChecked().GetBoolean();

  ApplyHotkey();
  if (!initializing_) PersistConfig();
}

void MainWindow::PersistConfig() {
  std::string err;
  if (!cea::SaveConfig(config_path_, config_, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorConfigSave, config_path_));
  }
}

void MainWindow::OnSettingsChanged(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplyRtlLayout();
  cea::ApplyOutputPolicy(config_);
  ApplyCustomNameVisibility();
  ApplyToastOptionVisibility();
  ApplyAnimationSettings();
  ApplyDialogModeVisibility();
  ApplyTheme();
  RefreshAutoToastXml();
}

void MainWindow::OnHotkeyKeyChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
}

void MainWindow::SyncHotkeyControls() {
  cea::HotkeyCombo combo;
  std::string err;
  cea::ParseHotkey(config_.hotkey, &combo, &err);
  HotkeyCtrlCheck().IsChecked((combo.modifiers & cea::kModControl) != 0);
  HotkeyAltCheck().IsChecked((combo.modifiers & cea::kModAlt) != 0);
  HotkeyShiftCheck().IsChecked((combo.modifiers & cea::kModShift) != 0);
  HotkeyWinCheck().IsChecked((combo.modifiers & cea::kModWin) != 0);
  std::string key = config_.hotkey;
  const std::string::size_type plus = key.find_last_of("+-");
  if (plus != std::string::npos) key = key.substr(plus + 1);
  for (unsigned int i = 0; i < HotkeyKeyCombo().Items().Size(); ++i) {
    const auto item = unbox_value_or<winrt::hstring>(
        HotkeyKeyCombo().Items().GetAt(i), L"");
    if (FromHString(item) == key) {
      HotkeyKeyCombo().SelectedIndex(static_cast<int>(i));
      break;
    }
  }
  HotkeyPreviewText().Text(
      ToHString(locale_.Format(cea::keys::kHotkeyCurrent, config_.hotkey)));
}

std::string MainWindow::BuildHotkeyFromControls() {
  std::string result;
  if (HotkeyWinCheck().IsChecked().GetBoolean()) result += "WIN+";
  if (HotkeyCtrlCheck().IsChecked().GetBoolean()) result += "CTRL+";
  if (HotkeyShiftCheck().IsChecked().GetBoolean()) result += "SHIFT+";
  if (HotkeyAltCheck().IsChecked().GetBoolean()) result += "ALT+";
  const int index = HotkeyKeyCombo().SelectedIndex();
  if (index >= 0 && index < static_cast<int>(HotkeyKeyCombo().Items().Size())) {
    result += FromHString(unbox_value_or<winrt::hstring>(
        HotkeyKeyCombo().Items().GetAt(static_cast<unsigned int>(index)),
        L"PRINTSCREEN"));
  }
  return result;
}

void MainWindow::FillInstalledApps() {
  std::vector<winrt::hstring> app_names;
  app_names.push_back(ToHString(locale_.Get(cea::keys::kWindowToastKindNone)));
  for (auto const& app : InstalledApps())
    app_names.push_back(ToHString(cea::WideToUtf8(app.name)));
  FillCombo(ToastAppListCombo(), app_names);
  apps_loaded_ = true;
}

/*
 Enumerating ARP keys and MSIX packages is slow; warm the cache off the UI
 thread and fill the combo after the first frame.
*/
void MainWindow::ScheduleInstalledApps() {
  if (apps_scheduled_ || apps_loaded_) return;
  apps_scheduled_ = true;
  auto strong = get_strong();
  auto queue = ui_queue_;
  auto worker = [strong, queue]() {
    InstalledApps();
    Enqueue(queue, [strong]() { strong->FillInstalledApps(); });
  };
  if (queue) {
    std::thread(worker).detach();
  } else {
    worker();
  }
}

void MainWindow::FillFontCombo() {
  auto combo = DialogFontFaceCombo();
  combo.Items().Clear();
  ComboBoxItem auto_item;
  auto_item.Content(box_value(
      ToHString(locale_.Get(cea::keys::kWindowCaptureDelayAuto))));
  auto_item.Tag(box_value(winrt::hstring(L"auto")));
  auto_item.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
  auto_item.Foreground(SolidColorBrush(
      Windows::UI::ColorHelper::FromArgb(255, 150, 150, 150)));
  combo.Items().Append(auto_item);
  for (auto const& name : SystemFontFaces()) {
    ComboBoxItem item;
    winrt::hstring text(name);
    item.Content(box_value(text));
    item.FontFamily(FontFamily(text));
    combo.Items().Append(item);
  }
  SelectFontFace(config_.dialog_custom.font_face);
}

void MainWindow::ApplyFontAutoStyle() {
  auto combo = DialogFontFaceCombo();
  combo.ClearValue(
      winrt::Microsoft::UI::Xaml::Controls::Control::FontStyleProperty());
  combo.ClearValue(
      winrt::Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
}

void MainWindow::OnDialogFontFaceChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  ApplyFontAutoStyle();
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
}

void MainWindow::SelectFontFace(std::string const& face) {
  auto combo = DialogFontFaceCombo();
  if (face.empty() && combo.Items().Size() > 0) {
    combo.SelectedIndex(0);
    ApplyFontAutoStyle();
    return;
  }
  const winrt::hstring wanted = ToHString(face);
  for (unsigned int i = 1; i < combo.Items().Size(); ++i) {
    auto item = combo.Items().GetAt(i).try_as<ComboBoxItem>();
    if (item && unbox_value_or<winrt::hstring>(item.Content(), L"") == wanted) {
      combo.SelectedIndex(static_cast<int>(i));
      ApplyFontAutoStyle();
      return;
    }
  }
  combo.SelectedIndex(0);
  ApplyFontAutoStyle();
}

std::string MainWindow::SelectedFontFace() {
  auto item = DialogFontFaceCombo().SelectedItem().try_as<ComboBoxItem>();
  if (!item) return std::string();
  if (item.Tag() && unbox_value_or<winrt::hstring>(item.Tag(), L"") == L"auto")
    return std::string();
  return FromHString(unbox_value_or<winrt::hstring>(item.Content(), L""));
}

std::vector<std::pair<std::string, CheckBox>> MainWindow::ButtonSetBoxes() {
  return {{"ok", BtnSetOk()}, {"cancel", BtnSetCancel()},
          {"yes", BtnSetYes()}, {"no", BtnSetNo()},
          {"retry", BtnSetRetry()}, {"apply", BtnSetApply()},
          {"browse", BtnSetBrowse()}, {"close", BtnSetClose()},
          {"help", BtnSetHelp()}, {"ignore", BtnSetIgnore()}};
}

std::string MainWindow::CollectButtonSet() {
  std::string result;
  for (auto const& entry : ButtonSetBoxes()) {
    if (!entry.second.IsEnabled()) continue;
    if (!entry.second.IsChecked().GetBoolean()) continue;
    if (!result.empty()) result += "|";
    result += entry.first;
  }
  return result;
}

void MainWindow::ApplyButtonSetToControls() {
  const std::string set = config_.dialog_button_set.empty()
      ? config_.dialog_buttons : config_.dialog_button_set;
  for (auto const& entry : ButtonSetBoxes()) {
    bool checked = HasToken(set, entry.first.c_str());
    if (set == "okcancel") checked = entry.first == "ok" || entry.first == "cancel";
    if (set == "yesno") checked = entry.first == "yes" || entry.first == "no";
    if (set == "retrycancel") checked = entry.first == "retry" || entry.first == "cancel";
    if (set == "ok") checked = entry.first == "ok";
    entry.second.IsChecked(checked);
  }
  DialogButtonsCustomCheck().IsChecked(config_.dialog_buttons_custom);
  const bool winui_mode = dialog_mode_index_ == 2;
  const Visibility visible = winui_mode && config_.dialog_buttons_custom
      ? Visibility::Visible : Visibility::Collapsed;
  DialogButtonList().Visibility(visible);
  BtnDialogButtonAdd().Visibility(visible);
}

int MainWindow::DialogButtonsComboIndex() {
  if (dialog_mode_index_ == 0) {
    const int index = ComboSourceIndex(DialogButtonsCombo(),
                                        DialogButtonsCombo().SelectedIndex());
    return index >= 0 && index < 4 ? index : 0;
  }
  const std::string set = config_.dialog_button_set.empty()
      ? config_.dialog_buttons : config_.dialog_button_set;
  if (HasToken(set, "yes") || HasToken(set, "no") || set == "yesno") return 2;
  if (HasToken(set, "retry") || set == "retrycancel") return 3;
  if ((HasToken(set, "ok") && HasToken(set, "cancel")) || set == "okcancel") return 1;
  return 0;
}

std::string MainWindow::CollectDialogButtonLabels() {
  std::string result;
  auto list = DialogButtonList();
  for (unsigned int i = 0; i < list.Items().Size(); ++i) {
    auto item = list.Items().GetAt(i).try_as<ListViewItem>();
    if (!item) continue;
    auto expander = item.Content().try_as<Expander>();
    if (!expander) continue;
    auto panel = expander.Content().try_as<StackPanel>();
    if (!panel || panel.Children().Size() < 1) continue;
    auto box = panel.Children().GetAt(0).try_as<TextBox>();
    if (!box) continue;
    const std::string text = FromHString(box.Text());
    if (text.empty()) continue;
    if (!result.empty()) result += "|";
    result += text;
  }
  return result;
}

void MainWindow::RebuildDialogButtonList() {
  auto list = DialogButtonList();
  list.Items().Clear();
  std::string text = config_.dialog_button_labels;
  if (text.empty()) {
    std::vector<std::string> labels = ButtonLabels();
    for (std::size_t i = 0; i < labels.size(); ++i) {
      if (i) text += "|";
      text += labels[i];
    }
  }
  std::string::size_type start = 0;
  while (start < text.size()) {
    const std::string::size_type bar = text.find('|', start);
    const std::string entry = text.substr(
        start, bar == std::string::npos ? std::string::npos : bar - start);
    if (!entry.empty()) {
      Expander expander;
      StackPanel header;
      header.Orientation(Orientation::Horizontal);
      header.Spacing(10);
      FontIcon icon;
      icon.Glyph(L"\uE840");
      header.Children().Append(icon);
      TextBlock label;
      label.Text(ToHString(entry));
      header.Children().Append(label);
      expander.Header(header);

      StackPanel content;
      content.Spacing(8);
      TextBox box;
      box.Text(ToHString(entry));
      content.Children().Append(box);
      Button apply;
      apply.Content(box_value(ToHString(locale_.Get(cea::keys::kDialogButtonApply))));
      apply.Click([this, box, label](auto&&, auto&&) {
        const std::string value = FromHString(box.Text());
        if (value.empty()) return;
        label.Text(ToHString(value));
        config_.dialog_button_labels = CollectDialogButtonLabels();
        PersistConfig();
      });
      content.Children().Append(apply);
      expander.Content(content);

      ListViewItem item;
      item.Content(expander);
      list.Items().Append(item);
    }
    if (bar == std::string::npos) break;
    start = bar + 1;
  }
}

std::vector<std::string> MainWindow::ButtonLabels() {
  std::vector<std::string> out;
  if (config_.dialog_buttons_custom && !config_.dialog_button_labels.empty()) {
    const std::string& text = config_.dialog_button_labels;
    std::string::size_type start = 0;
    while (start < text.size()) {
      const std::string::size_type bar = text.find('|', start);
      const std::string entry = text.substr(
          start, bar == std::string::npos ? std::string::npos : bar - start);
      if (!entry.empty()) out.push_back(entry);
      if (bar == std::string::npos) break;
      start = bar + 1;
    }
  } else {
    const char* const locale_keys[] = {
        cea::keys::kButtonOk, cea::keys::kButtonCancel, cea::keys::kButtonYes,
        cea::keys::kButtonNo, cea::keys::kButtonRetry, cea::keys::kButtonApply,
        cea::keys::kButtonBrowse, cea::keys::kButtonClose,
        cea::keys::kButtonHelp, cea::keys::kButtonIgnore};
    const std::string set = config_.dialog_button_set.empty()
        ? config_.dialog_buttons : config_.dialog_button_set;
    for (int i = 0; i < 10; ++i) {
      if (set == "ok" && i == 0) out.push_back(locale_.Get(locale_keys[i]));
      else if (HasToken(set, kButtonKeys[i])) out.push_back(locale_.Get(locale_keys[i]));
      else if (set == "okcancel" && (i == 0 || i == 1))
        out.push_back(locale_.Get(locale_keys[i]));
      else if (set == "yesno" && (i == 2 || i == 3))
        out.push_back(locale_.Get(locale_keys[i]));
      else if (set == "retrycancel" && (i == 4 || i == 1))
        out.push_back(locale_.Get(locale_keys[i]));
    }
  }
  if (out.empty()) out.push_back(locale_.Get(cea::keys::kButtonOk));
  return out;
}

void MainWindow::OnDialogButtonsCustomChanged(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (initializing_ || suppress_events_ || dialog_mode_index_ != 2) return;
  ReadControlsToConfig();
  ApplyButtonSetToControls();
  RebuildDialogButtonList();
}

void MainWindow::OnDialogButtonAddClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  config_.dialog_button_labels = CollectDialogButtonLabels();
  if (!config_.dialog_button_labels.empty()) config_.dialog_button_labels += "|";
  config_.dialog_button_labels += locale_.Get(cea::keys::kButtonOk);
  RebuildDialogButtonList();
  PersistConfig();
}

void MainWindow::OnTargetChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
}

void MainWindow::ApplyCaptureTargetVisibility() {
  const bool desktop = TargetCombo().SelectedIndex() == 1;
  TaskbarSeparateCheck().Visibility(desktop ? Visibility::Visible
                                            : Visibility::Collapsed);
  CaptureMethodCombo().Visibility(desktop ? Visibility::Collapsed
                                          : Visibility::Visible);
  KeepCeaCheck().Visibility(desktop ? Visibility::Collapsed
                                    : Visibility::Visible);
  IconsDelayBox().Visibility(desktop ? Visibility::Visible
                                     : Visibility::Collapsed);
}

void MainWindow::SetToastIconHint(bool show) {
  ToastIconHint().Visibility(show ? Visibility::Visible : Visibility::Collapsed);
}

void MainWindow::OnToastIconHintCloseClick(
    winrt::Windows::Foundation::IInspectable const&,
    RoutedEventArgs const&) {
  SetToastIconHint(false);
}

void MainWindow::ApplyToastOptionVisibility() {
  ToastAttributionBox().Visibility(
      ToastShowAttributionCheck().IsChecked().GetBoolean()
          ? Visibility::Visible : Visibility::Collapsed);
  ToastMoreOptionsPanel().Visibility(
      ToastMoreOptionsCheck().IsChecked().GetBoolean()
          ? Visibility::Visible : Visibility::Collapsed);
}

void MainWindow::ApplyIconIndexVisibility() {
  DialogTitleIconIndexCombo().Visibility(Visibility::Collapsed);
  DialogBodyIconIndexCombo().Visibility(Visibility::Collapsed);
}

winrt::hstring MainWindow::DefaultTextFor(TextBox const& box) {
  static const cea::AppConfig defaults;
  if (box == OutputDirBox()) {
    return winrt::hstring(DefaultCaptureDirWide());
  }
  if (box == IconsDelayBox()) return winrt::hstring(L"0");
  if (HStringWide(box.Name()) == L"DialogFontSizeBox")
    return ToHString(std::to_string(defaults.dialog_custom.font_size));
  if (box == DialogTitleBox())
    return ToHString(title_field_is_program_ ? defaults.special_program
                                             : defaults.dialog_title);
  if (box == DialogInstructionBox())
    return ToHString(defaults.dialog_instruction);
  if (box == DialogContentBox()) return ToHString(defaults.dialog_content);
  if (box == DialogTitleIconBox())
    return ToHString(defaults.dialog_custom.title_icon_path);
  if (box == DialogBodyIconBox())
    return ToHString(defaults.dialog_custom.body_icon_path);
  if (box == ToastSourceBox()) return ToHString(defaults.toast.source);
  if (box == ToastAumidBox()) return ToHString(defaults.toast.aumid);
  if (box == ToastAttributionBox())
    return ToHString(defaults.toast.attribution);
  if (box == ToastTitleBox()) return ToHString(defaults.toast.title);
  if (box == ToastBodyBox()) return ToHString(defaults.toast.body);
  if (box == ToastButton1Box()) return ToHString(defaults.toast.button1);
  if (box == ToastButton2Box()) return ToHString(defaults.toast.button2);
  if (box == ToastImage1Box()) return ToHString(defaults.toast.image1.path);
  if (box == ToastImage2Box()) return ToHString(defaults.toast.image2.path);
  if (box == ToastIconBox()) return ToHString(defaults.toast.app_icon);
  if (box == WhiteImageBox()) return ToHString(defaults.white_image);
  if (box == BlackImageBox()) return ToHString(defaults.black_image);
  if (box == ComposeOutputBox())
    return ToHString(defaults.compose_output_path);
  if (box == SpecialWinverAppBox())
    return ToHString(defaults.special_winver_app);
  if (box == SpecialWinverTextBox())
    return ToHString(defaults.special_winver_text);
  if (box == SpecialBsodTitleBox())
    return ToHString(defaults.special_bsod_title);
  if (box == SpecialBsodTextBox()) return ToHString(cea::DefaultBsodText());
  if (box == SpecialBsodColorValueBox())
    return ToHString(defaults.special_bsod_custom_color);
  if (box == SpecialStopIconBox())
    return ToHString(defaults.special_stop_icon);
  if (box == SpecialStopTitleIconBox())
    return ToHString(cea::DefaultSpecialTitleIcon());
  if (box == SpecialStopDetailBox())
    return ToHString(defaults.special_stop_detail);
  const std::vector<TextBox> options = {
      SpecialOption1Box(), SpecialOption2Box(), SpecialOption3Box(),
      SpecialOption4Box(), SpecialOption5Box()};
  for (auto const& option : options) {
    if (box == option) return winrt::hstring();
  }
  return winrt::hstring();
}

bool MainWindow::IsPresetValue(TextBox const& box) {
  if (HStringWide(box.Name()) == L"DialogFontSizeBox") {
    const std::string text = FromHString(box.Text());
    return text.empty() || text == "0" ||
           text == locale_.Get(cea::keys::kDialogFontSizeDefault);
  }
  return box.Text() == DefaultTextFor(box);
}

void MainWindow::AttachResetButtons() {
  std::vector<TextBox> boxes;
  std::function<void(DependencyObject const&)> walk =
      [&walk, &boxes](DependencyObject const& parent) {
    const int count = VisualTreeHelper::GetChildrenCount(parent);
    for (int i = 0; i < count; ++i) {
      auto child = VisualTreeHelper::GetChild(parent, i);
      if (auto box = child.try_as<TextBox>()) boxes.push_back(box);
      walk(child);
    }
  };
  walk(RootGrid());
  for (auto const& box : boxes) {
    auto parent = box.Parent().try_as<Panel>();
    if (!parent) continue;
    unsigned int index = 0;
    bool found = false;
    for (unsigned int i = 0; i < parent.Children().Size(); ++i) {
      if (parent.Children().GetAt(i) == box) { index = i; found = true; break; }
    }
    if (!found) continue;
    if (auto existing = parent.try_as<Grid>()) {
      if (unbox_value_or<winrt::hstring>(existing.Tag(), L"") ==
          L"cea_textbox_reset_wrap") continue;
    }
    const int column = Grid::GetColumn(box);
    const int row = Grid::GetRow(box);
    const int span = Grid::GetColumnSpan(box);
    parent.Children().RemoveAt(index);
    Grid wrap;
    wrap.Tag(box_value(winrt::hstring(L"cea_textbox_reset_wrap")));
    wrap.VerticalAlignment(VerticalAlignment::Top);
    const bool compact =
        box.HorizontalAlignment() == HorizontalAlignment::Left;
    if (compact) wrap.HorizontalAlignment(HorizontalAlignment::Left);
    wrap.ColumnSpacing(4);
    ColumnDefinition star;
    ColumnDefinition auto_column;
    GridLength auto_length;
    auto_length.Value = 0;
    auto_length.GridUnitType = GridUnitType::Auto;
    auto_column.Width(auto_length);
    wrap.ColumnDefinitions().Append(star);
    wrap.ColumnDefinitions().Append(auto_column);
    Grid::SetColumn(box, 0);
    wrap.Children().Append(box);
    Button reset;
    reset.Width(30);
    reset.Height(30);
    reset.Padding(Thickness(0));
    Grid::SetColumn(reset, 1);
    reset.Margin(Thickness(0, 0, 0, 2));
    reset.VerticalAlignment(VerticalAlignment::Bottom);
    reset.Visibility(Visibility::Collapsed);
    FontIcon glyph;
    glyph.Glyph(L"\uE72C");
    glyph.FontFamily(FontFamily(L"Segoe MDL2 Assets"));
    glyph.FontSize(12);
    reset.Content(glyph);
    wrap.Children().Append(reset);
    Grid::SetColumn(wrap, column);
    Grid::SetRow(wrap, row);
    Grid::SetColumnSpan(wrap, span);
    parent.Children().InsertAt(index, wrap);

    auto update = [this, box, reset]() {
      const bool focused = box.FocusState() != FocusState::Unfocused;
      reset.Visibility(focused && !IsPresetValue(box)
                           ? Visibility::Visible : Visibility::Collapsed);
      if (HStringWide(box.Name()) != L"DialogFontSizeBox" &&
          box != IconsDelayBox() && box != ToastIconBox() && box != LogBox()) {
        box.FontStyle(IsPresetValue(box)
                          ? winrt::Windows::UI::Text::FontStyle::Italic
                          : winrt::Windows::UI::Text::FontStyle::Normal);
      }
      if (!initializing_ && !suppress_events_ &&
          (box == SpecialStopIconBox() || box == SpecialStopTitleIconBox())) {
        ReadControlsToConfig();
        ApplySpecialIconIndexVisibility();
        RefreshSpecialIconIndices();
      }
    };
    box.GotFocus([update](auto&&, auto&&) { update(); });
    box.TextChanged([update](auto&&, auto&&) { update(); });
    box.LostFocus([this, box, reset](auto&&, auto&&) {
      ui_queue_.TryEnqueue([box, reset]() {
        if (reset.FocusState() == FocusState::Unfocused) {
          reset.Visibility(Visibility::Collapsed);
        }
      });
    });
    reset.Click([this, box, reset](auto&&, auto&&) {
      box.Text(DefaultTextFor(box));
      reset.Visibility(Visibility::Collapsed);
      if (!initializing_) ReadControlsToConfig();
    });
    update();
  }
  NormalizeHeaders(RootGrid());
  ui_queue_.TryEnqueue([this]() {
    try { ApplyDefaultFontStyles(); } catch (...) {}
  });
}

namespace {

std::string EscapeXml(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

}

void MainWindow::SetStatus(std::string const& utf8) {
  StatusText().Text(ToHString(utf8));
  AppendLog(utf8);
}

void MainWindow::AppendLog(std::string const& utf8) {
  if (utf8.empty()) return;
  SYSTEMTIME now;
  ::GetLocalTime(&now);
  char stamp[24] = {0};
  std::snprintf(stamp, sizeof(stamp), "[%02d:%02d:%02d] ",
                now.wHour, now.wMinute, now.wSecond);
  log_lines_.push_back(std::string(stamp) + utf8);
  if (log_lines_.size() > 200) {
    log_lines_.erase(log_lines_.begin(),
                     log_lines_.begin() + (log_lines_.size() - 200));
  }
  std::string text;
  for (auto const& line : log_lines_) { text += line; text += "\r\n"; }
  LogBox().Text(ToHString(text));
}

void MainWindow::ApplyLogVisibility() {
  StatusBorder().Visibility(config_.show_log ? Visibility::Visible
                                             : Visibility::Collapsed);
}

void MainWindow::OnClearLogClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  log_lines_.clear();
  LogBox().Text(winrt::hstring());
}

void MainWindow::OnExportLogClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  std::string text;
  for (auto const& line : log_lines_) { text += line; text += "\r\n"; }
  const std::wstring selected = PickSaveFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kButtonExportLog)),
      L"Text files\0*.txt\0All files\0*.*\0", L"txt");
  if (selected.empty()) return;
  std::string err;
  if (!cea::WriteTextFile(cea::WideToUtf8(selected), text, &err)) {
    SetStatus(locale_.Get(cea::keys::kLogErrorGeneric));
    return;
  }
  SetStatus(locale_.Format(cea::keys::kLogSaved,
                           cea::WideToUtf8(selected)));
}

void MainWindow::RefreshNameHintDetail() {
  cea::AppConfig hint = config_;
  hint.file_name_time_format = FromHString(FileNameTimeFormatBox().Text());
  hint.file_name_focused = FromHString(FileNameFocusedBox().Text());
  hint.file_name_unfocused = FromHString(FileNameUnfocusedBox().Text());
  const auto lines = cea::NameHintDetailLines(hint, locale_,
                                              name_hint_desktop_);
  std::string text;
  for (const auto& line : lines) {
    if (!text.empty()) text += '\n';
    text += line;
  }
  NameHintDetailText().Text(ToHString(text));
}

void MainWindow::ShowNameHint(bool desktop) {
  name_hint_desktop_ = desktop;
  NameHintAvailableText().Text(ToHString(locale_.Format(
      cea::keys::kSettingsNameHintAvailable,
      desktop ? cea::kNameVarsDesktop : cea::kNameVarsWindow)));
  NameHintRequiredText().Text(ToHString(locale_.Format(
      cea::keys::kSettingsNameHintRequired,
      desktop ? cea::kNameRequiredDesktop : cea::kNameRequiredWindow)));
  RefreshNameHintDetail();
  if (!name_hint_timer_) {
    name_hint_timer_ = Microsoft::UI::Xaml::DispatcherTimer();
    name_hint_timer_.Interval(std::chrono::seconds(1));
    const auto weak = get_weak();
    name_hint_timer_.Tick([weak](winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Windows::Foundation::IInspectable const&) {
      if (const auto self = weak.get()) self->RefreshNameHintDetail();
    });
  }
  name_hint_timer_.Start();
  NameHintPanel().Visibility(Visibility::Visible);
}

void MainWindow::OnNamePatternGotFocus(
    winrt::Windows::Foundation::IInspectable const& sender,
    RoutedEventArgs const&) {
  ShowNameHint(HStringWide(sender.as<Control>().Name()) ==
               L"DesktopNamePatternBox");
}

void MainWindow::OnNamePatternLostFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (name_hint_timer_) name_hint_timer_.Stop();
  NameHintPanel().Visibility(Visibility::Collapsed);
}

winrt::Windows::Foundation::IAsyncAction MainWindow::ExportLocaleDialog() {
  const std::vector<std::string> codes =
      cea::ExportableLocaleCodes(locale_root_);
  if (codes.empty()) co_return;
  ContentDialog dialog;
  dialog.XamlRoot(RootGrid().XamlRoot());
  dialog.RequestedTheme(RootGrid().RequestedTheme());
  dialog.Title(box_value(
      ToHString(locale_.Get(cea::keys::kSettingsExportLocaleTitle))));
  dialog.PrimaryButtonText(ToHString(locale_.Get(cea::keys::kButtonOk)));
  dialog.CloseButtonText(ToHString(locale_.Get(cea::keys::kButtonCancel)));
  dialog.DefaultButton(ContentDialogButton::Primary);
  StackPanel panel;
  panel.Spacing(8);
  TextBlock prompt;
  prompt.Text(ToHString(locale_.Get(cea::keys::kSettingsExportLocalePrompt)));
  prompt.TextWrapping(TextWrapping::Wrap);
  ComboBox combo;
  combo.MinWidth(200);
  combo.HorizontalAlignment(HorizontalAlignment::Left);
  for (std::size_t i = 0; i < codes.size(); ++i) {
    ComboBoxItem item;
    item.Tag(box_value(ToHString(codes[i])));
    item.Content(box_value(ToHString(codes[i])));
    combo.Items().Append(item);
  }
  combo.SelectedIndex(0);
  panel.Children().Append(prompt);
  panel.Children().Append(combo);
  dialog.Content(panel);
  const auto result = co_await dialog.ShowAsync();
  if (result != ContentDialogResult::Primary) co_return;
  const int selected = combo.SelectedIndex();
  if (selected < 0 || selected >= static_cast<int>(codes.size())) co_return;
  std::string path, err;
  if (!cea::ExportLocaleFile(locale_root_, codes[selected], &path, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorLocaleTemplate, err));
    co_return;
  }
  SetStatus(locale_.Format(cea::keys::kLogLocaleTemplateReady, path));
  RebuildLanguageCombo();
}

void MainWindow::OnPrepareLocaleClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ExportLocaleDialog();
}

void MainWindow::OnProjectHomeClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  winrt::Windows::System::Launcher::LaunchUriAsync(
      winrt::Windows::Foundation::Uri(L"https://github.com/rskdenkai/cea"));
}

void MainWindow::OnCheckUpdateClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  CheckForUpdates();
}

winrt::Windows::Foundation::IAsyncAction MainWindow::CheckForUpdates() {
  bool offline = false;
  try {
    offline = winrt::Windows::Networking::Connectivity::NetworkInformation::
                  GetInternetConnectionProfile() == nullptr;
  } catch (...) {
  }
  const std::string current = cea::EmbeddedVersion();
  std::string latest;
  bool fetched = false;
  if (!offline) {
    try {
      winrt::Windows::Web::Http::HttpClient client;
      // GitHub API rejects requests without a User-Agent.
      client.DefaultRequestHeaders().UserAgent().TryParseAdd(L"CEA");
      auto response = co_await client.GetAsync(winrt::Windows::Foundation::Uri(
          L"https://api.github.com/repos/rskdenkai/cea/releases"));
      if (response.IsSuccessStatusCode()) {
        const auto text = co_await response.Content().ReadAsStringAsync();
        latest = LatestReleaseTag(winrt::to_string(text));
        fetched = true;
      }
    } catch (...) {
      fetched = false;
    }
  }
  ContentDialog dialog;
  dialog.XamlRoot(RootGrid().XamlRoot());
  dialog.RequestedTheme(RootGrid().RequestedTheme());
  MakeTitleOnlyDialog(dialog);
  dialog.PrimaryButtonText(ToHString(locale_.Get(cea::keys::kButtonOk)));
  dialog.DefaultButton(ContentDialogButton::Primary);
  bool has_update = false;
  if (offline) {
    dialog.Title(box_value(
        ToHString(locale_.Get(cea::keys::kAboutUpdateOffline))));
  } else if (!fetched || latest.empty()) {
    dialog.Title(box_value(
        ToHString(locale_.Get(cea::keys::kAboutUpdateError))));
  } else if (CompareCeaVersion(ParseCeaVersion(latest),
                               ParseCeaVersion(current)) <= 0) {
    dialog.Title(box_value(
        ToHString(locale_.Get(cea::keys::kAboutUpdateNone))));
  } else {
    has_update = true;
    dialog.Title(box_value(ToHString(
        locale_.Format(cea::keys::kAboutUpdateAvailable, latest))));
    dialog.CloseButtonText(ToHString(locale_.Get(cea::keys::kButtonCancel)));
    dialog.DefaultButton(ContentDialogButton::Close);
  }
  const auto result = co_await dialog.ShowAsync();
  if (has_update && result == ContentDialogResult::Primary) {
    co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(ToHString(
            "https://github.com/rskdenkai/cea/releases/tag/" + latest)));
  }
}

void MainWindow::OnResetSettingsClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  suppress_events_ = true;
  config_ = cea::AppConfig();
  std::string err;
  if (!cea::SaveConfig(config_path_, config_, &err)) {
    suppress_events_ = false;
    SetStatus(locale_.Format(cea::keys::kLogErrorSettingsReset, err));
    return;
  }
  if (!LoadLanguage(config_.language)) LoadLanguage("en-US");
  cea::ApplyOutputPolicy(config_);
  ApplyUiFont(); ApplyTheme(); ApplyTexts();
  SyncControlsFromConfig(); ApplyAnimationSettings();
  ApplyDialogModeVisibility(); ApplySpecialVisibility();
  ApplyModernWindowGeometry();
  suppress_events_ = false;
  SetStatus(locale_.Get(cea::keys::kLogSettingsReset));
}

void MainWindow::OnSystemFontClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  config_.system_font = !config_.system_font;
  std::string err;
  cea::SaveConfig(config_path_, config_, &err);
  ApplyUiFont();
  BtnSystemFont().Content(box_value(ToHString(locale_.Get(
      config_.system_font ? cea::keys::kSettingsAdvancedSystemFontOff
                          : cea::keys::kSettingsAdvancedSystemFont))));
  SetStatus(locale_.Get(config_.system_font ? cea::keys::kLogSystemFontOn
                                            : cea::keys::kLogSystemFontOff));
}

void MainWindow::ShowCaptureNotification(const std::string& produced) {
  if (!config_.notify_on_capture) return;
  try {
    cea::ToastRegions identity;
    identity.aumid = cea::kCaptureNotificationAumid;
    identity.source = cea::keys::kAppBrand;
    wchar_t module[MAX_PATH] = {0};
    const DWORD len = ::GetModuleFileNameW(nullptr, module, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
      identity.app_icon = cea::WideToUtf8(std::wstring(module, len));
    }
    std::string diag;
    const cea::Status registered =
        cea::RegisterCaptureNotificationIdentity(identity, &diag);
    if (!registered.ok) {
      if (!diag.empty()) AppendLog(diag);
      return;
    }
    std::string location = config_.output_dir;
    if (location.empty()) location = cea::DirName(produced);
    if (location.empty()) location = produced;
    const std::string body =
        locale_.Format(cea::keys::kMsgCaptureSavedTo, location);
    std::string xml =
        "<toast launch=\"cea-open\"><visual><binding template=\"ToastGeneric\"><text>";
    xml += EscapeXml(body);
    xml += "</text></binding></visual></toast>";
    winrt::Windows::Data::Xml::Dom::XmlDocument doc;
    doc.LoadXml(ToHString(xml));
    winrt::Windows::UI::Notifications::ToastNotification toast(doc);
    const std::wstring target = cea::Utf8ToWide(location);
    toast.Activated([target](auto const&, auto const&) {
      ::ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
    });
    winrt::Windows::UI::Notifications::ToastNotificationManager::CreateToastNotifier(
        ToHString(cea::kCaptureNotificationAumid)).Show(toast);
  } catch (...) {
    AppendLog(locale_.Get(cea::keys::kLogErrorGeneric));
  }
}

void MainWindow::ApplyDialogComboItems() {
  const bool special = dialog_mode_index_ == 1;
  std::vector<winrt::hstring> wanted;
  if (special) {
    for (auto const& id : special_type_ids_) {
      wanted.push_back(ToHString(locale_.Get(cea::SpecialTypeLabelKey(id))));
    }
  } else {
    for (auto const& name : api_names_) wanted.push_back(ToHString(name));
  }
  auto combo = DialogApiCombo();
  bool same = combo.Items().Size() == wanted.size();
  if (same) {
    for (unsigned int i = 0; i < wanted.size(); ++i) {
      if (unbox_value_or<winrt::hstring>(combo.Items().GetAt(i), L"") !=
          wanted[i]) {
        same = false;
        break;
      }
    }
  }
  if (!same) {
    const bool previous = suppress_events_;
    suppress_events_ = true;
    FillCombo(combo, wanted);
    const int index = special ? special_type_index_ : dialog_api_index_;
    combo.SelectedIndex(ComboDisplayIndex(
        combo, index >= 0 && index < static_cast<int>(wanted.size())
                   ? index : 0));
    suppress_events_ = previous;
  }
  SetHeader(combo, ToHString(locale_.Get(
      special ? cea::keys::kWindowDialogType
              : cea::keys::kWindowDialogApiType)));
  dialog_api_is_special_ = special;
}

void MainWindow::ApplyDialogTitleField() {
  const bool program = dialog_mode_index_ == 1 &&
      (config_.special_type == "stopped" ||
       config_.special_type == "not_responding");
  SetHeader(DialogTitleBox(), ToHString(locale_.Get(
      program ? cea::keys::kSpecialProgram : cea::keys::kWindowDialogTitle)));
  if (program != title_field_is_program_) {
    title_field_is_program_ = program;
    DialogTitleBox().Text(ToHString(
        program ? config_.special_program : config_.dialog_title));
  }
  ApplyDefaultFontStyles();
}

void MainWindow::ApplySpecialIconIndexVisibility() {
  SpecialStopIconIndexCombo().Visibility(Visibility::Collapsed);
  SpecialStopTitleIconIndexCombo().Visibility(Visibility::Collapsed);
  SpecialIconIndexGrid().Visibility(Visibility::Collapsed);
}

void MainWindow::ApplyDefaultFontStyles() {
  std::function<void(DependencyObject const&)> walk =
      [this, &walk](DependencyObject const& parent) {
    const int count = VisualTreeHelper::GetChildrenCount(parent);
    for (int i = 0; i < count; ++i) {
      auto child = VisualTreeHelper::GetChild(parent, i);
      if (auto box = child.try_as<TextBox>()) {
        if (HStringWide(box.Name()) != L"DialogFontSizeBox" &&
            box != IconsDelayBox() && box != ToastIconBox() && box != LogBox()) {
          box.FontStyle(IsPresetValue(box)
                            ? winrt::Windows::UI::Text::FontStyle::Italic
                            : winrt::Windows::UI::Text::FontStyle::Normal);
        }
      }
      walk(child);
    }
  };
  walk(RootGrid());
  ApplyFontSizeAutoPlaceholder();
}

void MainWindow::ApplySpecialVisibility() {
  const bool special = dialog_mode_index_ == 1;
  SpecialPanel().Visibility(special ? Visibility::Visible
                                    : Visibility::Collapsed);
  SpecialWinverPanel().Visibility(
      special && config_.special_type == "winver" ? Visibility::Visible
                                                  : Visibility::Collapsed);
  SpecialBsodPanel().Visibility(
      special && config_.special_type == "bsod" ? Visibility::Visible
                                                : Visibility::Collapsed);
  const bool no_response =
      special && config_.special_type == "not_responding";
  const bool stopped_like = special &&
      (config_.special_type == "stopped" || no_response);
  SpecialStoppedPanel().Visibility(stopped_like
      ? Visibility::Visible : Visibility::Collapsed);
  /* The "not responding" dialog has no in-window icon: keep the program icon
     field in place but greyed out, with WerFault's icon in the title bar. */
  SpecialStopIconBox().IsEnabled(!no_response);
  BtnBrowseSpecialStopIcon().IsEnabled(!no_response);
  SpecialShowDetailsCheck().Visibility(stopped_like
      ? Visibility::Visible : Visibility::Collapsed);
  SpecialStopDetailBox().Visibility(
      stopped_like && config_.special_show_details
          ? Visibility::Visible : Visibility::Collapsed);
  SpecialStopTitleIconBox().PlaceholderText(
      stopped_like ? ToHString(cea::DefaultSpecialTitleIcon())
                   : winrt::hstring());
  SpecialBsodColorValueBox().Visibility(
      config_.special_bsod_color == "custom" ? Visibility::Visible
                                             : Visibility::Collapsed);
  ApplySpecialIconIndexVisibility();
  int count = config_.special_stop_option_count;
  if (count < 1 || count > 5) count = 3;
  const std::vector<TextBox> option_boxes = {
      SpecialOption1Box(), SpecialOption2Box(), SpecialOption3Box(),
      SpecialOption4Box(), SpecialOption5Box()};
  for (int i = 0; i < 5; ++i) {
    option_boxes[static_cast<std::size_t>(i)].Visibility(
        i < count ? Visibility::Visible : Visibility::Collapsed);
    option_boxes[static_cast<std::size_t>(i)].PlaceholderText(ToHString(
        cea::SpecialOptionDefault(locale_, i + 1, config_.special_type)));
  }
  if (special && !special_reset_done_) {
    special_reset_done_ = true;
    const auto queue = ui_queue_;
    if (queue) {
      queue.TryEnqueue([this]() {
        try { NormalizeHeaders(RootGrid()); AttachResetButtons(); } catch (...) {}
      });
    } else {
      try { NormalizeHeaders(RootGrid()); AttachResetButtons(); } catch (...) {}
    }
  }
}

void MainWindow::ApplyDialogModeVisibility() {
  ApplyDialogComboItems();
  const bool winui_mode = dialog_mode_index_ == 2;
  const bool special_mode = dialog_mode_index_ == 1;
  const bool classic_mode = dialog_mode_index_ == 0;
  const bool font_allowed = !special_mode || config_.special_type == "bsod";
  const bool stopped = special_mode &&
      (config_.special_type == "stopped" ||
       config_.special_type == "not_responding");
  const Visibility generic_fields =
      special_mode && !stopped ? Visibility::Collapsed : Visibility::Visible;
  auto field_visibility = [&](auto const& box) {
    if (winui_mode && !box.IsChecked().GetBoolean())
      return Visibility::Collapsed;
    return generic_fields;
  };
  DialogTitleBox().Visibility(field_visibility(DialogShowTitleCheck()));
  DialogInstructionBox().Visibility(field_visibility(DialogShowInstructionCheck()));
  DialogContentBox().Visibility(field_visibility(DialogShowContentCheck()));
  DialogFieldVisibilityPanel().Visibility(winui_mode
                                              ? Visibility::Visible
                                              : Visibility::Collapsed);
  DialogIconGrid().Visibility(special_mode || winui_mode
                                  ? Visibility::Collapsed
                                  : Visibility::Visible);
  DialogBarCombo().Visibility(special_mode || winui_mode
                                  ? Visibility::Collapsed
                                  : Visibility::Visible);
  DialogApiCombo().Visibility(classic_mode || special_mode
                                  ? Visibility::Visible
                                  : Visibility::Collapsed);
  DialogShowExternalCheck().Visibility(winui_mode ? Visibility::Visible
                                                  : Visibility::Collapsed);
  DialogShowTitlebarCheck().Visibility(winui_mode ? Visibility::Visible
                                                  : Visibility::Collapsed);
  SetAnimatedEnabled(DialogShowTitlebarCheck(),
                      winui_mode && config_.dialog_show_external);
  DialogFontPanel().Visibility(font_allowed && !winui_mode
                                   ? Visibility::Visible
                                   : Visibility::Collapsed);
  // Narrow title bars are rendered by narrowhost.exe, which cannot apply font or header-bar tweaks.
  const bool narrow_classic =
      classic_mode && config_.dialog_titlebar_width == "narrow";
  SetAnimatedEnabled(DialogFontFaceCombo(), !narrow_classic);
  SetAnimatedEnabled(DialogFontSizeBox(), !narrow_classic);
  const std::string current_api =
      (dialog_api_index_ >= 0 &&
       dialog_api_index_ < static_cast<int>(api_names_.size()))
          ? api_names_[static_cast<std::size_t>(dialog_api_index_)]
          : std::string();
  const bool instruction_ok = InstructionSupported(
      dialog_mode_index_, current_api, config_.special_type);
  SetAnimatedEnabled(DialogInstructionBox(), instruction_ok);
  const std::vector<std::string> legal_keys =
      LegalDialogButtons(dialog_mode_index_, api_names_, dialog_api_index_);
  bool changed = false;
  for (auto const& entry : ButtonSetBoxes()) {
    const bool legal = std::find(legal_keys.begin(), legal_keys.end(),
                                 entry.first) != legal_keys.end();
    SetAnimatedEnabled(entry.second, legal);
    if (!legal && entry.second.IsChecked().GetBoolean()) {
      entry.second.IsChecked(false);
      changed = true;
    }
  }
  if (changed) config_.dialog_button_set = CollectButtonSet();
  DialogButtonsHeaderPanel().Visibility(
      special_mode ? Visibility::Collapsed : Visibility::Visible);
  DialogButtonsHeader().Visibility(special_mode ? Visibility::Collapsed
                                                : Visibility::Visible);
  ApplyDialogTitleField();
  DialogButtonsCustomCheck().Visibility(winui_mode
                                           ? Visibility::Visible
                                           : Visibility::Collapsed);
  DialogButtonsCombo().Visibility(classic_mode ? Visibility::Visible
                                               : Visibility::Collapsed);
  DialogButtonSetGrid().Visibility(winui_mode ? Visibility::Visible
                                              : Visibility::Collapsed);
  const Visibility custom_list = winui_mode && config_.dialog_buttons_custom
      ? Visibility::Visible : Visibility::Collapsed;
  DialogButtonList().Visibility(custom_list);
  BtnDialogButtonAdd().Visibility(custom_list);
  const std::vector<std::string>& apis = api_names_;
  DialogWidthCombo().Visibility(classic_mode ? Visibility::Visible
                                             : Visibility::Collapsed);
  DialogBarCombo().IsEnabled(!narrow_classic && classic_mode &&
                             dialog_api_index_ < static_cast<int>(apis.size()) &&
                             apis[dialog_api_index_] == "TaskDialogIndirect");
  ApplySpecialVisibility();
  ApplyDialogIconKindVisibility();
}

void MainWindow::SetIconFollowStyle(bool on) {
  icon_follow_placeholder_ = on;
  ToastIconBox().FontStyle(on ? winrt::Windows::UI::Text::FontStyle::Italic
                             : winrt::Windows::UI::Text::FontStyle::Normal);
  if (on) {
    ToastIconBox().Foreground(SolidColorBrush(
        Windows::UI::ColorHelper::FromArgb(255, 150, 150, 150)));
  } else {
    ToastIconBox().ClearValue(
        winrt::Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
  }
}

void MainWindow::ApplyIconFollowPlaceholder() {
  if (icon_follow_placeholder_) return;
  if (config_.toast.app_path.empty() ||
      config_.toast.app_icon != config_.toast.app_path) return;
  if (ToastIconBox().FocusState() != FocusState::Unfocused) return;
  ToastIconBox().Text(
      ToHString(locale_.Get(cea::keys::kWindowToastUseAppIcon)));
  SetIconFollowStyle(true);
}

void MainWindow::OnIconBoxGotFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (!icon_follow_placeholder_) return;
  SetIconFollowStyle(false);
  ToastIconBox().Text(ToHString(config_.toast.app_icon));
}

void MainWindow::OnIconBoxLostFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (icon_follow_placeholder_) return;
  if (FromHString(ToastIconBox().Text()) != config_.toast.app_path) {
    if (!initializing_ && !suppress_events_) ReadControlsToConfig();
    return;
  }
  ApplyIconFollowPlaceholder();
}

void MainWindow::ApplyDelayAutoPlaceholder() {
  if (delay_auto_placeholder_) return;
  if (FromHString(IconsDelayBox().Text()) != "0") return;
  if (IconsDelayBox().FocusState() != FocusState::Unfocused) return;
  delay_auto_placeholder_ = true;
  IconsDelayBox().Text(
      ToHString(locale_.Get(cea::keys::kWindowCaptureDelayAuto)));
  IconsDelayBox().FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
  IconsDelayBox().Foreground(SolidColorBrush(
      Windows::UI::ColorHelper::FromArgb(255, 150, 150, 150)));
}

void MainWindow::ApplyFontSizeAutoPlaceholder() {
  const std::string text = FromHString(DialogFontSizeBox().Text());
  const std::string placeholder =
      locale_.Get(cea::keys::kDialogFontSizeDefault);
  if (font_size_auto_placeholder_ && text == placeholder) return;
  if (!text.empty() && text != "0" && text != placeholder) return;
  if (DialogFontSizeBox().FocusState() != FocusState::Unfocused) return;
  font_size_auto_placeholder_ = true;
  if (text != placeholder) DialogFontSizeBox().Text(ToHString(placeholder));
  DialogFontSizeBox().FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
  DialogFontSizeBox().Foreground(SolidColorBrush(
      Windows::UI::ColorHelper::FromArgb(255, 150, 150, 150)));
}

void MainWindow::OnFontSizeBoxGotFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (!font_size_auto_placeholder_) return;
  font_size_auto_placeholder_ = false;
  DialogFontSizeBox().Text(winrt::hstring(L""));
  DialogFontSizeBox().FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
  DialogFontSizeBox().ClearValue(
      winrt::Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
}

void MainWindow::OnFontSizeBoxLostFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (!initializing_ && !suppress_events_) ReadControlsToConfig();
  const std::string text = FromHString(DialogFontSizeBox().Text());
  if (!text.empty() && text != "0" &&
      text != locale_.Get(cea::keys::kDialogFontSizeDefault)) return;
  ApplyFontSizeAutoPlaceholder();
}

void MainWindow::OnDelayBoxGotFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (!delay_auto_placeholder_) return;
  delay_auto_placeholder_ = false;
  IconsDelayBox().Text(L"0");
  IconsDelayBox().FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
  IconsDelayBox().ClearValue(
      winrt::Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
}

void MainWindow::OnDelayBoxLostFocus(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (FromHString(IconsDelayBox().Text()) != "0") return;
  if (!initializing_ && !suppress_events_) ReadControlsToConfig();
  ApplyDelayAutoPlaceholder();
}

void MainWindow::ApplyDialogIconKindVisibility() {
  const bool title_custom = DialogTitleIconKindCombo().SelectedIndex() == 5;
  const bool body_custom = DialogBodyIconKindCombo().SelectedIndex() == 5;
  TitleIconCustomPanel().Visibility(title_custom ? Visibility::Visible
                                                 : Visibility::Collapsed);
  BodyIconCustomPanel().Visibility(body_custom ? Visibility::Visible
                                               : Visibility::Collapsed);
  ApplyIconIndexVisibility();
}

void MainWindow::OnDialogIconKindChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
}

void MainWindow::OnDialogModeChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplyDialogModeVisibility();
}

void MainWindow::OnDialogWidthChanged(
    winrt::Windows::Foundation::IInspectable const&,
    winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplyDialogModeVisibility();
  PersistConfig();
}

void MainWindow::OnDialogButtonsComboChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
}

void MainWindow::ShowPageTag(winrt::hstring const& tag) {
  PageHome().Visibility(tag == L"home" ? Visibility::Visible : Visibility::Collapsed);
  PageCapture().Visibility(tag == L"capture" ? Visibility::Visible : Visibility::Collapsed);
  PageUac().Visibility(tag == L"uac" ? Visibility::Visible : Visibility::Collapsed);
  PageToast().Visibility(tag == L"toast" ? Visibility::Visible : Visibility::Collapsed);
  PageDialog().Visibility(tag == L"dialog" ? Visibility::Visible : Visibility::Collapsed);
  PageSettings().Visibility(tag == L"settings" ? Visibility::Visible : Visibility::Collapsed);
  PageAbout().Visibility(tag == L"about" ? Visibility::Visible : Visibility::Collapsed);
  Microsoft::UI::Xaml::FrameworkElement page = nullptr;
  if (tag == L"home") page = PageHome();
  else if (tag == L"capture") page = PageCapture();
  else if (tag == L"uac") page = PageUac();
  else if (tag == L"toast") page = PageToast();
  else if (tag == L"dialog") page = PageDialog();
  else if (tag == L"settings") page = PageSettings();
  else if (tag == L"about") page = PageAbout();
  AnimatePageEntrance(page);
}

namespace {
// A card needs roughly this much room to keep its two-column inner grids usable.
constexpr double kMinPageColumnWidth = 480.0;
constexpr int kMaxPageColumns = 3;
const wchar_t kColumnGridTag[] = L"cea_page_columns";
// Credit rows on the about page: avatar + name + links must stay on one line.
constexpr double kMinCreditColumnWidth = 240.0;
constexpr double kCreditColumnSpacing = 18.0;
constexpr int kMaxCreditColumns = 4;
}

/*
 Wrap each content page's children in a Grid once. Keeping the original
 elements (never cloning them) lets the same cards be placed into 1..3
 columns just by changing Row/Column attached properties. A section title and
 the card below it are bound into one cell so they can never be torn apart.
*/
void MainWindow::EnsurePageColumnGrids() {
  const std::vector<Panel> pages = {PageCapture(), PageUac(), PageToast(),
                                    PageDialog(), PageSettings()};
  for (auto const& page : pages) {
    auto children = page.Children();
    if (children.Size() == 1) {
      auto existing = children.GetAt(0).try_as<Grid>();
      if (existing && unbox_value_or<winrt::hstring>(
              existing.Tag(), L"") == kColumnGridTag) continue;
    }
    Grid grid;
    grid.Tag(box_value(winrt::hstring(kColumnGridTag)));
    grid.ColumnSpacing(12);
    grid.RowSpacing(12);
    grid.VerticalAlignment(VerticalAlignment::Top);
    std::vector<UIElement> items;
    const unsigned int count = children.Size();
    for (unsigned int i = 0; i < count; ++i) items.push_back(children.GetAt(i));
    children.Clear();
    for (std::size_t i = 0; i < items.size();) {
      if (items[i].try_as<TextBlock>() && i + 1 < items.size()) {
        StackPanel section;
        section.Spacing(6);
        section.VerticalAlignment(VerticalAlignment::Top);
        section.Children().Append(items[i]);
        section.Children().Append(items[i + 1]);
        grid.Children().Append(section);
        i += 2;
      } else {
        /*
         Grid rows take the tallest card's height; without Top alignment a
         short hint card would stretch into a tall empty panel.
        */
        items[i].as<FrameworkElement>().VerticalAlignment(VerticalAlignment::Top);
        grid.Children().Append(items[i]);
        ++i;
      }
    }
    children.Append(grid);
  }
}

void MainWindow::ApplyPageColumns(double available, double viewport_height) {
  EnsurePageColumnGrids();
  int cols = static_cast<int>(available / kMinPageColumnWidth);
  if (cols < 1) cols = 1;
  if (cols > kMaxPageColumns) cols = kMaxPageColumns;
  if (cols == page_columns_ && viewport_height == page_columns_height_) return;
  page_columns_ = cols;
  page_columns_height_ = viewport_height;
  GridLength star;
  star.Value = 1.0;
  star.GridUnitType = GridUnitType::Star;
  const std::vector<Panel> pages = {PageCapture(), PageUac(), PageToast(),
                                    PageDialog(), PageSettings()};
  for (auto const& page : pages) {
    auto grid = page.Children().GetAt(0).as<Grid>();
    auto children = grid.Children();
    const int count = static_cast<int>(children.Size());
    // Never create an empty column: a page with two cards uses two columns.
    int page_cols = cols;
    if (count > 0 && count - 1 < page_cols) page_cols = count - 1;
    if (page_cols < 1) page_cols = 1;
    if (page_cols > 1 && viewport_height > 0) {
      /*
       Prefer one column whenever the stacked page fits the viewport: short
       pages (a hint card + one form card) look better together than split.
      */
      double stacked = 0.0;
      for (int i = 0; i < count; ++i) {
        auto item = children.GetAt(i).as<UIElement>();
        try {
          item.Measure(winrt::Windows::Foundation::Size{
              static_cast<float>(available), 100000.0f});
          stacked += item.DesiredSize().Height;
        } catch (...) {
        }
        stacked += 12.0;
      }
      if (stacked <= viewport_height - 8.0) page_cols = 1;
    }
    auto definitions = grid.ColumnDefinitions();
    definitions.Clear();
    for (int c = 0; c < page_cols; ++c) {
      ColumnDefinition column;
      column.Width(star);
      definitions.Append(column);
    }
    // First child is the page header: it always spans the whole width.
    const int card_rows = count > 1 ? (count - 2 + page_cols) / page_cols : 0;
    auto rows = grid.RowDefinitions();
    rows.Clear();
    for (int r = 0; r < 1 + card_rows; ++r) {
      RowDefinition row;
      row.Height(GridLengthHelper::Auto());
      rows.Append(row);
    }
    if (count > 0) {
      auto header = children.GetAt(0).as<FrameworkElement>();
      Grid::SetRow(header, 0);
      Grid::SetColumn(header, 0);
      Grid::SetColumnSpan(header, page_cols);
    }
    for (int i = 1; i < count; ++i) {
      auto item = children.GetAt(i).as<FrameworkElement>();
      const int k = i - 1;
      Grid::SetRow(item, 1 + k / page_cols);
      Grid::SetColumn(item, k % page_cols);
      Grid::SetColumnSpan(item, 1);
    }
  }
}

void MainWindow::ApplyAboutColumns(double available) {
  if (available < kMinCreditColumnWidth) available = kMinCreditColumnWidth;
  GridLength star;
  star.Value = 1.0;
  star.GridUnitType = GridUnitType::Star;
  const std::vector<Grid> lists = {
      AboutAuthorsList(), AboutTrailblazersList(), AboutThanksList(),
      AboutContributorsList()};
  /*
   Use one column count for every credit section. Sizing each section by its
   own widest row made the author/tester/thanks blocks start at different
   x positions, which looks broken on wide windows.
  */
  double widest = kMinCreditColumnWidth;
  for (auto const& grid : lists) {
    auto children = grid.Children();
    for (unsigned int i = 0; i < children.Size(); ++i) {
      auto item = children.GetAt(i).as<UIElement>();
      try {
        item.Measure(winrt::Windows::Foundation::Size{100000.0f, 100000.0f});
        if (item.DesiredSize().Width > widest)
          widest = item.DesiredSize().Width;
      } catch (...) {
      }
    }
  }
  int cols = static_cast<int>((available + kCreditColumnSpacing) /
                              (widest + kCreditColumnSpacing));
  if (cols < 1) cols = 1;
  if (cols > kMaxCreditColumns) cols = kMaxCreditColumns;
  for (auto const& grid : lists) {
    auto definitions = grid.ColumnDefinitions();
    definitions.Clear();
    for (int c = 0; c < cols; ++c) {
      ColumnDefinition column;
      column.Width(star);
      definitions.Append(column);
    }
    auto children = grid.Children();
    const int count = static_cast<int>(children.Size());
    auto rows = grid.RowDefinitions();
    rows.Clear();
    for (int r = 0; r < (count + cols - 1) / cols; ++r) {
      RowDefinition row;
      row.Height(GridLengthHelper::Auto());
      rows.Append(row);
    }
    for (int i = 0; i < count; ++i) {
      auto item = children.GetAt(i).as<FrameworkElement>();
      item.VerticalAlignment(VerticalAlignment::Top);
      item.HorizontalAlignment(HorizontalAlignment::Left);
      Grid::SetRow(item, i / cols);
      Grid::SetColumn(item, i % cols);
    }
  }
}

void MainWindow::OnContentScrollSizeChanged(
    winrt::Windows::Foundation::IInspectable const&,
    winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&) {
  const double available = ContentScroll().ViewportHeight() - 32.0;
  PageAbout().MinHeight(available > 0 ? available : 0.0);
  ApplyPageColumns(ContentScroll().ViewportWidth() - 48.0,
                   ContentScroll().ViewportHeight());
  ApplyAboutColumns(ContentScroll().ViewportWidth() - 128.0);
}

void MainWindow::NavView_SelectionChanged(
    NavigationView const&,
    NavigationViewSelectionChangedEventArgs const& args) {
  if (suppress_events_) return;
  auto item = args.SelectedItemContainer();
  if (!item) return;
  const winrt::hstring tag = unbox_value_or<winrt::hstring>(item.Tag(), L"home");
  if (tag == L"exit") {
    if (config_.confirm_exit) {
      ConfirmExitDialog();
      return;
    }
    ExitApplication(AppWindowHandle());
    return;
  }
  if (tag == L"uac") UpdateUacAdminHint();
  ShowPageTag(tag);
  last_nav_item_ = NavView().SelectedItem();
}

void MainWindow::OnTemplateClick(
    winrt::Windows::Foundation::IInspectable const& sender,
    RoutedEventArgs const&) {
  const std::wstring tag =
      unbox_value_or<winrt::hstring>(sender.as<Button>().Tag(), L"").c_str();
  const std::wstring::size_type colon = tag.find(L':');
  if (colon == std::wstring::npos) return;
  const std::string kind = cea::WideToUtf8(tag.substr(0, colon));
  const bool exporting = tag.substr(colon + 1) == L"export";
  ReadControlsToConfig();
  std::string err;
  if (exporting) {
    static const char* const kFormats[] = {"ini", "ahk", "vbs"};
    const int choice = DialogTemplateFormatCombo().SelectedIndex();
    const std::string format = kFormats[choice >= 0 && choice < 3 ? choice : 0];
    const std::wstring filter = TemplateFilter(format);
    const std::wstring ext = cea::Utf8ToWide(format);
    const std::wstring selected = PickSaveFilePath(
        cea::Utf8ToWide(locale_.Get(cea::keys::kButtonExportTemplate)),
        filter.c_str(), ext.c_str());
    if (selected.empty()) return;
    if (!cea::WriteTextFile(cea::WideToUtf8(selected),
                            cea::ExportTemplateAs(config_, kind, format), &err)) {
      SetStatus(locale_.Get(cea::keys::kLogErrorGeneric));
      return;
    }
    SetStatus(locale_.Get(cea::keys::kLogTemplateExported));
    return;
  }
  std::wstring open_filter;
  open_filter += L"Templates"; open_filter += L'\0';
  open_filter += L"*.ini;*.ahk;*.vbs"; open_filter += L'\0';
  open_filter += L"All files"; open_filter += L'\0';
  open_filter += L"*.*"; open_filter += L'\0';
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kButtonImportTemplate)),
      open_filter.c_str());
  if (selected.empty()) return;
  std::string text;
  if (!cea::ReadTextFile(cea::WideToUtf8(selected), &text, &err) ||
      !cea::ImportTemplateAs(text, kind, TemplateFormatOfPath(selected),
                             &config_, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorTemplateImport, err));
    return;
  }
  std::string save_err;
  cea::SaveConfig(config_path_, config_, &save_err);
  SyncControlsFromConfig();
  SetStatus(locale_.Get(cea::keys::kLogTemplateImported));
}

void MainWindow::OnBrowseUacIconClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kUacPageIcon)),
                    config_.uac_icon, &path, &index)) return;
  UacIconBox().Text(ToHString(cea::MakeIconSpec(path, index)));
  ReadControlsToConfig();
}

void MainWindow::ApplyAnimationSettings() {
}

void MainWindow::AnimatePageEntrance(
    Microsoft::UI::Xaml::FrameworkElement const& page) {
  if (!page || initializing_ || !config_.enable_animations) return;
  using Microsoft::UI::Xaml::Media::Animation::CubicEase;
  using Microsoft::UI::Xaml::Media::Animation::DoubleAnimation;
  using Microsoft::UI::Xaml::Media::Animation::EasingMode;
  using Microsoft::UI::Xaml::Media::Animation::Storyboard;
  auto transform = Microsoft::UI::Xaml::Media::CompositeTransform();
  page.RenderTransform(transform);
  page.Opacity(0);
  Storyboard board;
  CubicEase ease;
  ease.EasingMode(EasingMode::EaseOut);
  DoubleAnimation rise;
  rise.From(32.0);
  rise.To(0.0);
  rise.Duration(Microsoft::UI::Xaml::DurationHelper::FromTimeSpan(
      std::chrono::milliseconds(250)));
  rise.EasingFunction(ease);
  rise.EnableDependentAnimation(true);
  Storyboard::SetTarget(rise, transform);
  Storyboard::SetTargetProperty(rise, L"TranslateY");
  board.Children().Append(rise);
  DoubleAnimation fade;
  fade.From(0.0);
  fade.To(1.0);
  fade.Duration(Microsoft::UI::Xaml::DurationHelper::FromTimeSpan(
      std::chrono::milliseconds(167)));
  Storyboard::SetTarget(fade, page);
  Storyboard::SetTargetProperty(fade, L"Opacity");
  board.Children().Append(fade);
  try {
    board.Begin();
  } catch (...) {
    page.Opacity(1);
  }
}

void MainWindow::SetAnimatedVisibility(FrameworkElement const& element,
                                       bool visible) {
  if (!element) return;
  const bool was = element.Visibility() == Visibility::Visible;
  if (initializing_ || !config_.enable_animations || was == visible) {
    element.Opacity(1);
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
    return;
  }
  using Microsoft::UI::Xaml::Media::Animation::DoubleAnimation;
  using Microsoft::UI::Xaml::Media::Animation::Storyboard;
  Storyboard board;
  DoubleAnimation fade;
  fade.To(visible ? 1.0 : 0.0);
  fade.Duration(FadeDuration());
  Storyboard::SetTarget(fade, element);
  Storyboard::SetTargetProperty(fade, L"Opacity");
  board.Children().Append(fade);
  if (visible) {
    element.Opacity(0);
    element.Visibility(Visibility::Visible);
  } else {
    auto weak = winrt::make_weak(element);
    board.Completed([weak](winrt::Windows::Foundation::IInspectable const&,
                           winrt::Windows::Foundation::IInspectable const&) {
      if (auto el = weak.get()) {
        el.Opacity(1);
        el.Visibility(Visibility::Collapsed);
      }
    });
  }
  board.Begin();
}

void MainWindow::SetAnimatedEnabled(Control const& control, bool enabled) {
  if (!control) return;
  const double target = enabled ? 1.0 : 0.45;
  control.IsEnabled(enabled);
  if (initializing_ || !config_.enable_animations) {
    control.Opacity(target);
    return;
  }
  using Microsoft::UI::Xaml::Media::Animation::DoubleAnimation;
  using Microsoft::UI::Xaml::Media::Animation::Storyboard;
  Storyboard board;
  DoubleAnimation fade;
  fade.To(target);
  fade.Duration(FadeDuration());
  Storyboard::SetTarget(fade, control);
  Storyboard::SetTargetProperty(fade, L"Opacity");
  board.Children().Append(fade);
  board.Begin();
}

void MainWindow::UpdateUacAdminHint() {
  const bool needs_admin = cea::UacNeedsElevation();
  SetAnimatedVisibility(UacAdminHint(), needs_admin);
  /*
   Only the restart button stays usable until CEA runs elevated; every other
   UAC option is greyed out so the page cannot promise an unusable feature.
  */
  SetAnimatedEnabled(UacSignCombo(), !needs_admin);
  SetAnimatedEnabled(BtnGenerateUac(), !needs_admin);
  /*
   The signing hint is a plain TextBlock (no IsEnabled), so dim it explicitly
   to match the disabled controls around it.
  */
  UacHintText().Opacity(needs_admin ? 0.35 : 0.7);
}

void MainWindow::ApplyUacSignState() {
  UpdateUacAdminHint();
  const bool admin = !cea::UacNeedsElevation();
  const int choice = ComboSourceIndex(UacSignCombo(),
                                      UacSignCombo().SelectedIndex());
  const bool sign = choice == 1;
  /* The consent UI only paints a custom icon for the signed variant; every
     other custom field stays grey for unsigned and blocked prompts. */
  SetAnimatedEnabled(UacDisplayNameBox(), admin && sign);
  SetAnimatedEnabled(UacPublisherBox(), admin && sign);
  SetAnimatedEnabled(UacIconBox(), admin && sign);
  SetAnimatedEnabled(BtnBrowseUacIcon(), admin && sign);
  // The file name applies to every UAC variant, including signed prompts.
  SetAnimatedEnabled(UacFileNameBox(), admin);
  // Parameters apply to every UAC type; empty shows no arguments.
  SetAnimatedEnabled(UacParametersBox(), admin);
  // The output folder applies to every UAC variant, not only blocked prompts.
  SetAnimatedEnabled(UacOutputDirBox(), admin);
  SetAnimatedEnabled(BtnBrowseUacOutputDir(), admin);
}

void MainWindow::OnBrowseUacOutputDirClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  const std::wstring selected = PickFolderPath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kUacPageOutputDir)));
  if (!selected.empty()) UacOutputDirBox().Text(selected);
}

void MainWindow::OnUacSignChanged(
    winrt::Windows::Foundation::IInspectable const&,
    Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&) {
  if (suppress_events_ || initializing_) return;
  ReadControlsToConfig();
  ApplyUacSignState();
}

void MainWindow::OnRestartElevatedClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  /*
   Restart this front end elevated; the replacement owns the single-instance
   mutex as soon as this instance retires.
  */
  cea::RestartSelfElevated(reinterpret_cast<void*>(AppWindowHandle()),
                           L"Modern", L"uac");
}

void MainWindow::OnGenerateUacClick(winrt::Windows::Foundation::IInspectable const&,
                                   RoutedEventArgs const&) {
  ReadControlsToConfig();
  cea::UacSampleOptions options;
  options.display_name = config_.uac_display_name;
  options.publisher = config_.uac_publisher;
  options.icon_path = config_.uac_icon;
  options.icon_index = config_.uac_icon_index;
  options.file_name = config_.uac_file_name;
  options.output_dir = config_.uac_output_dir;
  options.parameters = config_.uac_parameters;
  options.sign = config_.uac_signed && !config_.uac_blocked_prompt;
  options.blocked_prompt = config_.uac_blocked_prompt;
  cea::UacSampleResult result;
  if (!cea::GenerateUacSample(options, &result)) {
    SetStatus(result.error.empty()
        ? locale_.Get(cea::keys::kLogErrorUacGenerate) : result.error);
    return;
  }
  SetStatus(locale_.Format(cea::keys::kLogUacDone, result.exe_path));
}

void MainWindow::OnCardGoCaptureClick(winrt::Windows::Foundation::IInspectable const&,
                                      RoutedEventArgs const&) {
  NavView().SelectedItem(NavCapture());
}

void MainWindow::OnCardGoToastClick(winrt::Windows::Foundation::IInspectable const&,
                                    RoutedEventArgs const&) {
  NavView().SelectedItem(NavToast());
}

void MainWindow::OnCardGoDialogClick(winrt::Windows::Foundation::IInspectable const&,
                                     RoutedEventArgs const&) {
  NavView().SelectedItem(NavDialog());
}

void MainWindow::OnCardGoSettingsClick(winrt::Windows::Foundation::IInspectable const&,
                                       RoutedEventArgs const&) {
  NavView().SelectedItem(NavSettings());
}

void MainWindow::OnQuickDesktopIconsClick(winrt::Windows::Foundation::IInspectable const&,
                                          RoutedEventArgs const&) {
  ReadControlsToConfig();
  const unsigned int delay = config_.desktop_icons_delay_ms;
  SetStatus(locale_.Format(cea::keys::kLogCaptureWait,
                           std::to_string(delay / 1000)));
  std::string produced, diag;
  HICON icon = reinterpret_cast<HICON>(::LoadImageW(
      ::GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
      LR_DEFAULTCOLOR | LR_DEFAULTSIZE));
  const cea::Status s = cea::CaptureDesktopIconsWithTray(
      reinterpret_cast<void*>(AppWindowHandle()), reinterpret_cast<void*>(icon),
      config_.output_dir, config_.output_name, delay, &produced, &diag,
      config_.desktop_taskbar_separate, true);
  SetStatus(s.ok ? locale_.Format(cea::keys::kLogSaved, produced)
                 : locale_.Get(cea::keys::kLogErrorCaptureFailed));
  if (!diag.empty()) AppendLog(diag);
  if (s.ok) ShowCaptureNotification(produced);
}

void MainWindow::OnCaptureNowClick(winrt::Windows::Foundation::IInspectable const&,
                                   RoutedEventArgs const&) {
  ReadControlsToConfig();
  if (config_.capture_target == "desktop_icons") {
    OnQuickDesktopIconsClick(nullptr, nullptr);
    return;
  }
  std::string produced, diag;
  void* target = 0;
  if (config_.capture_method == "overlay") {
    target = cea::SelectWindowWithOverlay(
        config_.keep_cea_visible ? nullptr
            : reinterpret_cast<void*>(AppWindowHandle()), &diag);
    if (!target) {
      SetStatus(diag.find("cancelled") != std::string::npos
                    ? locale_.Get(cea::keys::kLogOverlayCancel)
                    : locale_.Get(cea::keys::kLogErrorOverlay));
      return;
    }
  }
  if (!target) target = cea::PickCaptureTarget(config_.keep_cea_visible);
  cea::WindowShotResult shot;
  cea::WindowShotOptions shot_options = config_.window_shot;
  shot_options.include_cea_window = config_.keep_cea_visible;
  const cea::Status s = cea::CaptureWindowVariants(
      config_.output_dir, config_.output_name, target, shot_options,
      &shot, &diag);
  if (s.ok && produced.empty()) produced = shot.primary_path;
  SetStatus(s.ok ? locale_.Format(cea::keys::kLogSaved, produced)
                 : locale_.Get(cea::keys::kLogErrorCaptureFailed));
  if (!diag.empty()) AppendLog(diag);
  if (s.ok) ShowCaptureNotification(produced);
}

void MainWindow::OnGoComposeClick(winrt::Windows::Foundation::IInspectable const&,
                                  RoutedEventArgs const&) {
  NavView().SelectedItem(NavCapture());
}

void MainWindow::AutoFillComposeOutput() {
  const std::string white = FromHString(WhiteImageBox().Text());
  const std::string black = FromHString(BlackImageBox().Text());
  if (white.empty() || black.empty()) return;
  const std::string current = FromHString(ComposeOutputBox().Text());
  if (!current.empty() && current != compose_auto_output_) return;
  const std::string white_dir = NormalizeDirForCompare(cea::DirName(white));
  const std::string black_dir = NormalizeDirForCompare(cea::DirName(black));
  std::string dir = white_dir == black_dir
      ? cea::DirName(white) : DesktopDirectory();
  if (dir.empty()) return;
  const std::string stem = config_.output_name.empty() ? "CEA"
                                                       : config_.output_name;
  const std::string path = cea::JoinPath(dir, stem + ".png");
  compose_auto_output_ = path;
  ComposeOutputBox().Text(ToHString(path));
}

void MainWindow::OnBrowseWhiteClick(winrt::Windows::Foundation::IInspectable const&,
                                    RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kComposeWhite)),
      L"Images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.tiff\0All files\0*.*\0");
  if (selected.empty()) return;
  WhiteImageBox().Text(ToHString(cea::WideToUtf8(selected)));
  AutoFillComposeOutput();
  ReadControlsToConfig();
}

void MainWindow::OnBrowseBlackClick(winrt::Windows::Foundation::IInspectable const&,
                                    RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kComposeBlack)),
      L"Images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.tiff\0All files\0*.*\0");
  if (selected.empty()) return;
  BlackImageBox().Text(ToHString(cea::WideToUtf8(selected)));
  AutoFillComposeOutput();
  ReadControlsToConfig();
}

void MainWindow::OnBrowseComposeOutputClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  const std::wstring selected = PickSaveFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kComposeOutput)));
  if (selected.empty()) return;
  ComposeOutputBox().Text(ToHString(cea::WideToUtf8(selected)));
  compose_auto_output_.clear();
  ReadControlsToConfig();
}

void MainWindow::OnComposeExportClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ReadControlsToConfig();
  if (!cea::ComposeConfigured(config_)) {
    SetStatus(locale_.Get(cea::keys::kLogErrorCompose));
    return;
  }
  std::string produced, diag;
  const cea::Status s = cea::RunComposePipeline(
      cea::MakeComposeOptions(config_), &produced, &diag);
  if (s.ok) SetStatus(locale_.Format(cea::keys::kLogSaved, produced));
  else SetStatus(diag.empty() ? locale_.Get(cea::keys::kLogErrorGeneric) : diag);
}

void MainWindow::OnPickAppClick(winrt::Windows::Foundation::IInspectable const&,
                                RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kWindowToastPickApp)),
      L"Executable\0*.exe\0All files\0*.*\0");
  if (selected.empty()) return;

  const std::string leaf = cea::WideToUtf8(LeafName(selected));
  if (leaf.empty()) return;
  if (ToastSourceBox().Text().empty()) ToastSourceBox().Text(ToHString(leaf));
  ToastAumidBox().Text(ToHString(cea::ClampAumid("CrazyErrorAsseter." + leaf)));
  SetIconFollowStyle(false);
  config_.toast.app_path = cea::WideToUtf8(selected);
  ToastIconBox().Text(ToHString(config_.toast.app_path));
  ReadControlsToConfig();
  SetToastIconHint(false);

  std::string diag;
  const cea::Status result = cea::RegisterAppIdentity(config_.toast, &diag);
  SetStatus(result.ok
                ? locale_.Format(cea::keys::kLogAumidRegistered, config_.toast.aumid)
                : locale_.Format(cea::keys::kLogErrorAumid, diag));
  ApplyIconFollowPlaceholder();
}

void MainWindow::OnToastAppListChanged(
    winrt::Windows::Foundation::IInspectable const&,
    Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  const auto& apps = InstalledApps();
  const int source = ComboSourceIndex(ToastAppListCombo(),
                                      ToastAppListCombo().SelectedIndex());
  if (source <= 0 || source > static_cast<int>(apps.size())) return;
  if (source <= 0 || source > static_cast<int>(apps.size())) {
    cea::DiagLogf("TOAST", "app list: no selection (source=%d)", source);
    return;
  }
  const InstalledApp& app = apps[static_cast<std::size_t>(source - 1)];
  cea::DiagLogf("TOAST", "app list: selected=%s icon=%s index=%d",
                cea::WideToUtf8(app.name).c_str(),
                cea::WideToUtf8(app.icon).c_str(), source);
  ToastSourceBox().Text(ToHString(cea::WideToUtf8(app.name)));
  if (!app.aumid.empty()) {
    ToastAumidBox().Text(
        ToHString(cea::ClampAumid(cea::WideToUtf8(app.aumid))));
  } else {
    std::wstring aumid = L"CrazyErrorAsseter.";
    for (auto ch : app.name) {
      if (std::iswalnum(ch) || ch == L'_' || ch == L'.' || ch == L'-')
        aumid += ch;
      else if (ch <= L' ' && aumid[aumid.size() - 1] != L'_') aumid += L'_';
    }
    if (aumid == L"CrazyErrorAsseter.") aumid += L"App";
    ToastAumidBox().Text(ToHString(cea::WideToUtf8(aumid)));
  }
  const std::string icon = cea::WideToUtf8(app.icon);
  config_.toast.app_path = icon;
  ToastIconBox().Text(ToHString(icon));
  SetToastIconHint(icon.empty());
  SetIconFollowStyle(icon.empty());
  ReadControlsToConfig();
  RefreshAutoToastXml();
  if (app.aumid.empty()) {
    std::string diag;
    const cea::Status result = cea::RegisterAppIdentity(config_.toast, &diag);
    SetStatus(result.ok
                  ? locale_.Format(cea::keys::kLogAumidRegistered, config_.toast.aumid)
                  : locale_.Format(cea::keys::kLogErrorAumid, diag));
  }
  ApplyIconFollowPlaceholder();
}

void MainWindow::OnClearRegistrationsClick(
    winrt::Windows::Foundation::IInspectable const&,
    RoutedEventArgs const&) {
  std::string diag;
  const unsigned int removed = cea::UnregisterUserAppIdentities(&diag);
  if (!diag.empty()) AppendLog(diag);
  SetStatus(locale_.Format(cea::keys::kLogAumidCleared,
                           std::to_string(removed)));
}

void MainWindow::OnBrowseToastImage1Click(
    winrt::Windows::Foundation::IInspectable const&,
    RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kWindowToastImage1)),
      L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0All files\0*.*\0");
  if (selected.empty()) return;
  ToastImage1Box().Text(ToHString(cea::WideToUtf8(selected)));
  ReadControlsToConfig();
}

void MainWindow::OnBrowseToastImage2Click(
    winrt::Windows::Foundation::IInspectable const&,
    RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kWindowToastImage2)),
      L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0All files\0*.*\0");
  if (selected.empty()) return;
  ToastImage2Box().Text(ToHString(cea::WideToUtf8(selected)));
  ReadControlsToConfig();
}

void MainWindow::OnBrowseIconClick(winrt::Windows::Foundation::IInspectable const&,
                                   RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kWindowToastIcon)),
                    config_.toast.app_icon, &path, &index)) return;
  SetIconFollowStyle(false);
  ToastIconBox().Text(ToHString(cea::MakeIconSpec(path, index)));
  ReadControlsToConfig();
  SetToastIconHint(false);
}

void MainWindow::OnBrowseTitleIconClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kDialogTitleIcon)),
                    config_.dialog_custom.title_icon_path, &path, &index)) return;
  DialogTitleIconBox().Text(ToHString(cea::MakeIconSpec(path, index)));
  ReadControlsToConfig();
}

void MainWindow::OnBrowseBodyIconClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kDialogBodyIcon)),
                    config_.dialog_custom.body_icon_path, &path, &index)) return;
  DialogBodyIconBox().Text(ToHString(cea::MakeIconSpec(path, index)));
  ReadControlsToConfig();
}

void MainWindow::OnUseAppIconClick(winrt::Windows::Foundation::IInspectable const&,
                                   RoutedEventArgs const&) {
  if (!config_.toast.app_path.empty()) {
    SetIconFollowStyle(false);
    ToastIconBox().Text(ToHString(config_.toast.app_path));
    ReadControlsToConfig();
    std::string diag;
    cea::RegisterAppIdentity(config_.toast, &diag);
    ApplyIconFollowPlaceholder();
    SetToastIconHint(false);
  }
}

namespace {

cea::ToastRegions EffectiveToastRegions(const cea::AppConfig& config,
                                        const cea::LocaleTable& locale) {
  cea::ToastRegions regions = config.toast;
  if (regions.title.empty()) regions.title = locale.Get(cea::keys::kToastTitle);
  if (regions.body.empty()) regions.body = locale.Get(cea::keys::kToastBody);
  if (regions.source.empty()) regions.source = cea::keys::kAppBrand;
  if (regions.aumid.empty()) regions.aumid = cea::NextUserToastAumid();
  regions.aumid = cea::NormalizeUserAumid(regions.aumid);
  if (regions.app_icon.empty()) {
    wchar_t module[MAX_PATH] = {0};
    const DWORD length = ::GetModuleFileNameW(nullptr, module, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
      regions.app_icon = cea::WideToUtf8(std::wstring(module, length));
    }
  }
  return regions;
}

}

void MainWindow::OnExportToastXmlClick(winrt::Windows::Foundation::IInspectable const&,
                                       RoutedEventArgs const&) {
  ReadControlsToConfig();
  const cea::ToastRegions regions = EffectiveToastRegions(config_, locale_);
  std::string diag;
  cea::RegisterAppIdentity(regions, &diag);
  std::string xml, err;
  xml = FromHString(ToastXmlBox().Text());
  if (xml.empty() &&
      !cea::BuildToastXml(regions, &xml, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorXml, err));
    return;
  }
  const std::string path = cea::JoinPath(config_.output_dir, "toast.xml");
  if (!cea::WriteTextFile(path, xml, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorXml, path));
    return;
  }
  SetStatus(locale_.Format(cea::keys::kLogXmlSaved, path));
}

void MainWindow::OnPreviewToastClick(winrt::Windows::Foundation::IInspectable const&,
                                     RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string diag;
  /*
   AppUserModelId registrations must already exist before the first toast;
   cleaning them here invalidates the shell cache and drops the first show.
  */
  cea::ToastRegions regions = EffectiveToastRegions(config_, locale_);
  /*
   Windows caches DisplayName/IconUri per AUMID for the whole session; even
   deleting the registry key does not refresh it. Derive a fresh id from the
   chosen base so every generation gets the current source name and icon.
  */
  static const std::string kPrefix = "CrazyErrorAsseter.";
  std::string base = regions.aumid;
  if (base.compare(0, kPrefix.size(), kPrefix) == 0)
    base.erase(0, kPrefix.size());
  const std::string::size_type tail = base.rfind(".toast");
  if (tail != std::string::npos) base.resize(tail);
  if (base.empty()) base = "App";
  if (base.size() > 48) base.resize(48);
  const std::string fresh = cea::NextUserToastAumid();
  const std::string suffix = fresh.substr(kPrefix.size());
  const std::size_t fixed = kPrefix.size() + 1 + suffix.size();
  const std::size_t budget =
      fixed < cea::kMaxAumidLength ? cea::kMaxAumidLength - fixed : 1;
  if (base.size() > budget) base.resize(budget);
  if (base.empty()) base = "App";
  regions.aumid = cea::ClampAumid(kPrefix + base + "." + suffix);
  config_.toast.aumid = regions.aumid;
  ToastAumidBox().Text(ToHString(regions.aumid));
  cea::DiagLogf("TOAST", "preview aumid=%s source=%s icon=%s",
                regions.aumid.c_str(), regions.source.c_str(),
                config_.toast.app_icon.c_str());
  const cea::Status registered = cea::RegisterAppIdentity(regions, &diag);
  if (!registered.ok) {
    if (!diag.empty()) AppendLog(diag);
    SetStatus(locale_.Format(cea::keys::kLogErrorAumid, diag));
    return;
  }
  std::string xml, err;
  xml = FromHString(ToastXmlBox().Text());
  if (xml.empty() &&
      !cea::BuildToastXml(regions, &xml, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorXml, err));
    return;
  }
  try {
    winrt::Windows::Data::Xml::Dom::XmlDocument doc;
    doc.LoadXml(ToHString(xml));
    winrt::Windows::UI::Notifications::ToastNotification toast(doc);
    static unsigned long long sequence = 0;
    toast.Tag(ToHString(std::to_string(::GetTickCount64()) + "-" +
                        std::to_string(++sequence)));
    toast.Group(L"CEA");
    auto notifier =
        winrt::Windows::UI::Notifications::ToastNotificationManager::CreateToastNotifier(
            ToHString(regions.aumid));
    for (int attempt = 0; attempt < 2 &&
         notifier.Setting() !=
             winrt::Windows::UI::Notifications::NotificationSetting::Enabled;
         ++attempt) {
      cea::NotifyIdentityChanged();
      notifier =
          winrt::Windows::UI::Notifications::ToastNotificationManager::CreateToastNotifier(
              ToHString(regions.aumid));
    }
    if (notifier.Setting() !=
        winrt::Windows::UI::Notifications::NotificationSetting::Enabled) {
      AppendLog(locale_.Get(cea::keys::kLogErrorToastUnavailable));
    }
    notifier.Show(toast);
  } catch (...) {
    try {
      winrt::Windows::Data::Xml::Dom::XmlDocument doc;
      doc.LoadXml(ToHString(xml));
      winrt::Windows::UI::Notifications::ToastNotification toast(doc);
      toast.Tag(ToHString(std::to_string(::GetTickCount64()) + "-retry"));
      toast.Group(L"CEA");
      ::Sleep(500);
      winrt::Windows::UI::Notifications::ToastNotificationManager::CreateToastNotifier(
          ToHString(regions.aumid)).Show(toast);
    } catch (...) {
      SetStatus(locale_.Get(cea::keys::kLogErrorGeneric));
    }
  }
  /*
   Registrations stay alive for the session; startup maintenance and exit
   clean them so a just-created identity is never deleted before its toast.
  */
}

void MainWindow::OnLoadToastXmlClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  const std::wstring selected = PickFilePath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kToastPageLoadXml)),
      L"XML\0*.xml\0All files\0*.*\0");
  if (selected.empty()) return;
  std::string text, err;
  if (!cea::ReadTextFile(cea::WideToUtf8(selected), &text, &err)) {
    SetStatus(locale_.Format(cea::keys::kLogErrorTemplateImport, err));
    return;
  }
  ToastXmlBox().Text(ToHString(text));
  ReadControlsToConfig();
  SetStatus(locale_.Get(cea::keys::kLogTemplateImported));
}

void MainWindow::OnToastPresetChanged(
    winrt::Windows::Foundation::IInspectable const&,
    Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  RefreshAutoToastXml();
}

void MainWindow::AttachToastLiveEvents() {
  auto refresh = [this]() {
    if (initializing_ || suppress_events_) return;
    ReadControlsToConfig();
    /*
     The shell caches DisplayName/IconUri per AUMID, so identity registration
     happens once on Preview with a fresh id, not on every keystroke.
    */
    RefreshAutoToastXml();
  };
  std::function<void(DependencyObject const&)> walk =
      [&](DependencyObject const& node) {
        if (!node) return;
        if (auto box = node.try_as<TextBox>()) {
          box.TextChanged([refresh](winrt::Windows::Foundation::IInspectable const&,
                                   TextChangedEventArgs const&) { refresh(); });
        } else if (auto combo = node.try_as<ComboBox>()) {
          if (combo.Name() != L"ToastPresetCombo" &&
              combo.Name() != L"ToastAppListCombo") {
            combo.SelectionChanged(
                [refresh](winrt::Windows::Foundation::IInspectable const&,
                          Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&) {
                  refresh();
                });
          }
        } else if (auto check = node.try_as<CheckBox>()) {
          check.Checked([refresh](winrt::Windows::Foundation::IInspectable const&,
                                  RoutedEventArgs const&) { refresh(); });
          check.Unchecked([refresh](winrt::Windows::Foundation::IInspectable const&,
                                    RoutedEventArgs const&) { refresh(); });
        }
        const int count = VisualTreeHelper::GetChildrenCount(node);
        for (int i = 0; i < count; ++i)
          walk(VisualTreeHelper::GetChild(node, i));
      };
  walk(PageToast());
}

namespace {

void ReplaceTextNode(std::string* xml, int nth, const std::string& value) {
  if (!xml || value.empty()) return;
  const std::string escaped = EscapeXml(value);
  std::size_t pos = 0;
  int seen = 0;
  while (pos < xml->size()) {
    const std::size_t open = xml->find("<text", pos);
    if (open == std::string::npos) return;
    const std::size_t gt = xml->find('>', open);
    if (gt == std::string::npos) return;
    const std::size_t close = xml->find("</text>", gt + 1);
    if (close == std::string::npos) return;
    if (seen == nth) {
      xml->replace(gt + 1, close - gt - 1, escaped);
      return;
    }
    ++seen;
    pos = close + 7;
  }
}

void ReplaceToastAttribute(std::string* xml, const char* name,
                           const std::string& value) {
  if (!xml || value.empty()) return;
  const std::string key = std::string(name) + "=\"";
  const std::size_t key_at = xml->find(key);
  if (key_at != std::string::npos) {
    const std::size_t begin = key_at + key.size();
    const std::size_t end = xml->find('"', begin);
    if (end != std::string::npos) {
      xml->replace(begin, end - begin, EscapeXml(value));
      return;
    }
  }
  const std::size_t open = xml->find("<toast");
  if (open == std::string::npos) return;
  const std::size_t gt = xml->find('>', open);
  if (gt == std::string::npos) return;
  xml->insert(gt, " " + key + EscapeXml(value) + "\"");
}

}

void MainWindow::RefreshAutoToastXml() {
  const int index = ComboSourceIndex(ToastPresetCombo(),
                                     ToastPresetCombo().SelectedIndex());
  std::string xml;
  if (index <= 0) {
    std::string err;
    if (!cea::BuildToastXml(EffectiveToastRegions(config_, locale_), &xml, &err))
      return;
  } else {
    xml = ExpandToastPresetPaths(
        cea::ToastPresetXml(static_cast<unsigned int>(index - 1)));
    ReplaceTextNode(&xml, 0, config_.toast.title);
    ReplaceTextNode(&xml, 1, config_.toast.body);
    ReplaceToastAttribute(&xml, "launch", config_.toast.launch);
  }
  if (xml.empty()) return;
  const std::string current = FromHString(ToastXmlBox().Text());
  if (xml != current) {
    auto_toast_xml_ = xml;
    const bool was_suppressed = suppress_events_;
    suppress_events_ = true;
    ToastXmlBox().Text(ToHString(xml));
    suppress_events_ = was_suppressed;
  }
  ApplyToastControlAvailability();
}

void MainWindow::ApplyToastControlAvailability() {
  const std::string xml = FromHString(ToastXmlBox().Text());
  const bool has_xml = !xml.empty();
  BtnPreviewToast().IsEnabled(has_xml);
  BtnExportXml().IsEnabled(has_xml);
  ToastAttributionBox().IsEnabled(
      ToastShowAttributionCheck().IsChecked().GetBoolean());
  const bool auto_xml = ComboSourceIndex(ToastPresetCombo(),
      ToastPresetCombo().SelectedIndex()) <= 0;
  const bool selection = xml.find("<input") != std::string::npos;
  const bool progress = xml.find("<progress") != std::string::npos;
  ToastDropdownBox().IsEnabled(auto_xml || selection);
  ToastProgressValueBox().IsEnabled(auto_xml || progress);
  ToastProgressStatusBox().IsEnabled(auto_xml || progress);
  ToastLaunchBox().IsEnabled(true);
}

void MainWindow::ShowTaskDialogIndirectModern() {
  typedef HRESULT(WINAPI* FnTaskDialogIndirect)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);
  cea::DynamicLibrary comctl;
  if (!comctl.Open("comctl32.dll")) {
    SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }
  auto fn = comctl.ProcAs<FnTaskDialogIndirect>("TaskDialogIndirect");
  if (!fn) {
    SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }

  const std::wstring title = cea::Utf8ToWide(config_.dialog_title.empty()
      ? locale_.Get(cea::keys::kDialogTitle) : config_.dialog_title);
  const std::wstring instruction = cea::Utf8ToWide(config_.dialog_instruction.empty()
      ? locale_.Get(cea::keys::kDialogInstruction) : config_.dialog_instruction);
  const std::wstring body = cea::Utf8ToWide(config_.dialog_content.empty()
      ? locale_.Get(cea::keys::kDialogContent) : config_.dialog_content);

  TASKDIALOGCONFIG cfg;
  ZeroMemory(&cfg, sizeof(cfg));
  cfg.cbSize = sizeof(cfg);
  cfg.dwFlags = static_cast<TASKDIALOG_FLAGS>(TDF_ALLOW_DIALOG_CANCELLATION);
  cfg.cxWidth = 520;
  cfg.pszWindowTitle = title.c_str();
  cfg.pszMainInstruction = instruction.c_str();
  cfg.pszContent = body.c_str();

  const int btns = DialogButtonsComboIndex();
  if (btns == 1) cfg.dwCommonButtons = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON);
  else if (btns == 2) cfg.dwCommonButtons = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(TDCBF_YES_BUTTON | TDCBF_NO_BUTTON);
  else if (btns == 3) cfg.dwCommonButtons = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON);
  else cfg.dwCommonButtons = TDCBF_OK_BUTTON;

  const int bar = ComboSourceIndex(DialogBarCombo(),
                                   DialogBarCombo().SelectedIndex());
  ModernBarData bar_data = {0};
  const int icon_idx = DialogBodyIconKindCombo().SelectedIndex();
  int update_icon = 0;
  if (icon_idx == 1 || icon_idx == 4)
    update_icon = static_cast<int>(reinterpret_cast<INT_PTR>(TD_INFORMATION_ICON));
  else if (icon_idx == 2) update_icon = static_cast<int>(reinterpret_cast<INT_PTR>(TD_WARNING_ICON));
  else if (icon_idx == 3) update_icon = static_cast<int>(reinterpret_cast<INT_PTR>(TD_ERROR_ICON));

  if (bar == 1) cfg.pszMainIcon = MAKEINTRESOURCEW(kTdShieldBlueBar);
  else if (bar == 2) cfg.pszMainIcon = MAKEINTRESOURCEW(kTdShieldYellowBar);
  else if (bar == 3) cfg.pszMainIcon = MAKEINTRESOURCEW(kTdShieldRedBar);
  else if (bar == 4) cfg.pszMainIcon = MAKEINTRESOURCEW(kTdShieldGreenBar);
  else if (bar == 5) cfg.pszMainIcon = MAKEINTRESOURCEW(kTdShieldGrayBar);
  else cfg.pszMainIcon = (update_icon != 0) ? MAKEINTRESOURCEW(update_icon) : 0;

  if (bar >= 1 && bar <= 5 && update_icon != 0) {
    bar_data.update_icon_id = update_icon;
    cfg.pfCallback = &ModernTaskDialogCallback;
    cfg.lpCallbackData = reinterpret_cast<LONG_PTR>(&bar_data);
  }

  int button = 0;
  int radio = 0;
  BOOL verified = FALSE;
  fn(&cfg, &button, &radio, &verified);
}

void MainWindow::ShowMagicBoxDialog() {
  const std::vector<std::string>& names = api_names_;
  if (dialog_api_index_ < 0 ||
      dialog_api_index_ >= static_cast<int>(names.size())) return;
  const std::string& name = names[dialog_api_index_];

  if (config_.dialog_titlebar_width == "narrow") {
    // Narrow-titlebar compatibility is delegated to narrowhost.exe.
    cea::HeadlessDialogSpec spec;
    spec.title = config_.dialog_title.empty()
        ? locale_.Get(cea::keys::kDialogTitle) : config_.dialog_title;
    spec.instruction = config_.dialog_instruction.empty()
        ? locale_.Get(cea::keys::kDialogInstruction)
        : config_.dialog_instruction;
    spec.content = config_.dialog_content.empty()
        ? locale_.Get(cea::keys::kDialogContent) : config_.dialog_content;
    spec.icon = config_.dialog_icon;
    spec.buttons = kDialogButtons[DialogButtonsComboIndex()];
    spec.width = "narrow";
    spec.api = name;
    spec.title_icon_kind = config_.dialog_title_icon_kind;
    spec.title_icon_path = config_.dialog_custom.title_icon_path;
    spec.title_icon_index = config_.dialog_custom.title_icon_index;
    spec.body_icon_path = config_.dialog_custom.body_icon_path;
    spec.body_icon_index = config_.dialog_custom.body_icon_index;
    std::string diag;
    const cea::Status s = cea::ShowHeadlessDialog(spec, nullptr, &diag);
    if (!s.ok) SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }

  if (name == "TaskDialogIndirect") {
    ShowTaskDialogIndirectModern();
    return;
  }
  if (name == "TaskDialog") {
    ShowSimpleTaskDialogModern();
    return;
  }

  cea::DialogContent content = cea::DefaultDialogContent();
  if (!config_.dialog_title.empty()) {
    content.title = cea::LocalizedText::FromText(config_.dialog_title);
  }
  if (!config_.dialog_instruction.empty()) {
    content.instruction =
        cea::LocalizedText::FromText(config_.dialog_instruction);
  }
  if (!config_.dialog_content.empty()) {
    content.content = cea::LocalizedText::FromText(config_.dialog_content);
  }
  content.icon_flags = cea::DialogIconFlags(config_.dialog_icon);
  content.button_flags = cea::DialogButtonFlags(config_.dialog_buttons);

  const bool title_kind_icon =
      config_.dialog_title_icon_kind != "none" &&
      config_.dialog_title_icon_kind != "custom";
  const bool has_custom =
      title_kind_icon ||
      !config_.dialog_custom.title_icon_path.empty() ||
      !config_.dialog_custom.body_icon_path.empty() ||
      !config_.dialog_custom.font_face.empty() ||
      config_.dialog_custom.font_size > 0;
  if (has_custom && (name == "MessageBoxW" ||
                     name == "MessageBoxIndirectW" ||
                     name == "SHMessageBoxCheck")) {
    std::string diag;
    cea::ShowCustomDialog(config_.dialog_custom, content, locale_,
                          reinterpret_cast<void*>(AppWindowHandle()), &diag);
    return;
  }

  std::string diag;
  const cea::Status result = cea::ShowDialogApi(
      name, content, locale_, reinterpret_cast<void*>(AppWindowHandle()),
      CurrentOsVersion(), &diag);
  if (!result.ok) SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
}

// TaskDialog is Vista+ / comctl32 v6, loaded dynamically.
void MainWindow::ShowSimpleTaskDialogModern() {
  typedef HRESULT(WINAPI* FnTaskDialogSimple)(
      HWND, HINSTANCE, const wchar_t*, const wchar_t*, const wchar_t*,
      TASKDIALOG_COMMON_BUTTON_FLAGS, const wchar_t*, int*);
  cea::DynamicLibrary comctl;
  if (!comctl.Open("comctl32.dll")) {
    SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }
  auto fn = comctl.ProcAs<FnTaskDialogSimple>("TaskDialog");
  if (!fn) {
    SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }
  const std::wstring title = cea::Utf8ToWide(config_.dialog_title.empty()
      ? locale_.Get(cea::keys::kDialogTitle) : config_.dialog_title);
  const std::wstring instruction =
      cea::Utf8ToWide(config_.dialog_instruction.empty()
          ? locale_.Get(cea::keys::kDialogInstruction)
          : config_.dialog_instruction);
  const std::wstring body = cea::Utf8ToWide(config_.dialog_content.empty()
      ? locale_.Get(cea::keys::kDialogContent) : config_.dialog_content);

  const int buttons = DialogButtonsComboIndex();
  TASKDIALOG_COMMON_BUTTON_FLAGS flags = TDCBF_OK_BUTTON;
  if (buttons == 1) flags = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON);
  else if (buttons == 2) flags = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_YES_BUTTON | TDCBF_NO_BUTTON);
  else if (buttons == 3) flags = static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON);

  int button = 0;
  fn(static_cast<HWND>(AppWindowHandle()), nullptr, title.c_str(),
     instruction.c_str(), body.c_str(), flags, TD_INFORMATION_ICON, &button);
}

void MainWindow::OnPreviewDialogClick(
    winrt::Windows::Foundation::IInspectable const&,
    RoutedEventArgs const&) {
  ReadControlsToConfig();
  if (dialog_mode_index_ == 0) {
    ShowMagicBoxDialog();
    return;
  }
  if (dialog_mode_index_ == 1) {
    std::string diag;
    const cea::Status shown = cea::ShowSpecialDialog(
        config_, locale_, reinterpret_cast<void*>(AppWindowHandle()),
        CurrentOsVersion(), &diag);
    if (!shown.ok)
        SetStatus(locale_.Get(cea::keys::kLogErrorDialogUnsupported));
    return;
  }
  if (!config_.dialog_show_external) {
    ShowInAppDialog();
    return;
  }
  ShowStandaloneDialog();
}

winrt::Windows::Foundation::IAsyncAction MainWindow::ConfirmExitDialog() {
  ContentDialog dialog;
  dialog.XamlRoot(RootGrid().XamlRoot());
  dialog.RequestedTheme(RootGrid().RequestedTheme());
  MakeTitleOnlyDialog(dialog);
  dialog.Title(box_value(ToHString(locale_.Get(cea::keys::kDialogExitConfirm))));
  dialog.PrimaryButtonText(ToHString(locale_.Get(cea::keys::kButtonOk)));
  dialog.CloseButtonText(ToHString(locale_.Get(cea::keys::kButtonCancel)));
  dialog.DefaultButton(ContentDialogButton::Close);
  const auto result = co_await dialog.ShowAsync();
  if (result == ContentDialogResult::Primary) {
    ExitApplication(AppWindowHandle());
    co_return;
  }
  suppress_events_ = true;
  NavView().SelectedItem(last_nav_item_);
  suppress_events_ = false;
}

winrt::Windows::Foundation::IAsyncAction MainWindow::ShowInAppDialog() {
  ContentDialog dialog;
  dialog.XamlRoot(RootGrid().XamlRoot());
  dialog.RequestedTheme(RootGrid().RequestedTheme());
  const std::string title = config_.dialog_title.empty()
      ? locale_.Get(cea::keys::kDialogTitle) : config_.dialog_title;
  const std::string instruction = config_.dialog_instruction.empty()
      ? locale_.Get(cea::keys::kDialogInstruction) : config_.dialog_instruction;
  const std::string body = config_.dialog_content.empty()
      ? locale_.Get(cea::keys::kDialogContent) : config_.dialog_content;
  if (config_.dialog_show_title) dialog.Title(box_value(ToHString(title)));
  StackPanel panel;
  const int visible_text = (config_.dialog_show_instruction ? 1 : 0) +
                           (config_.dialog_show_content ? 1 : 0);
  panel.Spacing(visible_text > 1 ? 8 : 0);
  TextBlock inst;
  inst.Text(ToHString(instruction));
  inst.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
  inst.TextWrapping(TextWrapping::Wrap);
  TextBlock content;
  content.Text(ToHString(body));
  content.TextWrapping(TextWrapping::Wrap);
  if (config_.dialog_show_instruction) panel.Children().Append(inst);
  if (config_.dialog_show_content) panel.Children().Append(content);
  if (visible_text > 0) dialog.Content(panel);
  auto labels = ButtonLabels();
  if (!labels.empty()) dialog.PrimaryButtonText(ToHString(labels[0]));
  if (labels.size() > 1) dialog.CloseButtonText(ToHString(labels[1]));
  co_await dialog.ShowAsync();
}

void MainWindow::ShowStandaloneDialog() {
  static std::vector<winrt::Microsoft::UI::Xaml::Window> s_windows;
  if (s_windows.size() >= 8) s_windows.erase(s_windows.begin());

  winrt::Microsoft::UI::Xaml::Window window;
  window.SystemBackdrop(nullptr);
  window.Title(config_.dialog_show_title
      ? ToHString(config_.dialog_title.empty()
          ? locale_.Get(cea::keys::kDialogTitle) : config_.dialog_title)
      : winrt::hstring());

  Grid root;
  root.RequestedTheme(RootGrid().RequestedTheme());
  root.Background(SolidColorBrush(Windows::UI::ColorHelper::FromArgb(
      255, 32, 32, 32)));
  const int visible_text = (config_.dialog_show_instruction ? 1 : 0) +
                           (config_.dialog_show_content ? 1 : 0);
  const double pad_x = 20;
  const double pad_y = visible_text > 0 ? 16 : 12;
  root.Padding(Thickness(pad_x, pad_y, pad_x, pad_y));
  root.RowSpacing(visible_text > 0 ? 14 : 0);
  RowDefinition text_row;
  text_row.Height(GridLengthHelper::Auto());
  root.RowDefinitions().Append(text_row);
  RowDefinition button_row;
  button_row.Height(GridLengthHelper::Auto());
  root.RowDefinitions().Append(button_row);

  StackPanel text;
  text.Spacing(visible_text > 1 ? 8 : 0);
  TextBlock inst;
  inst.Text(ToHString(config_.dialog_instruction.empty()
      ? locale_.Get(cea::keys::kDialogInstruction) : config_.dialog_instruction));
  inst.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
  inst.FontSize(16);
  inst.TextWrapping(TextWrapping::Wrap);
  TextBlock body;
  body.Text(ToHString(config_.dialog_content.empty()
      ? locale_.Get(cea::keys::kDialogContent) : config_.dialog_content));
  body.TextWrapping(TextWrapping::Wrap);
  if (config_.dialog_show_instruction) text.Children().Append(inst);
  if (config_.dialog_show_content) text.Children().Append(body);
  Grid::SetRow(text, 0);
  root.Children().Append(text);

  StackPanel buttons;
  buttons.Orientation(Orientation::Horizontal);
  buttons.HorizontalAlignment(HorizontalAlignment::Right);
  buttons.Spacing(8);
  for (auto const& label : ButtonLabels()) {
    Button button;
    button.Content(box_value(ToHString(label)));
    button.MinWidth(76);
    button.Click([window](auto&&, auto&&) { window.Close(); });
    buttons.Children().Append(button);
  }
  Grid::SetRow(buttons, 1);
  root.Children().Append(buttons);

  window.Content(root);
  s_windows.push_back(window);

  auto app_window = window.AppWindow();
  auto presenter =
      winrt::Microsoft::UI::Windowing::OverlappedPresenter::CreateForDialog();
  app_window.SetPresenter(presenter);
  presenter.SetBorderAndTitleBar(config_.dialog_show_titlebar,
                                 config_.dialog_show_titlebar);
  presenter.IsResizable(false);

  HDC dc = ::GetDC(0);
  const int dpi = dc ? ::GetDeviceCaps(dc, LOGPIXELSX) : 96;
  if (dc) ::ReleaseDC(0, dc);
  const int scale = dpi > 0 ? dpi : 96;
  RECT work = {0, 0, 0, 0};
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int screen_dip = work.bottom > work.top
      ? ::MulDiv(work.bottom - work.top, 96, scale) : 720;

  root.Measure(winrt::Windows::Foundation::Size(4096, 4096));
  int width_dip = static_cast<int>(root.DesiredSize().Width) + 2;
  if (width_dip < 320) width_dip = 320;
  if (width_dip > 720) width_dip = 720;
  root.Measure(winrt::Windows::Foundation::Size(
      static_cast<float>(width_dip), 4096));
  int height_dip = static_cast<int>(root.DesiredSize().Height) + 2;
  if (config_.dialog_show_titlebar) height_dip += 32;
  const int min_height = visible_text > 0 ? 110 : 72;
  int max_height = screen_dip - 16;
  if (max_height > 900) max_height = 900;
  if (max_height < min_height) max_height = min_height;
  if (height_dip < min_height) height_dip = min_height;
  if (height_dip > max_height) height_dip = max_height;
  winrt::Windows::Graphics::SizeInt32 size;
  size.Width = ::MulDiv(width_dip, scale, 96);
  size.Height = ::MulDiv(height_dip, scale, 96);
  app_window.Resize(size);

  window.Activate();
  if (!config_.dialog_show_titlebar) {
    HWND hwnd = reinterpret_cast<HWND>(
        static_cast<uintptr_t>(app_window.Id().Value));
    if (hwnd && ::IsWindow(hwnd) && g_dialog_procs.find(hwnd) == g_dialog_procs.end()) {
      WNDPROC original = reinterpret_cast<WNDPROC>(::SetWindowLongPtrW(
          hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&DialogWindowProc)));
      if (original) g_dialog_procs[hwnd] = original;
    }
  }
}

void MainWindow::RefreshSpecialIconIndices() {
  const bool previous = suppress_events_;
  suppress_events_ = true;
  FillCombo(SpecialStopIconIndexCombo(),
            IconChoices(config_.special_stop_icon));
  FillCombo(SpecialStopTitleIconIndexCombo(),
            IconChoices(config_.special_stop_title_icon));
  suppress_events_ = previous;
  config_.special_stop_icon_index = 0;
  config_.special_stop_title_icon_index = 0;
  SpecialStopIconIndexCombo().SelectedIndex(0);
  SpecialStopTitleIconIndexCombo().SelectedIndex(0);
}

void MainWindow::OnResetDialogCustomClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  cea::ResetDialogCustomization(&config_);
  ApplyTexts();
  SyncControlsFromConfig();
  ApplyDialogModeVisibility();
  PersistConfig();
}

void MainWindow::OnSpecialColorChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplySpecialVisibility();
}

void MainWindow::OnSpecialCountChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplySpecialVisibility();
}

void MainWindow::OnSpecialAddOptionClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  if (config_.special_stop_option_count >= 5) return;
  ++config_.special_stop_option_count;
  SpecialStopCountCombo().SelectedIndex(config_.special_stop_option_count - 1);
  ApplySpecialVisibility();
  PersistConfig();
}

void MainWindow::OnBrowseSpecialStopIconClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kSpecialStopProgramIcon)),
                    config_.special_stop_icon, &path, &index)) return;
  const winrt::hstring spec = ToHString(cea::MakeIconSpec(path, index));
  const winrt::hstring before = SpecialStopIconBox().Text();
  const winrt::hstring title = SpecialStopTitleIconBox().Text();
  if (title.empty() || title == before) SpecialStopTitleIconBox().Text(spec);
  SpecialStopIconBox().Text(spec);
  ReadControlsToConfig();
  ApplySpecialIconIndexVisibility();
  ApplyDefaultFontStyles();
  PersistConfig();
}

void MainWindow::OnBrowseSpecialStopTitleIconClick(
    winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&) {
  ReadControlsToConfig();
  std::string path; int index = 0;
  if (!PickIconSpec(cea::Utf8ToWide(locale_.Get(cea::keys::kSpecialStopTitleIcon)),
                    config_.special_stop_title_icon, &path, &index)) return;
  SpecialStopTitleIconBox().Text(ToHString(cea::MakeIconSpec(path, index)));
  ReadControlsToConfig();
  ApplySpecialIconIndexVisibility();
  ApplyDefaultFontStyles();
  PersistConfig();
}

void MainWindow::OnBrowseOutputClick(winrt::Windows::Foundation::IInspectable const&,
                                     RoutedEventArgs const&) {
  const std::wstring selected = PickFolderPath(
      cea::Utf8ToWide(locale_.Get(cea::keys::kSettingsOutputDir)));
  if (selected.empty()) return;
  OutputDirBox().Text(ToHString(cea::WideToUtf8(selected)));
  ReadControlsToConfig();
}

void MainWindow::OnLanguageChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  const std::string lang = LanguageCodeAt(LanguageCombo().SelectedIndex());
  if (lang == config_.language) return;
  ReadControlsToConfig();
  if (!LoadLanguage(lang)) {
    SetStatus(locale_.Get(cea::keys::kLogErrorLocaleFile));
    return;
  }
  ApplyUiFont();
  ApplyTexts();
  SyncControlsFromConfig();
  ApplyRtlLayout();
  SetStatus(locale_.Get(cea::keys::kLogReady));
}

void MainWindow::OnDarkModeChanged(
    winrt::Windows::Foundation::IInspectable const&,
    SelectionChangedEventArgs const&) {
  if (initializing_ || suppress_events_) return;
  ReadControlsToConfig();
  ApplyTheme();
}


}
