#include "balloon_win.h"

#include "dynamic_library.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstddef>
#include <string>

namespace cea {
namespace {

typedef BOOL(WINAPI* FnShellNotifyIconW)(DWORD, PNOTIFYICONDATAW);

FnShellNotifyIconW ShellNotify() {
  static DynamicLibrary shell;
  if (!shell.IsOpen() && !shell.Open("shell32.dll")) return 0;
  return shell.ProcAs<FnShellNotifyIconW>("Shell_NotifyIconW");
}

// cbSize selects the NOTIFYICONDATAW layout; sizeof() from a newer SDK makes old shells reject it. Try V1 -> V2 -> V3.
unsigned int CompatIconDataSize() {
  return static_cast<unsigned int>(
      offsetof(NOTIFYICONDATAW, dwInfoFlags) + sizeof(DWORD));
}

// hBalloonIcon is guarded by NTDDI_VERSION; define the Vista+ layout locally since core compiles at _WIN32_WINNT=0x0500.
struct CeaNotifyIconDataW {
  DWORD cbSize;
  HWND hWnd;
  UINT uID;
  UINT uFlags;
  UINT uCallbackMessage;
  HICON hIcon;
  WCHAR szTip[128];
  DWORD dwState;
  DWORD dwStateMask;
  WCHAR szInfo[256];
  UINT uTimeout;
  WCHAR szInfoTitle[64];
  DWORD dwInfoFlags;
  GUID guidItem;
  HICON hBalloonIcon;
};

const DWORD kNiifUser = 0x00000004;
const DWORD kNiifLargeIcon = 0x00000020;
const unsigned int kBalloonTrayId = 1;
const UINT kNifGuid = 0x00000020;
// A stable GUID (Win7+) lets the shell replace an orphan icon from a crashed run. One GUID per product line.
const GUID kBalloonGuids[2] = {
    {0x7B2C4E11, 0x0A5D, 0x4F38,
     {0x9E, 0x21, 0xCE, 0xA0, 0x00, 0x00, 0x00, 0x01}},
    {0x7B2C4E11, 0x0A5D, 0x4F38,
     {0x9E, 0x21, 0xCE, 0xA0, 0x00, 0x00, 0x00, 0x02}}};
// Shell callback codes delivered in LOWORD(lParam) of uCallbackMessage.
const UINT kNinBalloonShow = 0x0402;
const UINT kNinBalloonHide = 0x0403;
const UINT kNinBalloonTimeout = 0x0404;
const UINT kNinBalloonUserClick = 0x0405;
const unsigned int kBalloonTimerId = 0x4A1;
const UINT kBalloonHookActivate = WM_APP + 11;
const unsigned int kDefaultDismissMs = 10000;
const unsigned int kMaxDurationMs = 60000;
const wchar_t kBalloonClass[] = L"CEA_BalloonHost";
HHOOK g_balloon_mouse_hook = 0;
HWND g_balloon_hook_host = 0;

// Win2000 (Shell32 5.0) shows NIF_INFO balloons but never sends
// NIN_BALLOONUSERCLICK; that callback arrived with Shell32 6.0 on XP.
struct CeaDllVersionInfo {
  DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID;
};
typedef HRESULT(WINAPI* FnDllGetVersion)(CeaDllVersionInfo*);
bool IsWin2000Shell() {
  static int cached = -1;
  if (cached >= 0) return cached != 0;
  cached = 0;
  HMODULE shell = ::LoadLibraryW(L"shell32.dll");
  if (!shell) return false;
  FnDllGetVersion fn = reinterpret_cast<FnDllGetVersion>(
      ::GetProcAddress(shell, "DllGetVersion"));
  CeaDllVersionInfo v;
  ZeroMemory(&v, sizeof(v));
  v.cbSize = sizeof(v);
  const bool w2k = fn && SUCCEEDED(fn(&v)) && v.dwMajorVersion == 5 &&
                   v.dwMinorVersion == 0;
  ::FreeLibrary(shell);
  cached = w2k ? 1 : 0;
  return w2k;
}

HWND TrayBalloonTip() {
  HWND tray = ::FindWindowW(L"Shell_TrayWnd", 0);
  DWORD tray_pid = 0;
  if (tray) ::GetWindowThreadProcessId(tray, &tray_pid);
  if (!tray_pid) return 0;
  HWND tip = ::FindWindowExW(0, 0, L"tooltips_class32", 0);
  while (tip) {
    DWORD pid = 0;
    ::GetWindowThreadProcessId(tip, &pid);
    if (pid == tray_pid && ::IsWindowVisible(tip)) {
      RECT r;
      if (::GetWindowRect(tip, &r) && r.right > r.left && r.bottom > r.top)
        return tip;
    }
    tip = ::FindWindowExW(0, tip, L"tooltips_class32", 0);
  }
  return 0;
}

LRESULT CALLBACK BalloonMouseHook(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HC_ACTION && wparam == WM_LBUTTONDOWN && g_balloon_hook_host) {
    const MSLLHOOKSTRUCT* m =
        reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
    HWND tip = m ? TrayBalloonTip() : 0;
    RECT r;
    if (tip && ::GetWindowRect(tip, &r) &&
        m->pt.x >= r.left && m->pt.x <= r.right &&
        m->pt.y >= r.top && m->pt.y <= r.bottom)
      ::PostMessageW(g_balloon_hook_host, kBalloonHookActivate, 0, 0);
  }
  return ::CallNextHookEx(0, code, wparam, lparam);
}

void InstallBalloonClickHook(HWND host) {
  if (g_balloon_mouse_hook || !IsWin2000Shell()) return;
  g_balloon_hook_host = host;
  g_balloon_mouse_hook = ::SetWindowsHookExW(
      WH_MOUSE_LL, &BalloonMouseHook, ::GetModuleHandleW(0), 0);
  if (!g_balloon_mouse_hook) g_balloon_hook_host = 0;
}

void RemoveBalloonClickHook() {
  if (g_balloon_mouse_hook) {
    ::UnhookWindowsHookEx(g_balloon_mouse_hook);
    g_balloon_mouse_hook = 0;
  }
  g_balloon_hook_host = 0;
}

PNOTIFYICONDATAW AsNotifyIcon(CeaNotifyIconDataW* data) {
  return reinterpret_cast<PNOTIFYICONDATAW>(data);
}

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

bool CopyToWchar(wchar_t* dst, std::size_t count, const std::wstring& src) {
  if (count == 0) return false;
  const std::size_t n = src.size() < count - 1 ? src.size() : count - 1;
  for (std::size_t i = 0; i < n; ++i) dst[i] = src[i];
  dst[n] = L'\0';
  return true;
}

void LoadBalloonIcons(const std::string& path, int index, HICON* large,
                      HICON* small) {
  *large = 0;
  *small = 0;
  if (path.empty()) return;
  const UINT got = ::ExtractIconExW(Utf8ToWide(path).c_str(), index, large,
                                    small, 1);
  if (got == static_cast<UINT>(-1) || got == 0) {
    if (*large) { ::DestroyIcon(*large); *large = 0; }
    if (*small) { ::DestroyIcon(*small); *small = 0; }
  }
}

void ClearBalloonIcon(HWND host, unsigned int size, bool relive = false) {
  FnShellNotifyIconW notify = ShellNotify();
  if (!notify) return;
  const unsigned int v3 = static_cast<unsigned int>(sizeof(CeaNotifyIconDataW));
  CeaNotifyIconDataW nid;
  ZeroMemory(&nid, sizeof(nid));
  nid.cbSize = size ? size : CompatIconDataSize();
  nid.hWnd = host;
  nid.uID = kBalloonTrayId;
  nid.uFlags = NIF_INFO;
  if (nid.cbSize == v3) {
    nid.uFlags |= kNifGuid;
    nid.guidItem = kBalloonGuids[relive ? 1 : 0];
  }
  notify(NIM_MODIFY, AsNotifyIcon(&nid));
  ZeroMemory(&nid, sizeof(nid));
  nid.cbSize = size ? size : CompatIconDataSize();
  nid.hWnd = host;
  nid.uID = kBalloonTrayId;
  if (nid.cbSize == v3) {
    nid.uFlags = kNifGuid;
    nid.guidItem = kBalloonGuids[relive ? 1 : 0];
  }
  notify(NIM_DELETE, AsNotifyIcon(&nid));
}

LRESULT CALLBACK BalloonHostProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam) {
  BalloonPresenter* self = reinterpret_cast<BalloonPresenter*>(
      ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (message == WM_TIMER && wparam == kBalloonTimerId) {
    ::KillTimer(hwnd, kBalloonTimerId);
    if (self) self->Dismiss();
    else ClearBalloonIcon(hwnd, CompatIconDataSize());
    return 0;
  }
  if (message == kBalloonHookActivate) {
    if (self) self->Activate();
    return 0;
  }
  if (message == WM_APP + 1) {
    const UINT code = LOWORD(static_cast<DWORD>(lparam));
    if (code == kNinBalloonUserClick || code == WM_LBUTTONUP ||
        code == WM_LBUTTONDBLCLK) {
      if (self) self->Activate();
      return 0;
    }
    // The shell dismissed the bubble; clear our icon instead of waiting for the timer.
    if (code == kNinBalloonTimeout || code == kNinBalloonHide) {
      ::KillTimer(hwnd, kBalloonTimerId);
      if (self) self->Dismiss();
      else ClearBalloonIcon(hwnd, CompatIconDataSize());
      return 0;
    }
    if (code == kNinBalloonShow) return 0;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

DWORD BalloonInfoFlags(const std::string& kind, bool custom_icon,
                       bool large_icon) {
  if (custom_icon) return kNiifUser | (large_icon ? kNiifLargeIcon : 0);
  if (kind == "info" || kind == "question") return NIIF_INFO;
  if (kind == "warning") return NIIF_WARNING;
  if (kind == "error") return NIIF_ERROR;
  return NIIF_NONE;
}

unsigned int ClampDuration(unsigned int ms) {
  if (ms == 0) return 0;
  if (ms < 1000) ms = 1000;
  if (ms > kMaxDurationMs) ms = kMaxDurationMs;
  return ms;
}

}

BalloonPresenter::BalloonPresenter(bool relive)
    : host_window_(0), relive_(relive), added_(false), class_registered_(false),
      custom_icon_(0), tray_icon_(0), icon_data_size_(0) {}

BalloonPresenter::~BalloonPresenter() { Cleanup(); }

void BalloonPresenter::Dismiss() {
  HWND host = reinterpret_cast<HWND>(host_window_);
  if (host) ::KillTimer(host, kBalloonTimerId);
  RemoveBalloonClickHook();
  if (added_ && host) ClearBalloonIcon(host, icon_data_size_, relive_);
  added_ = false;
  icon_data_size_ = 0;
  if (custom_icon_) {
    ::DestroyIcon(static_cast<HICON>(custom_icon_));
    custom_icon_ = 0;
  }
  if (tray_icon_ && tray_icon_ != custom_icon_) {
    ::DestroyIcon(static_cast<HICON>(tray_icon_));
  }
  tray_icon_ = 0;
  launch_path_.clear();
}

void BalloonPresenter::Activate() {
  if (!launch_path_.empty()) {
    const std::wstring path = launch_path_;
    ::ShellExecuteW(0, L"open", path.c_str(), 0, 0, SW_SHOWNORMAL);
  }
  Dismiss();
}

void BalloonPresenter::Cleanup() {
  Dismiss();
  if (host_window_ != 0) {
    ::DestroyWindow(reinterpret_cast<HWND>(host_window_));
    host_window_ = 0;
  }
  if (class_registered_) {
    ::UnregisterClassW(kBalloonClass, ::GetModuleHandleW(0));
    class_registered_ = false;
  }
}

bool BalloonPresenter::EnsureHost() {
  if (host_window_) return true;
  WNDCLASSW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.lpfnWndProc = BalloonHostProc;
  wc.hInstance = ::GetModuleHandleW(0);
  wc.lpszClassName = kBalloonClass;
  if (::RegisterClassW(&wc) != 0) class_registered_ = true;
  HWND host = ::CreateWindowW(kBalloonClass, L"", 0, 0, 0, 0, 0,
                              HWND_MESSAGE, 0, wc.hInstance, 0);
  if (!host) return false;
  ::SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  host_window_ = reinterpret_cast<void*>(host);
  return true;
}

Status BalloonPresenter::Show(const BalloonContent& content,
                              const LocaleTable& table, std::string* diagnostic) {
  launch_path_.clear();
  FnShellNotifyIconW notify = ShellNotify();
  if (notify == 0) {
    Note(diagnostic, "Shell_NotifyIconW missing");
    return Status::Error(keys::kLogErrorGetProcAddress,
                         std::string("Shell_NotifyIconW"));
  }
  if (!EnsureHost()) {
    Note(diagnostic, "CreateWindowW(HWND_MESSAGE) failed");
    return Status::Error(keys::kLogErrorGeneric);
  }
  HWND host = reinterpret_cast<HWND>(host_window_);

  HICON src_large = 0, src_small = 0;
  LoadBalloonIcons(content.source_path, content.source_index,
                   &src_large, &src_small);
  HICON tray_icon = src_small ? src_small : src_large;
  if (!tray_icon) {
    tray_icon = reinterpret_cast<HICON>(::LoadImageW(
        ::GetModuleHandleW(0), MAKEINTRESOURCEW(1), IMAGE_ICON,
        ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
  }
  HICON large = 0, small = 0, balloon_icon = 0;
  if (content.icon_kind == "custom") {
    LoadBalloonIcons(content.icon_path, content.icon_index, &large, &small);
    balloon_icon = large ? large : small;
  }
  void* old_custom = custom_icon_;
  void* old_tray = tray_icon_;
  custom_icon_ = 0;
  tray_icon_ = 0;
  if (src_large && src_large != tray_icon) ::DestroyIcon(src_large);
  if (src_small && src_small != tray_icon) ::DestroyIcon(src_small);
  if (large && large != balloon_icon) ::DestroyIcon(large);
  if (small && small != balloon_icon) ::DestroyIcon(small);
  custom_icon_ = balloon_icon;
  tray_icon_ = tray_icon;

  const unsigned int v3 = static_cast<unsigned int>(sizeof(CeaNotifyIconDataW));
  const unsigned int v2 = CompatIconDataSize();
  const unsigned int size = balloon_icon ? v3 : v2;

  CeaNotifyIconDataW nid;
  ZeroMemory(&nid, sizeof(nid));
  nid.cbSize = size;
  nid.hWnd = host;
  nid.uID = kBalloonTrayId;
  nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  if (size == v3 || icon_data_size_ == v3) {
    nid.uFlags |= kNifGuid;
    nid.guidItem = kBalloonGuids[relive_ ? 1 : 0];
  }
  nid.uCallbackMessage = WM_APP + 1;
  nid.hIcon = tray_icon ? tray_icon : ::LoadIconW(0, IDI_INFORMATION);
  CopyToWchar(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]),
              Utf8ToWide(keys::kAppBrand));
  // One icon per presenter: NIM_ADD once, NIM_MODIFY afterwards, or orphan tray icons accumulate.
  bool icon_ready = false;
  if (added_) {
    icon_ready = notify(NIM_MODIFY, AsNotifyIcon(&nid)) != FALSE;
    if (!icon_ready) added_ = false;
  }
  if (!icon_ready) {
    if (notify(NIM_ADD, AsNotifyIcon(&nid)) == FALSE) {
      nid.cbSize = v2;
      nid.uFlags &= ~kNifGuid;
      if (notify(NIM_ADD, AsNotifyIcon(&nid)) == FALSE) {
        Note(diagnostic, "NIM_ADD failed");
        return Status::Error(keys::kLogErrorGeneric);
      }
      icon_data_size_ = v2;
    } else {
      icon_data_size_ = size;
    }
    added_ = true;
  } else {
    icon_data_size_ = size;
  }
  if (old_custom) ::DestroyIcon(static_cast<HICON>(old_custom));
  if (old_tray && old_tray != old_custom) {
    ::DestroyIcon(static_cast<HICON>(old_tray));
  }

  const unsigned int duration = ClampDuration(content.duration_ms);
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring text = Utf8ToWide(content.text.Resolve(table));

  ZeroMemory(&nid, sizeof(nid));
  nid.cbSize = icon_data_size_ ? icon_data_size_ : v2;
  nid.hWnd = host;
  nid.uID = kBalloonTrayId;
  nid.uFlags = NIF_INFO;
  if (icon_data_size_ == v3) {
    nid.uFlags |= kNifGuid;
    nid.guidItem = kBalloonGuids[relive_ ? 1 : 0];
  }
  // uTimeout is ignored on Vista+; a timer dismisses the icon after the requested duration.
  nid.uTimeout = duration;
  nid.dwInfoFlags = BalloonInfoFlags(content.icon_kind,
      balloon_icon && icon_data_size_ == v3, large != 0);
  if (balloon_icon && icon_data_size_ == v3) nid.hBalloonIcon = balloon_icon;
  CopyToWchar(nid.szInfoTitle,
              sizeof(nid.szInfoTitle) / sizeof(nid.szInfoTitle[0]), title);
  CopyToWchar(nid.szInfo, sizeof(nid.szInfo) / sizeof(nid.szInfo[0]), text);
  if (notify(NIM_MODIFY, AsNotifyIcon(&nid)) == FALSE) {
    if (nid.dwInfoFlags != NIIF_INFO) {
      Note(diagnostic, "custom balloon icon rejected, fallback NIIF_INFO");
      nid.dwInfoFlags = NIIF_INFO;
      nid.hBalloonIcon = 0;
      nid.cbSize = v2;
      nid.uFlags = NIF_INFO;
      notify(NIM_MODIFY, AsNotifyIcon(&nid));
    } else {
      Note(diagnostic, "NIM_MODIFY(NIF_INFO) failed");
      return Status::Error(keys::kLogErrorGeneric);
    }
  }
  ::SetTimer(host, kBalloonTimerId,
             duration ? duration : kDefaultDismissMs, 0);
  launch_path_ = Utf8ToWide(content.click_path);
  InstallBalloonClickHook(host);
  return Status::Ok();
}

void DismissOwnBalloons() {
  FnShellNotifyIconW notify = ShellNotify();
  if (!notify) return;
  // Message-only windows live under HWND_MESSAGE; an empty szInfo with NIF_INFO removes the visible bubble.
  HWND host = ::FindWindowExW(HWND_MESSAGE, 0, kBalloonClass, 0);
  while (host) {
    const unsigned int v3 = static_cast<unsigned int>(sizeof(CeaNotifyIconDataW));
    const unsigned int v2 = CompatIconDataSize();
    for (int size_index = 0; size_index < 2; ++size_index) {
      const unsigned int size = size_index == 0 ? v2 : v3;
      for (int variant = 0; variant < 2; ++variant) {
        CeaNotifyIconDataW nid;
        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = size;
        nid.hWnd = host;
        nid.uID = kBalloonTrayId;
        nid.uFlags = NIF_INFO;
        if (size == v3) {
          nid.uFlags |= kNifGuid;
          nid.guidItem = kBalloonGuids[variant];
        }
        notify(NIM_MODIFY, AsNotifyIcon(&nid));
      }
    }
    host = ::FindWindowExW(HWND_MESSAGE, host, kBalloonClass, 0);
  }
}

}
