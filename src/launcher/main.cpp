// CEA.exe is the x86 universal entry point (Win2000~11).
// Win10 1809+ x64 -> Modern; Vista~8.1 x64 -> native Win32; Vista~8.1 x86 -> in-process Win32; Win2000~XP -> Relive.
// -win32 / -relive force the in-process front ends for testing.

#include "../core/app_paths.h"
#include "../core/diag_log.h"
#include "../core/single_instance.h"
#include "../core/dynamic_library.h"
#include "../core/os_version.h"
#include "../core/win_text.h"
#include "../relive/app.h"
#include "../win32/app.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace {

int LaunchFrontEnd(const std::wstring& exe);

cea::OsVersion ReadOsVersion() {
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
  return cea::OsVersion();
}

std::wstring WidePath(const std::string& utf8) {
  std::wstring wide = cea::Utf8ToWide(utf8);
  for (std::size_t i = 0; i < wide.size(); ++i) {
    if (wide[i] == L'/') wide[i] = L'\\';
  }
  return wide;
}

bool FileExists(const std::wstring& path) {
  return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Every child created by the launcher (front end, PowerShell runtime install,
// helpers and their descendants) goes into one job with KILL_ON_JOB_CLOSE.
// The handle closes with the process, so pressing Exit cannot leave a stray
// CEA.exe / legacy.exe / powershell.exe holding the release files open.
HANDLE g_child_job = 0;
cea::DynamicLibrary g_kernel32;
typedef HANDLE(WINAPI* FnCreateJobObjectW)(LPSECURITY_ATTRIBUTES, LPCWSTR);
typedef BOOL(WINAPI* FnSetInformationJobObject)(HANDLE, int, LPVOID, DWORD);
typedef BOOL(WINAPI* FnAssignProcessToJobObject)(HANDLE, HANDLE);

void InitChildJob() {
  if (!g_kernel32.Open("kernel32.dll")) return;
  FnCreateJobObjectW create =
      g_kernel32.ProcAs<FnCreateJobObjectW>("CreateJobObjectW");
  FnSetInformationJobObject set_info =
      g_kernel32.ProcAs<FnSetInformationJobObject>("SetInformationJobObject");
  if (!create || !set_info) return;
  // Named so a front end can clear KILL_ON_JOB_CLOSE before an in-app
  // elevation handoff; AppInfo may attribute the elevated replacement to the
  // requesting (job-bound) parent, which would otherwise kill it on exit.
  g_child_job = create(0, L"Local\\CEA_ChildJob");
  const bool existing = g_child_job && ::GetLastError() == ERROR_ALREADY_EXISTS;
  if (existing) {
    cea::DiagLogf("JOB", "joined existing launcher job (limits untouched)");
    return;  // Never re-arm KILL_ON_JOB_CLOSE after an elevation handoff.
  }
  if (!g_child_job) g_child_job = create(0, 0);
  if (!g_child_job) return;
  // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000,
  // JOB_OBJECTLIMIT (JobObjectExtendedLimitInformation = 9).
  struct BasicLimit {
    unsigned long long per_process;
    unsigned long long per_job;
    unsigned long flags;
    std::size_t min_ws;
    std::size_t max_ws;
    unsigned long active_limit;
    std::size_t affinity;
    unsigned long priority_class;
    unsigned long scheduling_class;
  };
  struct ExtendedLimit {
    BasicLimit basic;
    unsigned long long io[6];  // IO_COUNTERS
    std::size_t process_memory;
    std::size_t job_memory;
    std::size_t peak_process_memory;
    std::size_t peak_job_memory;
  };
  ExtendedLimit limits;
  ZeroMemory(&limits, sizeof(limits));
  limits.basic.flags = 0x2000;
  if (!set_info(g_child_job, 9, &limits, sizeof(limits))) {
    cea::DiagLogf("JOB", "set limits failed err=%lu",
                  static_cast<unsigned long>(::GetLastError()));
    ::CloseHandle(g_child_job);
    g_child_job = 0;
    return;
  }
  cea::DiagLogf("JOB", "created KILL_ON_JOB_CLOSE job");
}

void AttachChild(HANDLE process) {
  if (!g_child_job || !process) return;
  FnAssignProcessToJobObject assign =
      g_kernel32.ProcAs<FnAssignProcessToJobObject>("AssignProcessToJobObject");
  if (assign) {
    const BOOL ok = assign(g_child_job, process);
    cea::DiagLogf("JOB", "attach ok=%d err=%lu", ok ? 1 : 0,
                  static_cast<unsigned long>(::GetLastError()));
  }
}

void CloseChildJob() {
  if (g_child_job) {
    cea::DiagLogf("JOB", "closing launcher job handle");
    ::CloseHandle(g_child_job);
    g_child_job = 0;
  }
}

// IsWow64Process is XP+; a missing export means a 32-bit OS. Never launch the x64 front ends from WOW64 on a 32-bit OS.
bool Is64BitOs() {
#if defined(_WIN64)
  return true;
#else
  typedef BOOL(WINAPI* FnIsWow64Process)(HANDLE, BOOL*);
  cea::DynamicLibrary kernel32;
  if (!kernel32.Open("kernel32.dll")) return false;
  FnIsWow64Process fn = kernel32.ProcAs<FnIsWow64Process>("IsWow64Process");
  if (!fn) return false;
  BOOL wow64 = FALSE;
  if (!fn(::GetCurrentProcess(), &wow64)) return false;
  return wow64 != FALSE;
#endif
}

bool HasFlag(int argc, char** argv, const std::string& wanted) {
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    const std::string arg(argv[i]);
    if (arg == wanted || arg == "-" + wanted || arg == "/" + wanted.substr(1)) {
      return true;
    }
  }
  return false;
}

// sysnative is the WOW64 alias for native System32, so Add-AppxPackage runs in the 64-bit PowerShell host.
std::wstring PowerShellHost() {
  wchar_t win[MAX_PATH];
  const DWORD length = ::GetWindowsDirectoryW(win, MAX_PATH);
  if (length > 0 && length < MAX_PATH) {
    const std::wstring native =
        std::wstring(win, length) +
        L"\\sysnative\\WindowsPowerShell\\v1.0\\powershell.exe";
    if (FileExists(native)) return native;
  }
  return L"powershell.exe";
}

// Windows App SDK deployment guide for unpackaged apps: the Framework, Main,
// Singleton and DDLM MSIX packages are deployed per user with Add-AppxPackage,
// and on Win10 the Main/Singleton/DDLM packages additionally need machine-wide
// provisioning (the official installer reports both deployment and
// provisioning results). Sideloading must be enabled on Win10 <= 1909.
std::wstring RuntimeInstallParameters(const std::wstring& runtime_dir,
                                      bool elevated) {
  const std::wstring msix_dir = runtime_dir + L"\\win10-x64";
  std::wstring script =
      L"$log = Join-Path $env:TEMP 'CEA_runtime_install.log'; "
      L"function W($m) { $m | Out-File -Append -Encoding utf8 $log }; "
      L"try { "
      L"W ('--- ' + (Get-Date) + ' elevated=' + '" +
      std::wstring(elevated ? L"1" : L"0") + L"' + ' user=' + "
      L"[Security.Principal.WindowsIdentity]::GetCurrent().Name); "
      L"$unlock = 'HKLM:\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
      L"AppModelUnlock'; "
      L"try { if (-not (Test-Path $unlock)) { "
      L"New-Item -Path $unlock -Force | Out-Null }; "
      L"New-ItemProperty -Path $unlock -Name AllowAllTrustedApps -Value 1 "
      L"-PropertyType DWord -Force | Out-Null; W 'sideloading: on' } "
      L"catch { W ('sideloading: ' + $Error[0]) }; "
      L"$pkgs = @(Get-ChildItem '";
  script += msix_dir;
  script += L"\\*.msix' | Sort-Object Name); "
            L"W ('packages: ' + $pkgs.Count); "
            L"foreach ($pkg in $pkgs) { "
            L"try { Add-AppxPackage -Path $pkg.FullName -ErrorAction Stop; "
            L"W ('added ' + $pkg.Name) } "
            L"catch { W ('add ' + $pkg.Name + ': ' + $Error[0]) } }; ";
  if (elevated) {
    script +=
        L"foreach ($pkg in $pkgs) { "
        L"try { Add-AppxProvisionedPackage -Online -PackagePath "
        L"$pkg.FullName -SkipLicense -ErrorAction Stop | Out-Null; "
        L"W ('provisioned ' + $pkg.Name) } "
        L"catch { W ('provision ' + $pkg.Name + ': ' + $Error[0]) } }; ";
  }
  script +=
      L"$check = @(Get-AppxPackage -Name 'Microsoft.WindowsAppRuntime.2' "
      L"| Where-Object { $_.Version -ge [version]'2.7.2.0' }); "
      L"W ('verify framework: ' + $check.Count); "
      L"if ($check.Count -eq 0) { exit 1 } "
      L"} catch { W ('error: ' + $Error[0]); exit 1 }";
  return std::wstring(
      L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"") +
      script + L"\"";
}

bool RunRuntimeInstall(const std::wstring& runtime_dir, bool elevated) {
  if (!FileExists(runtime_dir + L"\\win10-x64\\Microsoft.WindowsAppRuntime.2.msix"))
    return false;
  SHELLEXECUTEINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.cbSize = sizeof(info);
  info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  if (elevated) info.lpVerb = L"runas";
  // Both strings must outlive ShellExecuteExW: c_str() of a temporary wstring
  // leaves lpFile dangling and the shell reports a garbled file name.
  const std::wstring host = PowerShellHost();
  const std::wstring params = RuntimeInstallParameters(runtime_dir, elevated);
  info.lpFile = host.c_str();
  info.lpParameters = params.c_str();
  info.nShow = SW_HIDE;
  if (!::ShellExecuteExW(&info) || !info.hProcess) return false;
  AttachChild(info.hProcess);
  ::WaitForSingleObject(info.hProcess, 180000);
  DWORD code = 1;
  ::GetExitCodeProcess(info.hProcess, &code);
  ::CloseHandle(info.hProcess);
  return code == 0;
}

bool InstallRuntime(const std::wstring& runtime_dir) {
  // Silent per-user deployment first; only a real failure asks for elevation
  // so an already-installed runtime never triggers a UAC prompt. The script
  // verifies the framework package before reporting success.
  if (RunRuntimeInstall(runtime_dir, false)) return true;
  return RunRuntimeInstall(runtime_dir, true);
}

void LaunchLog(const std::string& text) {
  cea::DiagLogf("LAUNCHER", "%s", text.c_str());
  wchar_t temp[MAX_PATH] = {0};
  const DWORD length = ::GetTempPathW(MAX_PATH, temp);
  if (length == 0 || length >= MAX_PATH) return;
  const std::wstring path = std::wstring(temp, length) + L"CEA_launch.log";
  HANDLE file = ::CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
                              0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return;
  const std::string line = text + "\r\n";
  DWORD written = 0;
  ::WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, 0);
  ::CloseHandle(file);
}

