#include "desktop_icon_flow_win.h"

#include "balloon_win.h"
#include "desktop_icons_win.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstddef>
#include <cstdio>
#include <string>

namespace cea {
namespace {

const unsigned int kTrayId = 2;
const wchar_t kTrayClass[] = L"CEA_DesktopIconTrayHost";
// Only the Modern (Win10/11) frontend enables Wallpaper Engine layer handling.
bool g_wallpaper_engine_compat = false;

bool NotifyIcon(HWND host, DWORD action, HICON icon) {
  NOTIFYICONDATAW nid;
  ZeroMemory(&nid, sizeof(nid));
  // Win2000 shell32 (5.0) only accepts the V1 NOTIFYICONDATAW size; retry larger sizes for newer shells.
  nid.cbSize = static_cast<DWORD>(offsetof(NOTIFYICONDATAW, dwState));
  nid.hWnd = host;
  nid.uID = kTrayId;
  if (action == NIM_ADD) {
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP + 2;
    nid.hIcon = icon ? icon : ::LoadIconW(0, IDI_APPLICATION);
    ::lstrcpynW(nid.szTip, L"Crazy Error Asseter", 128);
  }
  if (::Shell_NotifyIconW(action, &nid) != FALSE) return true;
  nid.cbSize = sizeof(nid);
  return ::Shell_NotifyIconW(action, &nid) != FALSE;
}

bool IsShellWindowClass(const wchar_t* name) {
  static const wchar_t* const kShellClasses[] = {
      L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
      L"NotifyIconOverflowWindow", L"Windows.UI.Core.CoreWindow",
      L"CEA_DesktopIconTrayHost", L"CEA_OverlaySelect_W", L"CEA_BalloonHost"};
  for (std::size_t i = 0;
       i < sizeof(kShellClasses) / sizeof(kShellClasses[0]); ++i) {
    if (::lstrcmpW(name, kShellClasses[i]) == 0) return true;
  }
  return false;
}

// Wallpaper Engine's desktop layer is not an app window; treat it as shell UI.
bool IsWallpaperWindowClass(const wchar_t* name) {
  wchar_t lower[96] = {0};
  for (int i = 0; i < 95 && name[i]; ++i) {
    lower[i] = (name[i] >= L'A' && name[i] <= L'Z')
        ? static_cast<wchar_t>(name[i] + L'a' - L'A') : name[i];
  }
  return ::wcsstr(lower, L"wallpaper") != 0;
}

struct OwnWindow {
  HWND hwnd;
  bool was_visible;
};

bool IsOwnHelperClass(const wchar_t* name) {
  static const wchar_t* const kHelpers[] = {
      L"CEA_DesktopIconTrayHost", L"CEA_BalloonHost",
      L"CEA_DesktopBackdrop_W", L"CEA_CaptureBackdrop_W",
      L"CEA_CaptureFocus_W", L"CEA_OverlaySelect_W"};
  for (std::size_t i = 0; i < sizeof(kHelpers) / sizeof(kHelpers[0]); ++i) {
    if (::lstrcmpW(name, kHelpers[i]) == 0) return true;
  }
  return false;
}

BOOL CALLBACK EnumOwnWindows(HWND hwnd, LPARAM param) {
  std::vector<OwnWindow>* list = reinterpret_cast<std::vector<OwnWindow>*>(param);
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid != ::GetCurrentProcessId()) return TRUE;
  if (!::IsWindowVisible(hwnd)) return TRUE;
  if (::GetParent(hwnd) == HWND_MESSAGE) return TRUE;
  const LONG_PTR ex_style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if ((ex_style & WS_EX_TOOLWINDOW) != 0 ||
      (ex_style & WS_EX_NOACTIVATE) != 0) return TRUE;
  wchar_t name[128] = {0};
  ::GetClassNameW(hwnd, name, 128);
  if (IsOwnHelperClass(name)) return TRUE;
  RECT rc;
  if (!::GetWindowRect(hwnd, &rc) || rc.right <= rc.left ||
      rc.bottom <= rc.top) return TRUE;
  OwnWindow rec;
  rec.hwnd = hwnd;
  rec.was_visible = true;
  list->push_back(rec);
  return TRUE;
}

// CaptureDesktopIconsTransparent skips our own PID when minimizing windows, leaving CEA dialogs on screen.
// Hide this process's visible top-level windows for the capture and restore them afterwards.
std::vector<OwnWindow> HideOwnWindows(std::string* diagnostic) {
  std::vector<OwnWindow> list;
  ::EnumWindows(&EnumOwnWindows, reinterpret_cast<LPARAM>(&list));
  for (std::size_t i = 0; i < list.size(); ++i) {
    ::ShowWindow(list[i].hwnd, SW_HIDE);
  }
  if (!list.empty() && diagnostic) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "hid %u own window(s); ",
                  static_cast<unsigned int>(list.size()));
    diagnostic->append(buf);
  }
  return list;
}

