#include "single_instance.h"
#include "diag_log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <wchar.h>

#include <string>

namespace cea {
namespace {

// One UI per product line, not per logon session: Win32 and Relive must never block or activate each other.
const wchar_t* const kMutexPrefix = L"Local\\CEA_SingleInstance_";
const wchar_t* const kWinUiClass = L"WinUIDesktopWin32WindowClass";
const wchar_t* const kWin32Class = L"CEA_MainWindow_W";
const wchar_t* const kReliveClass = L"CEA_MainWindow_R";
const wchar_t* const kReliveExClass = L"CEA_MainWindow_E";
const wchar_t* const kWindowTitle = L"Crazy Error Asseter";

HANDLE g_instance_mutex = 0;
HANDLE g_handoff_event = 0;
const wchar_t* const kHandoffEvent = L"Local\\CEA_ElevationHandoff";

const wchar_t* ClassForLine(const wchar_t* line) {
  if (line && ::lstrcmpW(line, L"Relive") == 0) return kReliveClass;
  if (line && ::lstrcmpW(line, L"ReliveEX") == 0) return kReliveExClass;
  if (line && ::lstrcmpW(line, L"Modern") == 0) return kWinUiClass;
  return kWin32Class;
}

struct Search {
  const wchar_t* cls;
  HWND found;
};

BOOL CALLBACK FindCeaWindow(HWND hwnd, LPARAM data) {
  Search* search = reinterpret_cast<Search*>(data);
  wchar_t cls[64] = {0};
  ::GetClassNameW(hwnd, cls, 64);
  if (::lstrcmpW(cls, search->cls) != 0) return TRUE;
  wchar_t title[128] = {0};
  ::GetWindowTextW(hwnd, title, 128);
  if (::lstrcmpW(title, kWindowTitle) != 0) return TRUE;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid == ::GetCurrentProcessId()) return TRUE;
  search->found = hwnd;
  return FALSE;
}

/* EnumWindows skips hidden top-level windows. A front end parked in the tray
   still owns its mutex, so the class/title lookup brings that window back. */
HWND FindLineWindow(const wchar_t* line) {
  Search search = {ClassForLine(line), 0};
  ::EnumWindows(&FindCeaWindow, reinterpret_cast<LPARAM>(&search));
  if (search.found) return search.found;
  HWND hidden = ::FindWindowW(ClassForLine(line), kWindowTitle);
  if (hidden) {
    DWORD pid = 0;
    ::GetWindowThreadProcessId(hidden, &pid);
    if (pid == ::GetCurrentProcessId()) return 0;
  }
  return hidden;
}

}

bool AcquireSingleInstance(const wchar_t* line) {
  if (g_instance_mutex) return true;
  const std::wstring name = std::wstring(kMutexPrefix) + (line ? line : L"Win32");
  g_instance_mutex = ::CreateMutexW(0, FALSE, name.c_str());
  if (!g_instance_mutex) return true;
  if (::GetLastError() == ERROR_ALREADY_EXISTS) {
    ::CloseHandle(g_instance_mutex);
    g_instance_mutex = 0;
    DiagLogf("INSTANCE", "busy line=%ls", line ? line : L"Win32");
    return false;
  }
  DiagLogf("INSTANCE", "owned line=%ls", line ? line : L"Win32");
  return true;
}

void ActivateExistingInstance(const wchar_t* line) {
  const DWORD start = ::GetTickCount();
  for (;;) {
    HANDLE handoff = ::OpenEventW(SYNCHRONIZE, FALSE, kHandoffEvent);
    if (!handoff) break;
    ::CloseHandle(handoff);
    if (::GetTickCount() - start >= 1500) break;
    ::Sleep(50);
  }
  HWND hwnd = 0;
  const DWORD deadline = ::GetTickCount() + 2500;
  do {
    hwnd = FindLineWindow(line);
    if (hwnd) break;
    ::Sleep(50);
  } while (::GetTickCount() < deadline);
  if (!hwnd) {
    DiagLogf("INSTANCE", "no window to restore line=%ls",
             line ? line : L"Win32");
    return;
  }
  DiagLogf("INSTANCE", "restoring existing window line=%ls",
           line ? line : L"Win32");
  if (::IsIconic(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
  ::ShowWindow(hwnd, SW_SHOW);
  ::BringWindowToTop(hwnd);
  ::SetForegroundWindow(hwnd);
  if (::GetForegroundWindow() != hwnd) {
    FLASHWINFO flash;
    ZeroMemory(&flash, sizeof(flash));
    flash.cbSize = sizeof(flash);
    flash.hwnd = hwnd;
    flash.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    flash.uCount = 3;
    ::FlashWindowEx(&flash);
  }
}

void BeginElevationHandoff() {
  if (g_handoff_event) return;
  g_handoff_event = ::CreateEventW(0, TRUE, TRUE, kHandoffEvent);
}

void EndElevationHandoff() {
  if (!g_handoff_event) return;
  ::CloseHandle(g_handoff_event);
  g_handoff_event = 0;
}

void ReleaseSingleInstance() {
  if (!g_instance_mutex) return;
  ::CloseHandle(g_instance_mutex);
  g_instance_mutex = 0;
}

bool WaitForSingleInstance(const wchar_t* line, unsigned int timeout_ms) {
  const DWORD start = ::GetTickCount();
  for (;;) {
    if (AcquireSingleInstance(line)) return true;
    if (::GetTickCount() - start >= timeout_ms) return false;
    ::Sleep(100);
  }
}

bool WaitForPeerWindow(const wchar_t* line, unsigned int timeout_ms) {
  const DWORD start = ::GetTickCount();
  for (;;) {
    const HWND peer = FindLineWindow(line);
    if (!peer) return true;
    if (::GetTickCount() - start >= timeout_ms) {
      DWORD pid = 0;
      ::GetWindowThreadProcessId(peer, &pid);
      DiagLogf("INSTANCE", "peer window still alive pid=%lu",
               static_cast<unsigned long>(pid));
      return false;
    }
    ::Sleep(50);
  }
}

void WaitForPredecessor() {
  const wchar_t* cmd = ::GetCommandLineW();
  const wchar_t* at = cmd ? ::wcsstr(cmd, L"--cea-wait-pid=") : 0;
  if (!at) return;
  at += 15;
  DWORD pid = 0;
  for (int i = 0; i < 12 && at[i] >= L'0' && at[i] <= L'9'; ++i)
    pid = pid * 10 + static_cast<DWORD>(at[i] - L'0');
  if (!pid || pid == ::GetCurrentProcessId()) return;
  DiagLogf("INSTANCE", "waiting for predecessor pid=%lu",
           static_cast<unsigned long>(pid));
  HANDLE previous = ::OpenProcess(SYNCHRONIZE, FALSE, pid);
  if (!previous) {
    ::Sleep(500);
    return;
  }
  const DWORD wait = ::WaitForSingleObject(previous, 8000);
  DiagLogf("INSTANCE", "predecessor wait=%lu", static_cast<unsigned long>(wait));
  ::CloseHandle(previous);
}

}