struct ModernWindowSearch {
  DWORD pid;
  HWND found;
};

// CALLBACK (stdcall) is required for the x86 launcher; lambdas are cdecl.
BOOL CALLBACK FindModernWindow(HWND hwnd, LPARAM data) {
  ModernWindowSearch* search = reinterpret_cast<ModernWindowSearch*>(data);
  wchar_t cls[64] = {0};
  ::GetClassNameW(hwnd, cls, 64);
  if (::lstrcmpW(cls, L"WinUIDesktopWin32WindowClass") != 0) return TRUE;
  DWORD owner = 0;
  ::GetWindowThreadProcessId(hwnd, &owner);
  if (owner != search->pid) return TRUE;
  search->found = hwnd;
  return FALSE;
}

// A hidden-to-tray Modern window is still a running UI. A second CEA.exe must
// restore it instead of treating the new process's clean exit as a bootstrap
// failure and reinstalling the App Runtime MSIX packages.
BOOL CALLBACK FindAnyModernWindow(HWND hwnd, LPARAM data) {
  wchar_t cls[64] = {0};
  ::GetClassNameW(hwnd, cls, 64);
  if (::lstrcmpW(cls, L"WinUIDesktopWin32WindowClass") != 0) return TRUE;
  // WinUI 3 is a shared class; only a CEA-titled window is our instance.
  wchar_t title[128] = {0};
  ::GetWindowTextW(hwnd, title, 128);
  if (::lstrcmpW(title, L"Crazy Error Asseter") != 0) return TRUE;
  *reinterpret_cast<HWND*>(data) = hwnd;
  return FALSE;
}

