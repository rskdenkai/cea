// narrowhost.exe is an internal, GUI-less dialog host; it exits unless CEA launched it with --cea-narrow-host=1.
// The title-bar icon is applied separately from the in-window icon (TaskDialog uses pszMainIcon for both).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

typedef HRESULT(WINAPI* FnTaskDialogIndirect)(const TASKDIALOGCONFIG*, int*,
                                              int*, BOOL*);
typedef int(__stdcall* FnShMessageBoxCheck)(HWND, const wchar_t*, const wchar_t*,
                                            unsigned int, int, const wchar_t*);
typedef int(__stdcall* FnMsiMessageBox)(HWND, const wchar_t*, const wchar_t*,
                                        unsigned int, unsigned int);
typedef int(__stdcall* FnWtsSendMessage)(void*, unsigned long, wchar_t*,
                                         unsigned long, wchar_t*, unsigned long,
                                         unsigned long, unsigned long,
                                         unsigned long*, int);

const TASKDIALOG_FLAGS kTdfSizeToContent =
    static_cast<TASKDIALOG_FLAGS>(0x01000000);
const TASKDIALOG_FLAGS kTdfUseHiconMain =
    static_cast<TASKDIALOG_FLAGS>(0x00000002);

struct Options {
  std::wstring title;
  std::wstring instruction;
  std::wstring content;
  std::wstring icon;
  std::wstring buttons;
  std::wstring width;
  std::wstring parent;
  std::wstring api;
  std::wstring title_icon_kind;
  std::wstring title_icon;
  int title_icon_index;
  std::wstring body_icon;
  int body_icon_index;
  bool launched_by_cea;
  Options() : icon(L"info"), buttons(L"ok"), width(L"narrow"),
              api(L"TaskDialogIndirect"), title_icon_index(0),
              body_icon_index(0), launched_by_cea(false) {}
};

// Require a CEA front end as parent PID (Toolhelp32); Win10/11 only, so Toolhelp32 is always available.
bool ParentIsCea() {
  HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return true;
  PROCESSENTRY32W entry;
  ZeroMemory(&entry, sizeof(entry));
  entry.dwSize = sizeof(entry);
  const DWORD self = ::GetCurrentProcessId();
  DWORD parent = 0;
  if (::Process32FirstW(snap, &entry)) {
    do {
      if (entry.th32ProcessID == self) {
        parent = entry.th32ParentProcessID;
        break;
      }
    } while (::Process32NextW(snap, &entry));
  }
  std::wstring name;
  if (parent != 0 && ::Process32FirstW(snap, &entry)) {
    do {
      if (entry.th32ProcessID == parent) {
        name = entry.szExeFile;
        break;
      }
    } while (::Process32NextW(snap, &entry));
  }
  ::CloseHandle(snap);
  if (name.empty()) return true;
  for (std::size_t i = 0; i < name.size(); ++i) {
    if (name[i] >= L'A' && name[i] <= L'Z') name[i] += L'a' - L'A';
  }
  return name == L"cea.exe" || name == L"modern.exe" ||
         name == L"cea_modern.exe" ||
         name == L"legacy.exe" || name == L"relive.exe";
}

bool StartsWith(const std::wstring& text, const wchar_t* prefix) {
  return text.compare(0, ::wcslen(prefix), prefix) == 0;
}

int ToInt(const std::wstring& text) {
  return static_cast<int>(::wcstol(text.c_str(), 0, 10));
}

Options ParseCommandLine() {
  Options options;
  int count = 0;
  LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &count);
  if (!argv) return options;
  for (int i = 1; i < count; ++i) {
    std::wstring arg(argv[i] ? argv[i] : L"");
    if (!StartsWith(arg, L"--")) continue;
    const std::wstring::size_type eq = arg.find(L'=');
    if (eq == std::wstring::npos) continue;
    const std::wstring key = arg.substr(2, eq - 2);
    const std::wstring value = arg.substr(eq + 1);
    if (key == L"title") options.title = value;
    else if (key == L"instruction") options.instruction = value;
    else if (key == L"content") options.content = value;
    else if (key == L"icon") options.icon = value;
    else if (key == L"buttons") options.buttons = value;
    else if (key == L"width") options.width = value;
    else if (key == L"parent") options.parent = value;
    else if (key == L"api") options.api = value;
    else if (key == L"title-icon-kind") options.title_icon_kind = value;
    else if (key == L"title-icon") options.title_icon = value;
    else if (key == L"title-icon-index") options.title_icon_index = ToInt(value);
    else if (key == L"body-icon") options.body_icon = value;
    else if (key == L"body-icon-index") options.body_icon_index = ToInt(value);
    else if (key == L"cea-narrow-host" && value == L"1")
      options.launched_by_cea = true;
  }
  ::LocalFree(argv);
  return options;
}

