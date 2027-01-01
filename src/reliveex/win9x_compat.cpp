/*
 MSLU covers 82 of the W APIs core uses, but a handful of W exports and some
 Win2000-only APIs are still imported directly from the system DLLs. A Win9x
 loader rejects the whole exe when one of those is missing, so define the
 __imp_ thunks here: on NT-based systems forward to the native export, on
 Windows 95/98/ME fall back to an ANSI or no-op equivalent.
 Re-check objdump -p after changing the toolchain, GCC version or core sources.
*/

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0400
#include <windows.h>

namespace {

const int kCsidlPrograms = 0x0002;
const int kCsidlDesktop = 0x0010;
const unsigned long kCursorShowing = 1;
const long kEFail = static_cast<long>(0x80040005u);

bool IsWin9x() {
  OSVERSIONINFOA info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
  return ::GetVersionExA(&info) &&
         info.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS;
}

void* SystemProc(const char* dll, const char* name) {
  // Win9x exports some W entry points as stubs that always fail; never use them.
  if (IsWin9x()) {
    const char* end = name;
    while (*end) ++end;
    if (end > name && end[-1] == 'W') return 0;
  }
  HMODULE module = ::GetModuleHandleA(dll);
  return module ? reinterpret_cast<void*>(::GetProcAddress(module, name)) : 0;
}

bool IsIntResource(const void* p) {
  return (reinterpret_cast<unsigned long>(p) >> 16) == 0;
}

const wchar_t* ToWide(const char* text, wchar_t* buffer, int count) {
  if (!text) return 0;
  if (!::MultiByteToWideChar(CP_ACP, 0, text, -1, buffer, count)) buffer[0] = 0;
  return buffer;
}

const char* ToAnsi(const wchar_t* text, char* buffer, int count) {
  if (!text) return 0;
  if (!::WideCharToMultiByte(CP_ACP, 0, text, -1, buffer, count, 0, 0))
    buffer[0] = 0;
  return buffer;
}

// Structures declared locally: the Win9x-level headers do not expose them.
struct CeaFlashInfo {
  unsigned int cbSize;
  HWND hwnd;
  DWORD dwFlags;
  unsigned int uCount;
  DWORD dwTimeout;
};

struct CeaCursorInfo {
  DWORD cbSize;
  DWORD flags;
  HCURSOR hCursor;
  POINT ptScreenPos;
};

typedef BOOL(WINAPI* FnEnumResNamesProcW)(HMODULE, LPCWSTR, LPWSTR, LONG_PTR);
struct EnumNamesCtx {
  FnEnumResNamesProcW wide_proc;
  LONG_PTR param;
};

BOOL CALLBACK EnumNamesThunk(HMODULE module, LPCSTR type, LPSTR name,
                             LONG_PTR param) {
  EnumNamesCtx* ctx = reinterpret_cast<EnumNamesCtx*>(param);
  if (!ctx || !ctx->wide_proc) return FALSE;
  wchar_t wide[256];
  const wchar_t* name_wide = 0;
  if (IsIntResource(name)) {
    name_wide = reinterpret_cast<const wchar_t*>(name);
  } else {
    name_wide = ToWide(name, wide, 256);
  }
  wchar_t type_wide[256];
  const wchar_t* type_name = IsIntResource(type)
      ? reinterpret_cast<const wchar_t*>(type)
      : ToWide(type, type_wide, 256);
  return ctx->wide_proc(module, type_name,
                        const_cast<LPWSTR>(name_wide), ctx->param);
}

typedef BOOL(WINAPI* FnEnumResourceNamesW)(HMODULE, LPCWSTR, void*, LONG_PTR);
typedef BOOL(WINAPI* FnEnumResourceNamesA)(HMODULE, LPCSTR, void*, LONG_PTR);
BOOL WINAPI CompatEnumResourceNamesW(HMODULE module, LPCWSTR type,
                                     void* callback, LONG_PTR param) {
  FnEnumResourceNamesW fn = reinterpret_cast<FnEnumResourceNamesW>(
      SystemProc("KERNEL32.dll", "EnumResourceNamesW"));
  if (fn) return fn(module, type, callback, param);
  FnEnumResourceNamesA fallback = reinterpret_cast<FnEnumResourceNamesA>(
      SystemProc("KERNEL32.dll", "EnumResourceNamesA"));
  if (!fallback) return FALSE;
  char type_ansi[256];
  const char* type_name = IsIntResource(type)
      ? reinterpret_cast<const char*>(type)
      : ToAnsi(type, type_ansi, 256);
  EnumNamesCtx ctx = {reinterpret_cast<FnEnumResNamesProcW>(callback), param};
  return fallback(module, type_name,
                  reinterpret_cast<void*>(&EnumNamesThunk),
                  reinterpret_cast<LONG_PTR>(&ctx));
}

typedef LPWSTR(WINAPI* FnGetCommandLineW)();
LPWSTR WINAPI CompatGetCommandLineW() {
  FnGetCommandLineW fn = reinterpret_cast<FnGetCommandLineW>(
      SystemProc("KERNEL32.dll", "GetCommandLineW"));
  if (fn) return fn();
  static wchar_t* cached = 0;
  if (!cached) {
    const char* ansi = ::GetCommandLineA();
    const int count = ::MultiByteToWideChar(CP_ACP, 0, ansi, -1, 0, 0);
    if (count > 0) {
      cached = static_cast<wchar_t*>(
          ::LocalAlloc(LPTR, static_cast<unsigned int>(count) * sizeof(wchar_t)));
      if (cached) ::MultiByteToWideChar(CP_ACP, 0, ansi, -1, cached, count);
    }
  }
  return cached ? cached : const_cast<LPWSTR>(L"");
}

typedef BOOL(WINAPI* FnMoveFileExW)(LPCWSTR, LPCWSTR, DWORD);
BOOL WINAPI CompatMoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags) {
  FnMoveFileExW fn = reinterpret_cast<FnMoveFileExW>(
      SystemProc("KERNEL32.dll", "MoveFileExW"));
  if (fn) return fn(from, to, flags);
  char source[MAX_PATH], target[MAX_PATH];
  const char* a = ToAnsi(from, source, MAX_PATH);
  const char* b = ToAnsi(to, target, MAX_PATH);
  if (!a) return FALSE;
  if (!b) return ::DeleteFileA(a);
  if (::MoveFileA(a, b)) return TRUE;
  if (::CopyFileA(a, b, FALSE)) {
    ::DeleteFileA(a);
    return TRUE;
  }
  return FALSE;
}