HWND AnyModernWindow() {
  HWND found = 0;
  ::EnumWindows(&FindAnyModernWindow, reinterpret_cast<LPARAM>(&found));
  return found;
}

bool ModernWindowVisible(DWORD pid) {
  ModernWindowSearch search = {pid, 0};
  ::EnumWindows(&FindModernWindow, reinterpret_cast<LPARAM>(&search));
  return search.found != 0;
}

// A start without a main window is a silent bootstrap failure (missing App
// Runtime), not a running UI. Scope the probe to this PID so an older Modern
// window can never be mistaken for the new process. `windowed` tells the caller
// whether the runtime ever worked: once a Modern window has appeared, a later
// exit is a normal quit and must never trigger a runtime install or fallback.
struct ModernLaunchResult {
  int code;
  bool windowed;
};

ModernLaunchResult LaunchModernWindowed(const std::wstring& exe, int probe_ms) {
  ModernLaunchResult result = {-1, false};
  std::wstring cmd = L"\"" + exe + L"\"";
  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  if (!::CreateProcessW(exe.c_str(), &writable[0], 0, 0, FALSE, 0, 0, 0,
                        &si, &pi)) {
    LaunchLog("CreateProcessW failed for " + cea::WideToUtf8(exe));
    return result;
  }
  AttachChild(pi.hProcess);
  ::CloseHandle(pi.hThread);
  DWORD code = 0;
  for (int i = 0; i < probe_ms / 100; ++i) {
    if (::WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) break;
    if (ModernWindowVisible(pi.dwProcessId)) { result.windowed = true; break; }
  }
  if (result.windowed) {
    LaunchLog("modern window appeared, pid=" +
              std::to_string(static_cast<unsigned long>(pi.dwProcessId)));
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    ::GetExitCodeProcess(pi.hProcess, &code);
    ::CloseHandle(pi.hProcess);
    result.code = static_cast<int>(code);
    return result;
  }
  if (::WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
    ::GetExitCodeProcess(pi.hProcess, &code);
    LaunchLog("modern exited without a window, code=" +
              std::to_string(static_cast<unsigned long>(code)));
    result.code = static_cast<int>(code);
  } else {
    ::TerminateProcess(pi.hProcess, 1);
    LaunchLog("modern produced no window within " + std::to_string(probe_ms) +
              "ms; terminated");
  }
  ::CloseHandle(pi.hProcess);
  return result;
}