TASKDIALOG_COMMON_BUTTON_FLAGS ButtonFlags(const std::wstring& name) {
  if (name == L"okcancel") return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON);
  if (name == L"yesno") return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_YES_BUTTON | TDCBF_NO_BUTTON);
  if (name == L"retrycancel") return static_cast<TASKDIALOG_COMMON_BUTTON_FLAGS>(
      TDCBF_RETRY_BUTTON | TDCBF_CANCEL_BUTTON);
  return TDCBF_OK_BUTTON;
}

unsigned int MessageBoxButtonFlags(const std::wstring& name) {
  if (name == L"okcancel") return MB_OKCANCEL;
  if (name == L"yesno") return MB_YESNO;
  if (name == L"retrycancel") return MB_RETRYCANCEL;
  return MB_OK;
}

unsigned int MessageBoxIconFlags(const std::wstring& name) {
  if (name == L"warning") return MB_ICONWARNING;
  if (name == L"error") return MB_ICONERROR;
  if (name == L"question") return MB_ICONQUESTION;
  if (name == L"info") return MB_ICONINFORMATION;
  return 0;
}

PCWSTR MainIcon(const std::wstring& name) {
  if (name == L"warning") return TD_WARNING_ICON;
  if (name == L"error") return TD_ERROR_ICON;
  if (name == L"none" || name == L"question") return 0;
  return TD_INFORMATION_ICON;
}

HICON LoadCustomIcon(const std::wstring& path, int index) {
  if (path.empty()) return 0;
  HICON icon = 0;
  return ::ExtractIconExW(path.c_str(), index, 0, &icon, 1) > 0 ? icon : 0;
}

HICON LoadSystemTitleIcon(const std::wstring& kind) {
  const wchar_t* id = 0;
  if (kind == L"info") id = IDI_INFORMATION;
  else if (kind == L"warning") id = IDI_WARNING;
  else if (kind == L"error") id = IDI_ERROR;
  else if (kind == L"question") id = IDI_QUESTION;
  return id ? ::LoadIconW(0, id) : 0;
}

HWND ParseParent(const std::wstring& text) {
  if (text.empty()) return 0;
  void* value = 0;
  if (::swscanf(text.c_str(), L"%p", &value) != 1) return 0;
  HWND hwnd = static_cast<HWND>(value);
  return ::IsWindow(hwnd) ? hwnd : 0;
}

HICON g_title_icon = 0;
HICON g_body_icon = 0;
bool g_owns_title_icon = false;
bool g_owns_body_icon = false;
bool g_hide_title_icon = false;
bool g_apply_title_icon = false;
HHOOK g_hook = 0;

void ApplyTitleIcon(HWND hwnd) {
  if (!g_apply_title_icon) return;
  ::SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 reinterpret_cast<LPARAM>(g_title_icon));
  ::SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                 reinterpret_cast<LPARAM>(g_title_icon));
}

BOOL CALLBACK ReplaceBodyIcon(HWND child, LPARAM data) {
  wchar_t name[64] = {0};
  ::GetClassNameW(child, name, 64);
  if (::lstrcmpW(name, L"Static") != 0) return TRUE;
  if ((::GetWindowLongW(child, GWL_STYLE) & SS_ICON) != SS_ICON) return TRUE;
  ::SendMessageW(child, STM_SETICON, static_cast<WPARAM>(data), 0);
  return FALSE;
}

LRESULT CALLBACK CbtProc(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HCBT_ACTIVATE) {
    HWND hwnd = reinterpret_cast<HWND>(wparam);
    wchar_t name[64] = {0};
    ::GetClassNameW(hwnd, name, 64);
    if (::lstrcmpW(name, L"#32770") == 0) {
      ApplyTitleIcon(hwnd);
      if (g_body_icon) {
        ::EnumChildWindows(hwnd, &ReplaceBodyIcon,
                           reinterpret_cast<LPARAM>(g_body_icon));
      }
    }
  }
  return ::CallNextHookEx(g_hook, code, wparam, lparam);
}