void RestoreOwnWindows(const std::vector<OwnWindow>& list) {
  for (std::size_t i = 0; i < list.size(); ++i) {
    if (list[i].was_visible && ::IsWindow(list[i].hwnd)) {
      ::ShowWindow(list[i].hwnd, SW_SHOWNA);
    }
  }
}

struct DesktopProbe {
  HWND app_window;
  int visible_apps;
  char sample_class[96];
};

BOOL CALLBACK CountDesktopApps(HWND hwnd, LPARAM data) {
  DesktopProbe* probe = reinterpret_cast<DesktopProbe*>(data);
  if (hwnd == probe->app_window) return TRUE;
  if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return TRUE;
  if (::GetWindow(hwnd, GW_OWNER) != 0) return TRUE;
  const LONG ex_style = ::GetWindowLongW(hwnd, GWL_EXSTYLE);
  if (ex_style & WS_EX_TOOLWINDOW) return TRUE;
  wchar_t name[96] = {0};
  ::GetClassNameW(hwnd, name, 96);
  if (IsShellWindowClass(name) ||
      (g_wallpaper_engine_compat && IsWallpaperWindowClass(name))) return TRUE;
  if (::GetWindowTextLengthW(hwnd) == 0) return TRUE;
  if (probe->visible_apps == 0) {
    for (int i = 0; i < 95 && name[i]; ++i)
      probe->sample_class[i] = static_cast<char>(name[i]);
    probe->sample_class[95] = '\0';
  }
  ++probe->visible_apps;
  return TRUE;
}

void WaitUntilDesktopClear(HWND app_window, unsigned int delay_ms,
                           std::string* diagnostic) {
  const unsigned int limit = delay_ms == 0 ? 1200 : (delay_ms > 1200 ? 1200 : delay_ms);
  const DWORD start = ::GetTickCount();
  MSG msg;
  bool clear = false;
  int remaining = 0;
  char sample[96] = {0};
  while (::GetTickCount() - start < limit) {
    while (::PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
    DesktopProbe probe;
    ZeroMemory(&probe, sizeof(probe));
    probe.app_window = app_window;
    ::EnumWindows(&CountDesktopApps, reinterpret_cast<LPARAM>(&probe));
    remaining = probe.visible_apps;
    for (int i = 0; i < 95; ++i) sample[i] = probe.sample_class[i];
    sample[95] = '\0';
    if (remaining == 0) {
      clear = true;
      break;
    }
    ::Sleep(40);
  }
  if (clear) ::Sleep(120);
  else if (diagnostic) {
    char buf[176];
    std::snprintf(buf, sizeof(buf),
                  "desktop-clear wait exhausted (%d window(s), e.g. %s); ",
                  remaining, sample[0] ? sample : "unknown");
    diagnostic->append(buf);
  }
}

}

Status CaptureDesktopIconsWithTray(void* app_window, void* app_icon,
                                   const std::string& output_dir,
                                   const std::string& base_name,
                                   unsigned int delay_ms,
                                   std::string* produced,
                                   std::string* diagnostic,
                                   bool split_icons_and_taskbar,
                                   bool wallpaper_engine_compat,
                                   bool desktop_text_shadow) {
  g_wallpaper_engine_compat = wallpaper_engine_compat;
  if (diagnostic) diagnostic->clear();
  HWND host = 0;
  bool registered = false;
  bool added = false;
  HWND window = static_cast<HWND>(app_window);

  WNDCLASSW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.lpfnWndProc = ::DefWindowProcW;
  wc.hInstance = ::GetModuleHandleW(0);
  wc.lpszClassName = kTrayClass;
  if (::RegisterClassW(&wc) != 0) registered = true;
  host = ::CreateWindowW(kTrayClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, 0,
                         wc.hInstance, 0);
  if (host) added = NotifyIcon(host, NIM_ADD, static_cast<HICON>(app_icon));

  // A bubble from our own notification is a shell popup; clear it explicitly before grabbing.
  DismissOwnBalloons();
  if (window) ::ShowWindow(window, SW_HIDE);
  const std::vector<OwnWindow> own_windows = HideOwnWindows(diagnostic);
  // No Win+D toggle: the capture minimizes/restores windows itself and needs the normal Progman/WorkerW z-order.
  WaitUntilDesktopClear(window, delay_ms, diagnostic);

  DesktopIconCaptureResult result;
  const Status capture = CaptureDesktopIconsTransparent(
      output_dir, base_name, false, static_cast<int>(delay_ms), &result,
      diagnostic, split_icons_and_taskbar, wallpaper_engine_compat,
      desktop_text_shadow);

  RestoreOwnWindows(own_windows);
  if (window) {
    ::ShowWindow(window, SW_SHOW);
    ::SetForegroundWindow(window);
  }
  if (added) NotifyIcon(host, NIM_DELETE, 0);
  if (host) ::DestroyWindow(host);
  if (registered) ::UnregisterClassW(kTrayClass, wc.hInstance);

  if (!capture.ok) return capture;
  if (produced) {
    *produced = split_icons_and_taskbar ? result.icons_path : result.full_path;
  }
  return Status::Ok();
}

}