// Start the front end first. Only a real bootstrap failure installs the App
// Runtime MSIX (which needs elevation); a clean exit caused by single-instance
// activation, an installed runtime and a hidden-to-tray window never warn.
int LaunchModernResilient(const std::wstring& exe,
                           const std::wstring& runtime_dir,
                           const std::wstring& legacy_exe) {
  if (AnyModernWindow()) {
    cea::ActivateExistingInstance(L"Modern");
    return 0;
  }
  LaunchLog("launch modern: " + cea::WideToUtf8(exe));
  const ModernLaunchResult first = LaunchModernWindowed(exe, 15000);
  // The runtime demonstrably worked: a later exit is the user quitting (or a
  // tray shutdown), never a reason to install MSIX or open the Win32 front end.
  if (first.windowed) return 0;
  bool installed = true;
  if (first.code == 0) {
    // WinUI single-instance handoff exits 0 without creating a window. The
    // Windows App SDK bootstrapper reports an HRESULT on real failures.
    LaunchLog("modern exited cleanly without a window; no runtime install");
    if (AnyModernWindow()) {
      cea::ActivateExistingInstance(L"Modern");
      return 0;
    }
  } else {
    installed = InstallRuntime(runtime_dir);
    if (installed) {
      const ModernLaunchResult retry = LaunchModernWindowed(exe, 20000);
      if (retry.windowed) return 0;
      if (AnyModernWindow()) {
        cea::ActivateExistingInstance(L"Modern");
        return 0;
      }
    }
  }
  LaunchLog("modern unavailable; falling back to " + cea::WideToUtf8(legacy_exe));
  if (!installed) {
    const std::wstring message =
        L"The Windows App Runtime could not be installed, so the modern "
        L"interface cannot start.\n\nCheck %TEMP%\\CEA_runtime_install.log "
        L"and %TEMP%\\CEA_launch.log, or run runtime\\install-runtime.cmd "
        L"as administrator.\n\nStarting the Win32 interface instead.";
    ::MessageBoxW(0, message.c_str(), L"Crazy Error Asseter",
                   MB_ICONWARNING | MB_OK);
  }
  if (!legacy_exe.empty() && FileExists(legacy_exe))
    return LaunchFrontEnd(legacy_exe);
  return 0;
}