HRESULT CALLBACK DialogCallback(HWND hwnd, UINT notification, WPARAM, LPARAM,
                                LONG_PTR) {
  if (notification == TDN_DIALOG_CONSTRUCTED) {
    ApplyTitleIcon(hwnd);
    ::SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    ::SetForegroundWindow(hwnd);
    ::SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  }
  return S_OK;
}

void PrepareIcons(const Options& options) {
  if (!options.title_icon.empty()) {
    g_title_icon = LoadCustomIcon(options.title_icon, options.title_icon_index);
    g_owns_title_icon = g_title_icon != 0;
  }
  if (!g_title_icon && options.title_icon_kind != L"custom") {
    g_title_icon = LoadSystemTitleIcon(options.title_icon_kind);
  }
  g_hide_title_icon = options.title_icon_kind == L"none";
  g_apply_title_icon = !options.title_icon_kind.empty() || g_hide_title_icon ||
                       g_title_icon != 0;
  if (options.title_icon_kind.empty() && (options.icon == L"none" ||
      options.icon == L"question")) {
    g_apply_title_icon = true;
    g_title_icon = 0;
  }
  g_body_icon = LoadCustomIcon(options.body_icon, options.body_icon_index);
  g_owns_body_icon = g_body_icon != 0;
}

void ReleaseIcons() {
  if (g_title_icon && g_owns_title_icon) ::DestroyIcon(g_title_icon);
  if (g_body_icon && g_owns_body_icon) ::DestroyIcon(g_body_icon);
  g_title_icon = 0;
  g_body_icon = 0;
}

int ShowTaskDialog(const Options& options) {
  HMODULE comctl = ::LoadLibraryW(L"comctl32.dll");
  if (!comctl) return 0;
  FnTaskDialogIndirect fn = reinterpret_cast<FnTaskDialogIndirect>(
      ::GetProcAddress(comctl, "TaskDialogIndirect"));
  if (!fn) {
    ::FreeLibrary(comctl);
    return 0;
  }

  TASKDIALOGCONFIG cfg;
  ZeroMemory(&cfg, sizeof(cfg));
  cfg.cbSize = sizeof(cfg);
  cfg.hwndParent = ParseParent(options.parent);
  cfg.hInstance = 0;
  cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
  const bool narrow = options.width != L"wide";
  if (narrow) {
    cfg.dwFlags = static_cast<TASKDIALOG_FLAGS>(
        static_cast<unsigned long>(cfg.dwFlags) |
        static_cast<unsigned long>(kTdfSizeToContent));
    cfg.cxWidth = 0;
  } else {
    cfg.cxWidth = 520;
  }
  cfg.dwCommonButtons = ButtonFlags(options.buttons);
  if (g_body_icon) {
    cfg.dwFlags = static_cast<TASKDIALOG_FLAGS>(
        static_cast<unsigned long>(cfg.dwFlags) |
        static_cast<unsigned long>(kTdfUseHiconMain));
    cfg.hMainIcon = g_body_icon;
  } else {
    cfg.pszMainIcon = MainIcon(options.icon);
  }
  cfg.pszWindowTitle = options.title.empty() ? L"Crazy Error Asseter"
                                             : options.title.c_str();
  cfg.pszMainInstruction = options.instruction.empty()
                               ? 0 : options.instruction.c_str();
  cfg.pszContent = options.content.empty() ? 0 : options.content.c_str();
  cfg.pfCallback = DialogCallback;

  int button = 0;
  int radio = 0;
  BOOL verified = FALSE;
  const HRESULT hr = fn(&cfg, &button, &radio, &verified);
  ::FreeLibrary(comctl);
  return SUCCEEDED(hr) ? button : 0;
}

int ShowIndirect(const Options& options, unsigned int style) {
  MSGBOXPARAMSW params;
  ZeroMemory(&params, sizeof(params));
  params.cbSize = sizeof(params);
  params.hwndOwner = ParseParent(options.parent);
  params.lpszText = options.content.c_str();
  params.lpszCaption = options.title.c_str();
  params.dwStyle = style;
  params.lpszIcon = g_body_icon ? MAKEINTRESOURCEW(32512) : 0;
  return ::MessageBoxIndirectW(&params);
}