bool IsDirectoryAnsi(const char* path) {
  if (!path || !*path) return false;
  const DWORD attr = ::GetFileAttributesA(path);
  return attr != INVALID_FILE_ATTRIBUTES &&
         (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

typedef int(WINAPI* FnSHCreateDirectoryExW)(HWND, LPCWSTR, const void*);
typedef int(WINAPI* FnSHCreateDirectoryExA)(HWND, LPCSTR, const void*);
int WINAPI CompatSHCreateDirectoryExW(HWND owner, LPCWSTR folder,
                                      const void* security) {
  char path[MAX_PATH];
  const char* a = ToAnsi(folder, path, MAX_PATH);
  if (!a) return 1;
  if (IsDirectoryAnsi(a)) return 0;
  /*
   shell32 4.x exports some W entry points as stubs that always fail, so a
   resolved helper is not proof that it worked. Verify the folder afterwards
   and fall through to manual creation when the helper does nothing.
  */
  FnSHCreateDirectoryExW fn = reinterpret_cast<FnSHCreateDirectoryExW>(
      SystemProc("shell32.dll", "SHCreateDirectoryExW"));
  if (fn) {
    const int rc = fn(owner, folder, security);
    if (rc == 0 || IsDirectoryAnsi(a)) return 0;
  }
  FnSHCreateDirectoryExA ansi = reinterpret_cast<FnSHCreateDirectoryExA>(
      SystemProc("shell32.dll", "SHCreateDirectoryExA"));
  if (ansi) {
    const int rc = ansi(owner, a, security);
    if (rc == 0 || IsDirectoryAnsi(a)) return 0;
  }
  // No shell helper before Win2000: create each level so nested output folders work.
  if (a[0] && a[1] == ':') {
    char* p = path + 2;
    if (*p == '\\' || *p == '/') ++p;
    for (char* at = p; *at; ++at) {
      if (*at != '\\' && *at != '/') continue;
      const char sep = *at;
      *at = 0;
      if (path[2] && !::CreateDirectoryA(path, 0) &&
          ::GetLastError() != ERROR_ALREADY_EXISTS) {
        const int err = static_cast<int>(::GetLastError());
        *at = sep;
        return err;
      }
      *at = sep;
    }
  }
  if (::CreateDirectoryA(a, 0) || ::GetLastError() == ERROR_ALREADY_EXISTS)
    return 0;
  return IsDirectoryAnsi(a) ? 0 : static_cast<int>(::GetLastError());
}

typedef long(WINAPI* FnSHGetFolderPathW)(HWND, int, HANDLE, DWORD, LPWSTR);
long WINAPI CompatSHGetFolderPathW(HWND owner, int folder, HANDLE token,
                                   DWORD flags, LPWSTR path) {
  char buffer[MAX_PATH] = {0};
  /*
   shell32 4.x can export these helpers as stubs that return a failure
   HRESULT. Keep probing the ANSI and shell-special-folder forms instead of
   handing the caller an empty desktop path (which produced bare filenames
   like CEA_desktop_full.png and a "cannot write PNG" log on NT4).
  */
  FnSHGetFolderPathW fn = reinterpret_cast<FnSHGetFolderPathW>(
      SystemProc("shell32.dll", "SHGetFolderPathW"));
  if (fn) {
    const long hr = fn(owner, folder, token, flags, path);
    if (hr >= 0 && path && path[0]) return hr;
  }
  typedef long(WINAPI* FnSHGetFolderPathA)(HWND, int, HANDLE, DWORD, LPSTR);
  FnSHGetFolderPathA ansi = reinterpret_cast<FnSHGetFolderPathA>(
      SystemProc("shell32.dll", "SHGetFolderPathA"));
  if (ansi) {
    const long hr = ansi(owner, folder, token, flags, buffer);
    if (hr >= 0 && buffer[0] && path) {
      ToWide(buffer, path, MAX_PATH);
      return hr;
    }
  }
  if (!path || (folder != kCsidlDesktop && folder != kCsidlPrograms))
    return kEFail;
  typedef BOOL(WINAPI* FnSHGetSpecialFolderPathA)(HWND, LPSTR, int, BOOL);
  FnSHGetSpecialFolderPathA special =
      reinterpret_cast<FnSHGetSpecialFolderPathA>(
          SystemProc("shell32.dll", "SHGetSpecialFolderPathA"));
  buffer[0] = 0;
  if (special && special(owner, buffer, folder, FALSE) && buffer[0]) {
    ToWide(buffer, path, MAX_PATH);
    return 0;
  }
  if (folder == kCsidlDesktop && ::GetWindowsDirectoryA(buffer, MAX_PATH) > 0) {
    if (::lstrlenA(buffer) + 9 < MAX_PATH) {
      ::lstrcatA(buffer, "\\Desktop");
      ToWide(buffer, path, MAX_PATH);
      return 0;
    }
  }
  return kEFail;
}

typedef int(WINAPI* FnMessageBoxW)(HWND, LPCWSTR, LPCWSTR, unsigned int);
int WINAPI CompatMessageBoxW(HWND owner, LPCWSTR text, LPCWSTR caption,
                             unsigned int style) {
  FnMessageBoxW fn = reinterpret_cast<FnMessageBoxW>(
      SystemProc("USER32.dll", "MessageBoxW"));
  if (fn) return fn(owner, text, caption, style);
  char body[1024], title[256];
  return ::MessageBoxA(owner, ToAnsi(text, body, 1024),
                       ToAnsi(caption, title, 256), style);
}

typedef HHOOK(WINAPI* FnSetWindowsHookExW)(int, HOOKPROC, HINSTANCE, DWORD);
HHOOK WINAPI CompatSetWindowsHookExW(int id, HOOKPROC proc, HINSTANCE instance,
                                     DWORD thread) {
  FnSetWindowsHookExW fn = reinterpret_cast<FnSetWindowsHookExW>(
      SystemProc("USER32.dll", "SetWindowsHookExW"));
  if (fn) return fn(id, proc, instance, thread);
  return ::SetWindowsHookExA(id, proc, instance, thread);
}

typedef unsigned short(WINAPI* FnGetUserDefaultUILanguage)();
unsigned short WINAPI CompatGetUserDefaultUILanguage() {
  FnGetUserDefaultUILanguage fn = reinterpret_cast<FnGetUserDefaultUILanguage>(
      SystemProc("KERNEL32.dll", "GetUserDefaultUILanguage"));
  return fn ? fn() : static_cast<unsigned short>(::GetUserDefaultLCID());
}

typedef BOOL(WINAPI* FnGetLayeredWindowAttributes)(HWND, DWORD*, BYTE*, DWORD*);
BOOL WINAPI CompatGetLayeredWindowAttributes(HWND window, DWORD* key,
                                             BYTE* alpha, DWORD* flags) {
  FnGetLayeredWindowAttributes fn =
      reinterpret_cast<FnGetLayeredWindowAttributes>(
          SystemProc("USER32.dll", "GetLayeredWindowAttributes"));
  return fn ? fn(window, key, alpha, flags) : FALSE;
}

typedef BOOL(WINAPI* FnSetLayeredWindowAttributes)(HWND, DWORD, BYTE, DWORD);
BOOL WINAPI CompatSetLayeredWindowAttributes(HWND window, DWORD key,
                                             BYTE alpha, DWORD flags) {
  FnSetLayeredWindowAttributes fn =
      reinterpret_cast<FnSetLayeredWindowAttributes>(
          SystemProc("USER32.dll", "SetLayeredWindowAttributes"));
  return fn ? fn(window, key, alpha, flags) : FALSE;
}

typedef BOOL(WINAPI* FnFlashWindowEx)(CeaFlashInfo*);
BOOL WINAPI CompatFlashWindowEx(CeaFlashInfo* info) {
  FnFlashWindowEx fn = reinterpret_cast<FnFlashWindowEx>(
      SystemProc("USER32.dll", "FlashWindowEx"));
  if (fn) return fn(info);
  return info ? ::FlashWindow(info->hwnd, TRUE) : FALSE;
}

typedef BOOL(WINAPI* FnGetCursorInfo)(CeaCursorInfo*);
BOOL WINAPI CompatGetCursorInfo(CeaCursorInfo* info) {
  FnGetCursorInfo fn = reinterpret_cast<FnGetCursorInfo>(
      SystemProc("USER32.dll", "GetCursorInfo"));
  if (fn) return fn(info);
  if (!info) return FALSE;
  info->flags = kCursorShowing;
  info->hCursor = 0;
  return ::GetCursorPos(&info->ptScreenPos);
}

typedef HWND(WINAPI* FnGetShellWindow)();
HWND WINAPI CompatGetShellWindow() {
  FnGetShellWindow fn = reinterpret_cast<FnGetShellWindow>(
      SystemProc("USER32.dll", "GetShellWindow"));
  return fn ? fn() : ::FindWindowA("Progman", 0);
}

typedef BOOL(WINAPI* FnTryEnterCriticalSection)(CRITICAL_SECTION*);
BOOL WINAPI CompatTryEnterCriticalSection(CRITICAL_SECTION* section) {
  FnTryEnterCriticalSection fn = reinterpret_cast<FnTryEnterCriticalSection>(
      SystemProc("KERNEL32.dll", "TryEnterCriticalSection"));
  if (fn) return fn(section);
  // Windows 95 / NT4 RTM lack the export; report busy instead of blocking,
  // so libstdc++'s try_lock takes its normal failure path.
  return FALSE;
}

typedef long(WINAPI* FnCoInitializeEx)(void*, DWORD);
long WINAPI CompatCoInitializeEx(void* reserved, DWORD coinit) {
  FnCoInitializeEx fn = reinterpret_cast<FnCoInitializeEx>(
      SystemProc("ole32.dll", "CoInitializeEx"));
  if (fn) return fn(reserved, coinit);
  typedef long(WINAPI* FnCoInitialize)(void*);
  FnCoInitialize init = reinterpret_cast<FnCoInitialize>(
      SystemProc("ole32.dll", "CoInitialize"));
  return init ? init(reserved) : kEFail;
}

}

void* cea_imp_enum_resource_names_w asm("__imp__EnumResourceNamesW@16") =
    reinterpret_cast<void*>(&CompatEnumResourceNamesW);
void* cea_imp_get_command_line_w asm("__imp__GetCommandLineW@0") =
    reinterpret_cast<void*>(&CompatGetCommandLineW);
void* cea_imp_move_file_ex_w asm("__imp__MoveFileExW@12") =
    reinterpret_cast<void*>(&CompatMoveFileExW);
void* cea_imp_sh_create_directory_ex_w asm("__imp__SHCreateDirectoryExW@12") =
    reinterpret_cast<void*>(&CompatSHCreateDirectoryExW);
void* cea_imp_sh_get_folder_path_w asm("__imp__SHGetFolderPathW@20") =
    reinterpret_cast<void*>(&CompatSHGetFolderPathW);
void* cea_imp_message_box_w asm("__imp__MessageBoxW@16") =
    reinterpret_cast<void*>(&CompatMessageBoxW);
void* cea_imp_set_windows_hook_ex_w asm("__imp__SetWindowsHookExW@16") =
    reinterpret_cast<void*>(&CompatSetWindowsHookExW);
void* cea_imp_get_user_default_ui_language
    asm("__imp__GetUserDefaultUILanguage@0") =
        reinterpret_cast<void*>(&CompatGetUserDefaultUILanguage);
void* cea_imp_get_layered_window_attributes
    asm("__imp__GetLayeredWindowAttributes@16") =
        reinterpret_cast<void*>(&CompatGetLayeredWindowAttributes);
void* cea_imp_set_layered_window_attributes
    asm("__imp__SetLayeredWindowAttributes@16") =
        reinterpret_cast<void*>(&CompatSetLayeredWindowAttributes);
void* cea_imp_flash_window_ex asm("__imp__FlashWindowEx@4") =
    reinterpret_cast<void*>(&CompatFlashWindowEx);
void* cea_imp_get_cursor_info asm("__imp__GetCursorInfo@4") =
    reinterpret_cast<void*>(&CompatGetCursorInfo);
void* cea_imp_get_shell_window asm("__imp__GetShellWindow@0") =
    reinterpret_cast<void*>(&CompatGetShellWindow);
void* cea_imp_try_enter_critical_section
    asm("__imp__TryEnterCriticalSection@4") =
        reinterpret_cast<void*>(&CompatTryEnterCriticalSection);
void* cea_imp_co_initialize_ex asm("__imp__CoInitializeEx@8") =
    reinterpret_cast<void*>(&CompatCoInitializeEx);