int LaunchFrontEnd(const std::wstring& exe) {
  std::wstring cmd = L"\"" + exe + L"\"";
  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  if (!::CreateProcessW(exe.c_str(), &writable[0], 0, 0, FALSE, 0, 0, 0,
                        &si, &pi)) return -1;
  AttachChild(pi.hProcess);
  ::WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 0;
  ::GetExitCodeProcess(pi.hProcess, &code);
  ::CloseHandle(pi.hThread);
  ::CloseHandle(pi.hProcess);
  return static_cast<int>(code);
}

int RunWin32(const cea::AppPaths& paths, const cea::OsVersion& version,
             int argc, char** argv) {
  cea::WaitForPredecessor();
  cea::caps::RuntimeLine line = cea::caps::SuggestLine(version);
#if defined(CEA_RELIVE_DIRECT)
  line = cea::caps::RuntimeLine::kRelive;
#elif defined(CEA_WIN32_DIRECT)
  line = cea::caps::RuntimeLine::kWin32;
#else
  if (HasFlag(argc, argv, "-relive")) line = cea::caps::RuntimeLine::kRelive;
  else if (HasFlag(argc, argv, "-win32")) line = cea::caps::RuntimeLine::kWin32;
#endif
  // One mutex and one window class per product line, so the lines can run side by side.
  const wchar_t* line_id =
      line == cea::caps::RuntimeLine::kRelive ? L"Relive" : L"Win32";
  bool owned = cea::AcquireSingleInstance(line_id);
  if (!owned) {
    // An elevated replacement waits for the mutex while the old instance exits.
    const wchar_t* cmd = ::GetCommandLineW();
    if (cmd && ::wcsstr(cmd, L"--cea-elevated-restart=1"))
      owned = cea::WaitForSingleInstance(line_id, 5000);
    if (!owned) {
      cea::ActivateExistingInstance(line_id);
      return 0;
    }
  }
  if (!cea::WaitForPeerWindow(line_id, 6000)) {
    cea::DiagLogf("INSTANCE", "existing window still alive line=%ls", line_id);
    cea::ActivateExistingInstance(line_id);
    cea::ReleaseSingleInstance();
    return 0;
  }
  std::string diag;
  if (line != cea::caps::RuntimeLine::kRelive) {
    cea::win32::Win32App app;
    const cea::Status boot = app.Bootstrap(paths.locale_root, paths.config_path,
                                           version, argc, argv, &diag);
    if (!boot.ok) {
      ::OutputDebugStringW(cea::Utf8ToWide(boot.detail).c_str());
      return 1;
    }
    return app.Run();
  }
  cea::relive::ReliveApp app;
  const cea::Status boot = app.Bootstrap(paths.locale_root, paths.config_path,
                                         version, argc, argv, &diag);
  if (!boot.ok) {
    ::OutputDebugStringW(cea::Utf8ToWide(boot.detail).c_str());
    return 1;
  }
  return app.Run();
}

}