int ShowMessageBox(const Options& options) {
  const unsigned int style = MessageBoxIconFlags(options.icon) |
      MessageBoxButtonFlags(options.buttons) |
      (g_body_icon ? MB_USERICON : 0);
  g_hook = ::SetWindowsHookExW(WH_CBT, &CbtProc, 0, ::GetCurrentThreadId());
  int result = 0;
  if (options.api == L"SHMessageBoxCheck") {
    HMODULE shlwapi = ::LoadLibraryW(L"shlwapi.dll");
    FnShMessageBoxCheck fn = shlwapi
        ? reinterpret_cast<FnShMessageBoxCheck>(
              ::GetProcAddress(shlwapi, "SHMessageBoxCheckW"))
        : 0;
    if (fn) {
      result = fn(ParseParent(options.parent), options.content.c_str(),
                  options.title.c_str(), style, 0,
                  L"CrazyErrorAsseter.CheckOnce");
    } else {
      result = ShowIndirect(options, style);
    }
    if (shlwapi) ::FreeLibrary(shlwapi);
  } else if (options.api == L"MessageBoxW") {
    result = ::MessageBoxW(ParseParent(options.parent),
                           options.content.c_str(), options.title.c_str(),
                           style);
  } else {
    result = ShowIndirect(options, style);
  }
  if (g_hook) ::UnhookWindowsHookEx(g_hook);
  g_hook = 0;
  return result;
}

int ShowMsiMessageBox(const Options& options) {
  const unsigned int style = MessageBoxIconFlags(options.icon) |
      MessageBoxButtonFlags(options.buttons) |
      (g_body_icon ? MB_USERICON : 0);
  HMODULE msi = ::LoadLibraryW(L"msi.dll");
  FnMsiMessageBox fn = msi ? reinterpret_cast<FnMsiMessageBox>(
      ::GetProcAddress(msi, "MsiMessageBoxW")) : 0;
  if (!fn) {
    if (msi) ::FreeLibrary(msi);
    return ShowIndirect(options, style);
  }
  g_hook = ::SetWindowsHookExW(WH_CBT, &CbtProc, 0, ::GetCurrentThreadId());
  const int result = fn(ParseParent(options.parent), options.content.c_str(),
                        options.title.c_str(), style, 0);
  if (g_hook) ::UnhookWindowsHookEx(g_hook);
  g_hook = 0;
  ::FreeLibrary(msi);
  return result;
}

int ShowWtsMessage(const Options& options) {
  HMODULE wts = ::LoadLibraryW(L"wtsapi32.dll");
  FnWtsSendMessage fn = wts ? reinterpret_cast<FnWtsSendMessage>(
      ::GetProcAddress(wts, "WTSSendMessageW")) : 0;
  if (!fn) {
    if (wts) ::FreeLibrary(wts);
    return ShowIndirect(options, MessageBoxIconFlags(options.icon) |
        MessageBoxButtonFlags(options.buttons));
  }
  std::wstring title = options.title.empty()
      ? std::wstring(L"Crazy Error Asseter") : options.title;
  std::wstring body = options.content;
  unsigned long response = 0;
  const unsigned long kCurrentSession = 0xFFFFFFFF;
  const unsigned int style = MessageBoxIconFlags(options.icon) |
      MessageBoxButtonFlags(options.buttons);
  fn(0, kCurrentSession, &title[0],
     static_cast<unsigned long>(title.size() * sizeof(wchar_t)), &body[0],
     static_cast<unsigned long>(body.size() * sizeof(wchar_t)),
     style, 0, &response, 1);
  ::FreeLibrary(wts);
  return static_cast<int>(response);
}

}

int main() {
  const Options options = ParseCommandLine();
  if (!options.launched_by_cea || !ParentIsCea()) return 0;
  PrepareIcons(options);
  int result = 0;
  if (options.api == L"TaskDialog" ||
      options.api == L"TaskDialogIndirect" || options.api.empty()) {
    result = ShowTaskDialog(options);
  } else if (options.api == L"MsiMessageBox") {
    result = ShowMsiMessageBox(options);
  } else if (options.api == L"WTSSendMessage") {
    result = ShowWtsMessage(options);
  } else {
    result = ShowMessageBox(options);
  }
  ReleaseIcons();
  return result;
}