int main(int argc, char** argv) {
  cea::InstallCrashHandler();
  // One-shot helper flags are handled before any job or path setup: these
  // processes never own children and must not re-arm KILL_ON_JOB_CLOSE.
  // A generated UAC sample is a copy of this launcher. The loader has already
  // shown the consent prompt; starting another front end only causes crashes.
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    const std::string arg(argv[i]);
    if (arg.find("--cea-uac-sample") == 0) {
      CloseChildJob();
      return 0;
    }
    // Medium-integrity consent helper: an elevated CEA starts this launcher with
    // the shell's token, then ShellExecuteEx("runas") from here. Only the Shell
    // API goes through AppInfo and shows the consent UI; CreateProcess on a
    // requireAdministrator manifest returns ERROR_ELEVATION_REQUIRED (740).
    const char kConsent[] = "--cea-uac-consent=";
    const std::size_t prefix = sizeof(kConsent) - 1;
    if (arg.compare(0, prefix, kConsent) == 0) {
      const std::wstring target = cea::Utf8ToWide(arg.substr(prefix));
      SHELLEXECUTEINFOW info;
      ZeroMemory(&info, sizeof(info));
      info.cbSize = sizeof(info);
      info.fMask = SEE_MASK_NOASYNC;
      info.lpVerb = L"runas";
      info.lpFile = target.c_str();
      info.lpParameters = L"--cea-uac-sample=1";
      info.nShow = SW_SHOWNORMAL;
      const bool ok = ::ShellExecuteExW(&info) != FALSE;
      cea::DiagLogf("CONSENT", "runas ok=%d err=%lu target=%s", ok ? 1 : 0,
                    static_cast<unsigned long>(::GetLastError()),
                    cea::WideToUtf8(target).c_str());
      return ok ? 0 : 1;
    }
  }
  InitChildJob();
  std::string diag;
  const cea::AppPaths paths = cea::ResolveAppPaths(&diag);
  const cea::OsVersion version = ReadOsVersion();
  cea::DiagLogf("LAUNCHER", "start os=%u.%u.%u exe_dir=%s argc=%d",
                version.major, version.minor, version.build,
                paths.exe_dir.c_str(), argc);

#if !defined(CEA_RELIVE_DIRECT) && !defined(CEA_WIN32_DIRECT)
  const bool forced_in_process =
      HasFlag(argc, argv, "-win32") || HasFlag(argc, argv, "-relive");
  if (!forced_in_process) {
    const std::wstring exe_dir = WidePath(paths.exe_dir);
    const bool is64 = Is64BitOs();
    const bool relive_os = cea::caps::IsReliveOs(version);
    // WinUI 3 is x64-only. A 32-bit system (or a Win10 modern failure) falls
    // back to the matching Legacy front end instead of the in-process window.
    const std::wstring legacy_exe = exe_dir + L"\\core\\legacy\\" +
        (is64 ? L"legacy.exe" : L"legacy_x86.exe");
    if (is64 && cea::caps::IsModernOs(version)) {
      const std::wstring exe = exe_dir + L"\\core\\modern\\modern.exe";
      if (FileExists(exe)) {
        LaunchModernResilient(exe, exe_dir + L"\\runtime", legacy_exe);
        CloseChildJob();
        return 0;
      }
    }
    if (!relive_os && FileExists(legacy_exe)) {
      LaunchFrontEnd(legacy_exe);
      CloseChildJob();
      return 0;
    }
    if (relive_os) {
      const std::wstring exe = exe_dir + L"\\core\\relive.exe";
      if (FileExists(exe)) {
        LaunchFrontEnd(exe);
        CloseChildJob();
        return 0;
      }
    }
  }
#endif
  return RunWin32(paths, version, argc, argv);
}
