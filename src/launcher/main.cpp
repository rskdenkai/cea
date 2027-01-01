/*
 CEA.exe is the x86 universal entry point (Win2000~11).
 Win10 1809+ x64 -> Modern; Vista~8.1 x64 -> native Win32; Vista~8.1 x86 -> in-process Win32; Win2000~XP -> Relive.
 -win32 / -relive force the in-process front ends for testing.
*/

#include "../core/app_paths.h"
#include "../core/config.h"
#include "../core/diag_log.h"
#include "../core/locale.h"
#include "../core/single_instance.h"
#include "../core/dynamic_library.h"
#include "../core/os_version.h"
#include "../core/ui_keys.h"
#include "../core/win_text.h"
#include "../relive/app.h"
#include "../win32/app.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <urlmon.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

int LaunchFrontEnd(const std::wstring& exe);
void LaunchLog(const std::string& text);
bool RunHiddenProcess(const std::wstring& exe, const std::wstring& params,
                      DWORD timeout_ms, bool* exited, DWORD* exit_code);
std::wstring RuntimePackageChecks();
std::wstring TempFilePath(const wchar_t* name);

const wchar_t kProgressClass[] = L"CEA_RuntimeProgress_W";
const UINT kMsgInstallDone = WM_APP + 11;
const UINT kMsgInstallProgress = WM_APP + 12;
enum { kProgressDownload = 0, kProgressInstall = 1 };

// Worker -> UI thread progress update; -1 means an indeterminate bar.
void PostProgress(HWND window, int phase, int percent) {
  if (window) {
    ::PostMessageW(window, kMsgInstallProgress, static_cast<WPARAM>(phase),
                  static_cast<LPARAM>(percent));
  }
}

enum RuntimeErrorKind {
  kRuntimeErrorNone = 0,
  kRuntimeErrorNetwork,
  kRuntimeErrorServer,
  kRuntimeErrorDisk,
  kRuntimeErrorCanceled,
  kRuntimeErrorInstall,
  kRuntimeErrorVerify,
  kRuntimeErrorStart,
  kRuntimeErrorUnknown
};

struct RuntimeError {
  RuntimeErrorKind kind;
  unsigned long code;
  std::string detail;
  RuntimeError() : kind(kRuntimeErrorNone), code(0) {}
};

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

/*
 Every child created by the launcher (front end, PowerShell runtime install,
 helpers and their descendants) goes into one job with KILL_ON_JOB_CLOSE.
 The handle closes with the process, so pressing Exit cannot leave a stray
 CEA.exe / legacy.exe / powershell.exe holding the release files open.
*/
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
  /*
   Named so a front end can clear KILL_ON_JOB_CLOSE before an in-app
   elevation handoff; AppInfo may attribute the elevated replacement to the
   requesting (job-bound) parent, which would otherwise kill it on exit.
  */
  g_child_job = create(0, L"Local\\CEA_ChildJob");
  const bool existing = g_child_job && ::GetLastError() == ERROR_ALREADY_EXISTS;
  if (existing) {
    cea::DiagLogf("JOB", "joined existing launcher job (limits untouched)");
    return;
  }
  if (!g_child_job) g_child_job = create(0, 0);
  if (!g_child_job) return;
  /*
   JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000,
   JOB_OBJECTLIMIT (JobObjectExtendedLimitInformation = 9).
  */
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
    unsigned long long io[6];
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

/*
 Windows App SDK deployment guide for unpackaged apps: the Framework, Main,
 Singleton and DDLM MSIX packages are deployed per user with Add-AppxPackage.
 Sideloading must be enabled on Win10 <= 1909. The launcher never elevates
 here: a per-user deployment needs no UAC prompt and no console window.
*/
std::wstring RuntimeInstallParameters(const std::wstring& runtime_dir) {
  const std::wstring msix_dir = runtime_dir + L"\\win10-x64";
  std::wstring script =
      L"$log = Join-Path $env:TEMP 'CEA_runtime_install.log'; "
      L"$progress = Join-Path $env:TEMP 'CEA_runtime_progress.txt'; "
      L"function W($m) { $m | Out-File -Append -Encoding utf8 $log }; "
      L"try { "
      L"W ('--- ' + (Get-Date) + ' user=' + "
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
            L"$total = $pkgs.Count; $i = 0; "
            L"Set-Content -Path $progress -Value ('0/' + $total); "
            L"foreach ($pkg in $pkgs) { "
            L"try { Add-AppxPackage -Path $pkg.FullName -ErrorAction Stop; "
            L"W ('added ' + $pkg.Name) } "
            L"catch { W ('add ' + $pkg.Name + ': ' + $Error[0]) }; "
            L"$i++; Set-Content -Path $progress -Value "
            L"($i.ToString() + '/' + $total.ToString()) }; ";
  script += RuntimePackageChecks();
  script +=
      L"W ('verify framework=' + $fw.Count + ' main=' + $mn.Count + "
      L"' singleton=' + $sg.Count + ' ddlm=' + $dl.Count); "
      L"if ($fw.Count -eq 0 -or $mn.Count -eq 0 -or $sg.Count -eq 0 "
      L"-or $dl.Count -eq 0) { exit 1 } "
      L"} catch { W ('error: ' + $Error[0]); exit 1 }";
  return std::wstring(
      L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"") +
      script + L"\"";
}

/*
 An installer can exit 0 while the deployment silently failed (a package
 already in use, an all-users provisioning denial, a partially registered
 framework). Only the four packages the 2.7.2 bootstrapper actually needs
 decide success; the progress bar must never reach 100% on a false positive.
*/
std::wstring RuntimePackageChecks() {
  return L"$fw = @(Get-AppxPackage -Name 'Microsoft.WindowsAppRuntime.2' "
         L"| Where-Object { $_.Version -ge [version]'2.7.2.0' -and "
         L"$_.Architecture -eq 'X64' }); "
         L"$mn = @(Get-AppxPackage -Name "
         L"'MicrosoftCorporationII.WinAppRuntime.Main.2' | Where-Object "
         L"{ $_.Version -ge [version]'2.7.2.0' }); "
         L"$sg = @(Get-AppxPackage -Name "
         L"'MicrosoftCorporationII.WinAppRuntime.Singleton' | Where-Object "
         L"{ $_.Version -ge [version]'8002.7.2.0' }); "
         L"$dl = @(Get-AppxPackage -Name "
         L"'Microsoft.WinAppRuntime.DDLM.2.7.2.0-x6'); ";
}

std::wstring RuntimeVerifyParameters() {
  std::wstring script =
      L"$log = Join-Path $env:TEMP 'CEA_runtime_install.log'; "
      L"function W($m) { $m | Out-File -Append -Encoding utf8 $log }; "
      L"try { ";
  script += RuntimePackageChecks();
  script +=
      L"W ('--- verify framework=' + $fw.Count + ' main=' + $mn.Count + "
      L"' singleton=' + $sg.Count + ' ddlm=' + $dl.Count); "
      L"if ($fw.Count -eq 0 -or $mn.Count -eq 0 -or $sg.Count -eq 0 "
      L"-or $dl.Count -eq 0) { exit 1 } "
      L"} catch { W ('verify error: ' + $Error[0]); exit 1 }";
  return std::wstring(
      L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"") +
      script + L"\"";
}

/* Keep the last "verify framework=... " line so the error names the missing
   component instead of only saying that the packages were not found. */
std::string LastVerifySummary() {
  HANDLE file = ::CreateFileW(TempFilePath(L"CEA_runtime_install.log").c_str(),
                              GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return std::string();
  const DWORD size = ::GetFileSize(file, 0);
  const DWORD offset = size > 8192 ? size - 8192 : 0;
  std::vector<char> buffer(8193, 0);
  if (offset) ::SetFilePointer(file, offset, 0, FILE_BEGIN);
  DWORD read = 0;
  ::ReadFile(file, &buffer[0], 8192, &read, 0);
  ::CloseHandle(file);
  buffer[read] = 0;
  std::string tail(buffer.data(), read);
  std::string last;
  std::size_t start = 0;
  while (start < tail.size()) {
    const std::size_t end = tail.find('\n', start);
    std::string line = tail.substr(start, end == std::string::npos
                                            ? std::string::npos : end - start);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
      line.pop_back();
    if (line.find("verify framework=") != std::string::npos) {
      if (line.size() > 100) line.resize(100);
      last = line;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return last;
}

bool VerifyRuntimeInstalled(RuntimeError* error) {
  bool exited = false;
  DWORD code = 1;
  const bool ok = RunHiddenProcess(PowerShellHost(), RuntimeVerifyParameters(),
                                   60000, &exited, &code);
  LaunchLog("runtime package verification ok=" + std::to_string(ok ? 1 : 0) +
            " code=" + std::to_string(static_cast<unsigned long>(code)));
  if (ok) return true;
  error->kind = kRuntimeErrorVerify;
  error->code = code;
  error->detail = LastVerifySummary();
  return false;
}

/*
 CREATE_NO_WINDOW + STARTF_USESHOWWINDOW/SW_HIDE keeps PowerShell (and the
 runtime installer) completely invisible: no cmd window, no flash, no UAC.
*/
bool RunHiddenProcess(const std::wstring& exe, const std::wstring& params,
                      DWORD timeout_ms, bool* exited, DWORD* exit_code = 0) {
  *exited = false;
  if (exit_code) *exit_code = 1;
  std::wstring cmd = L"\"" + exe + L"\"";
  if (!params.empty()) cmd += L" " + params;
  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  if (!::CreateProcessW(exe.c_str(), &writable[0], 0, 0, FALSE,
                        CREATE_NO_WINDOW, 0, 0, &si, &pi)) return false;
  AttachChild(pi.hProcess);
  ::CloseHandle(pi.hThread);
  const DWORD wait = ::WaitForSingleObject(pi.hProcess, timeout_ms);
  DWORD code = 1;
  if (wait == WAIT_OBJECT_0) {
    ::GetExitCodeProcess(pi.hProcess, &code);
    *exited = true;
    if (exit_code) *exit_code = code;
  } else {
    ::TerminateProcess(pi.hProcess, 1);
  }
  ::CloseHandle(pi.hProcess);
  /*
   0x80070005 means provisioning for all users was denied; the installer
   still deploys for the current user, so let the Modern relaunch decide.
  */
  return *exited && (code == 0 || code == 0x80070005);
}

std::wstring TempFilePath(const wchar_t* name) {
  wchar_t temp[MAX_PATH] = {0};
  const DWORD length = ::GetTempPathW(MAX_PATH, temp);
  if (length == 0 || length >= MAX_PATH) return std::wstring(name);
  return std::wstring(temp, length) + name;
}

const wchar_t kInstallProgressFile[] = L"CEA_runtime_progress.txt";

/*
 The bundled MSIX script writes "done/total" after every Add-AppxPackage.
 The UI thread polls this small file so the install bar shows real steps.
*/
int ReadInstallProgress() {
  const std::wstring path = TempFilePath(kInstallProgressFile);
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return -1;
  char buffer[64] = {0};
  DWORD read = 0;
  ::ReadFile(file, buffer, sizeof(buffer) - 1, &read, 0);
  ::CloseHandle(file);
  int done = 0, total = 0;
  if (std::sscanf(buffer, "%d/%d", &done, &total) != 2 || total <= 0) return -1;
  if (done < 0) done = 0;
  if (done > total) done = total;
  return done * 100 / total;
}

RuntimeErrorKind ClassifyDownloadError(unsigned long hr) {
  switch (hr) {
    case 0x800C0004:  // INET_E_CANNOT_CONNECT
    case 0x800C0008:  // INET_E_DOWNLOAD_FAILURE
    case 0x800C000B:  // INET_E_CONNECTION_TIMEOUT
    case 0x800C000C:  // INET_E_DATA_NOT_AVAILABLE
    case 0x80072EE7:  // name not resolved
    case 0x80072EFD:  // cannot connect
    case 0x80072EE2:  // timeout
      return kRuntimeErrorNetwork;
    case 0x800C0005:  // INET_E_RESOURCE_NOT_FOUND
    case 0x80072F76:  // invalid server response
      return kRuntimeErrorServer;
    case 0x80004004:  // E_ABORT
      return kRuntimeErrorCanceled;
    case 0x80070005:  // E_ACCESSDENIED
    case 0x80070070:  // disk full
    case 0x80030070:  // STG_E_MEDIUMFULL
      return kRuntimeErrorDisk;
    default:
      return kRuntimeErrorUnknown;
  }
}

/*
 URLDownloadToFileW reports real byte counts through IBindStatusCallback.
 The object lives on the worker thread's stack for the duration of the call,
 so reference counting is intentionally a no-op. QueryInterface must reject
 unknown IIDs: urlmon probes for other interfaces, and returning this pointer
 for all of them makes it call through the wrong vtable.
*/
const GUID kIidUnknown = {0x00000000, 0x0000, 0x0000,
    {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
const GUID kIidBindStatusCallback = {0x79EAC9C1, 0xBAF9, 0x11CE,
    {0x8C, 0x82, 0x00, 0xAA, 0x00, 0x4B, 0xA9, 0x0B}};

class DownloadProgressCallback : public IBindStatusCallback {
 public:
  DownloadProgressCallback(HWND window, unsigned long* result)
      : window_(window), result_(result) {}
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
    if (riid == kIidUnknown || riid == kIidBindStatusCallback) {
      *ppv = static_cast<IBindStatusCallback*>(this);
      return S_OK;
    }
    *ppv = 0;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() { return 1; }
  STDMETHODIMP_(ULONG) Release() { return 1; }
  STDMETHODIMP OnStartBinding(DWORD, IBinding*) { return S_OK; }
  STDMETHODIMP GetPriority(LONG*) { return E_NOTIMPL; }
  STDMETHODIMP OnLowResource(DWORD) { return S_OK; }
  STDMETHODIMP OnProgress(ULONG done, ULONG total, ULONG, LPCWSTR) {
    if (total > 0) {
      const int percent = static_cast<int>(
          (static_cast<unsigned long long>(done) * 100) / total);
      PostProgress(window_, kProgressDownload, percent > 100 ? 100 : percent);
    }
    return S_OK;
  }
  STDMETHODIMP OnStopBinding(HRESULT hr, LPCWSTR) {
    if (result_) *result_ = static_cast<unsigned long>(hr);
    return S_OK;
  }
  STDMETHODIMP GetBindInfo(DWORD*, BINDINFO*) { return E_NOTIMPL; }
  STDMETHODIMP OnDataAvailable(DWORD, DWORD, FORMATETC*, STGMEDIUM*) {
    return E_NOTIMPL;
  }
  STDMETHODIMP OnObjectAvailable(REFIID, IUnknown*) { return E_NOTIMPL; }
 private:
  HWND window_;
  unsigned long* result_;
};

/*
 Official Microsoft download for Windows App SDK 2.7.2 (the version the
 bundled MSIX packages and the bootstrapper come from). URLDownloadToFileW
 lives in urlmon.dll since IE5, so even the Win2000 launcher can resolve it.
*/
const wchar_t kOfficialRuntimeInstallerUrl[] =
    L"https://aka.ms/windowsappsdk/2.7/2.7.2/windowsappruntimeinstall-x64.exe";

bool DownloadOfficialInstaller(std::wstring* path, HWND window,
                                RuntimeError* error) {
  cea::DynamicLibrary urlmon;
  typedef HRESULT(WINAPI* FnURLDownloadToFileW)(void*, const wchar_t*,
      const wchar_t*, DWORD, IBindStatusCallback*);
  if (!urlmon.Open("urlmon.dll")) {
    error->kind = kRuntimeErrorUnknown;
    error->code = 0x8007007E;
    return false;
  }
  FnURLDownloadToFileW fn = urlmon.ProcAs<FnURLDownloadToFileW>(
      "URLDownloadToFileW");
  if (!fn) {
    error->kind = kRuntimeErrorUnknown;
    error->code = 0x8007007F;
    return false;
  }
  *path = TempFilePath(L"CEA_windowsappruntimeinstall-x64.exe");
  ::DeleteFileW(path->c_str());
  PostProgress(window, kProgressDownload, -1);
  unsigned long stopped = 0;
  DownloadProgressCallback callback(window, &stopped);
  const HRESULT hr =
      fn(0, kOfficialRuntimeInstallerUrl, path->c_str(), 0, &callback);
  LaunchLog("runtime installer download hr=" +
            std::to_string(static_cast<unsigned long>(hr)));
  if (hr == 0 && FileExists(*path)) {
    PostProgress(window, kProgressDownload, 100);
    return true;
  }
  error->code = stopped ? stopped : static_cast<unsigned long>(hr);
  error->kind = ClassifyDownloadError(error->code);
  if (error->kind == kRuntimeErrorNone) error->kind = kRuntimeErrorUnknown;
  return false;
}

bool RunRuntimeInstall(const std::wstring& runtime_dir, HWND window,
                       RuntimeError* error) {
  if (!FileExists(runtime_dir + L"\\win10-x64\\Microsoft.WindowsAppRuntime.2.msix"))
    return false;
  PostProgress(window, kProgressDownload, 100);  // bundled: nothing to fetch
  ::DeleteFileW(TempFilePath(kInstallProgressFile).c_str());
  PostProgress(window, kProgressInstall, -1);
  bool exited = false;
  DWORD code = 0;
  const bool ok = RunHiddenProcess(PowerShellHost(),
      RuntimeInstallParameters(runtime_dir), 180000, &exited, &code);
  if (!ok) {
    error->kind = kRuntimeErrorInstall;
    error->code = code;
    return false;
  }
  PostProgress(window, kProgressInstall, 95);
  if (!VerifyRuntimeInstalled(error)) return false;
  PostProgress(window, kProgressInstall, 100);
  error->kind = kRuntimeErrorNone;
  error->code = 0;
  return true;
}

/*
 Bundled runtime folder wins; a "lite" bundle without runtime/ downloads
 Microsoft's silent installer and installs it automatically.
*/
bool InstallRuntimeFiles(const std::wstring& runtime_dir, HWND window,
                         RuntimeError* error) {
  ::DeleteFileW(TempFilePath(kInstallProgressFile).c_str());
  const bool bundled = FileExists(
      runtime_dir + L"\\win10-x64\\Microsoft.WindowsAppRuntime.2.msix");
  if (bundled) {
    LaunchLog("install runtime from bundled MSIX");
    if (RunRuntimeInstall(runtime_dir, window, error)) {
      error->kind = kRuntimeErrorNone;
      error->code = 0;
      return true;
    }
    LaunchLog("bundled MSIX install failed; trying official installer");
  }
  std::wstring installer;
  if (!DownloadOfficialInstaller(&installer, window, error)) {
    LaunchLog("official runtime installer download failed");
    return false;
  }
  PostProgress(window, kProgressInstall, -1);
  bool exited = false;
  DWORD code = 0;
  LaunchLog("install runtime with --quiet");
  const bool ok = RunHiddenProcess(installer, L"--quiet", 600000,
                                   &exited, &code);
  if (!ok) {
    error->kind = kRuntimeErrorInstall;
    error->code = code;
    return false;
  }
  PostProgress(window, kProgressInstall, 95);
  if (!VerifyRuntimeInstalled(error)) return false;
  PostProgress(window, kProgressInstall, 100);
  error->kind = kRuntimeErrorNone;
  error->code = 0;
  return true;
}

// --- progress window -------------------------------------------------------

struct ProgressState {
  std::wstring text;
  std::wstring download_text;
  std::wstring install_text;
  int download_percent;
  int install_percent;
  int tick;
  HFONT font;
  ProgressState()
      : download_percent(-1), install_percent(-1), tick(0), font(0) {}
};
ProgressState* g_progress = nullptr;

/*
 SPI_GETNONCLIENTMETRICS gives the OS message font (Microsoft JhengHei on
 zh-TW, Microsoft YaHei on zh-CN, Yu Gothic UI on ja-JP, Segoe UI on en-US),
 so the progress window follows the system default instead of the DC's stock
 SYSTEM_FONT. Win2000 expects the smaller NONCLIENTMETRICSW layout.
*/
HFONT SystemUIFont() {
  NONCLIENTMETRICSW ncm;
  ZeroMemory(&ncm, sizeof(ncm));
  ncm.cbSize = sizeof(NONCLIENTMETRICSW);
  if (ReadOsVersion().major < 6) ncm.cbSize -= sizeof(int);
  if (!::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0)) {
    LOGFONTW lf;
    ZeroMemory(&lf, sizeof(lf));
    ::GetObjectW(::GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
    return ::CreateFontIndirectW(&lf);
  }
  return ::CreateFontIndirectW(&ncm.lfMessageFont);
}

void DrawBar(HDC dc, const RECT& bar, int percent, int tick) {
  ::FillRect(dc, &bar, ::GetSysColorBrush(COLOR_BTNFACE));
  RECT chunk = bar;
  if (percent >= 0) {
    const int clamped = percent > 100 ? 100 : percent;
    chunk.right = bar.left + (bar.right - bar.left) * clamped / 100;
  } else {
    const int span = bar.right - bar.left - 40;
    chunk.left = bar.left + tick * (span > 0 ? span : 0) / 120;
    chunk.right = chunk.left + 40;
  }
  if (chunk.right <= chunk.left) return;
  HBRUSH accent = ::CreateSolidBrush(::GetSysColor(COLOR_HIGHLIGHT));
  ::FillRect(dc, &chunk, accent);
  ::DeleteObject(accent);
}

void DrawProgressRow(HDC dc, int width, const std::wstring& label,
                     int percent, int y, int tick) {
  RECT name = {24, y, width - 24, y + 20};
  ::DrawTextW(dc, label.c_str(), -1, &name,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  if (percent >= 0) {
    wchar_t value[16];
    ::wsprintfW(value, L"%d%%", percent);
    RECT right = name;
    ::DrawTextW(dc, value, -1, &right,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  }
  RECT bar = {24, y + 22, width - 24, y + 36};
  DrawBar(dc, bar, percent, tick);
}

LRESULT CALLBACK ProgressWndProc(HWND hwnd, UINT message, WPARAM wparam,
                                 LPARAM lparam) {
  if (message == kMsgInstallDone) {
    ::PostQuitMessage(0);
    return 0;
  }
  if (message == WM_CLOSE) return 0;  // cannot dismiss while installing
  if (message == kMsgInstallProgress && g_progress) {
    int* target = wparam == kProgressInstall ? &g_progress->install_percent
                                             : &g_progress->download_percent;
    *target = static_cast<int>(lparam);
    ::InvalidateRect(hwnd, 0, FALSE);
    return 0;
  }
  if (message == WM_TIMER && g_progress) {
    g_progress->tick = (g_progress->tick + 3) % 120;
    // Poll until the packages are verified; 100% is reserved for real success.
    if (g_progress->install_percent < 95) {
      const int step = ReadInstallProgress();
      const int capped = step > 95 ? 95 : step;
      if (capped > g_progress->install_percent)
        g_progress->install_percent = capped;
    }
    ::InvalidateRect(hwnd, 0, FALSE);
    return 0;
  }
  if (message == WM_PAINT && g_progress) {
    PAINTSTRUCT ps;
    HDC dc = ::BeginPaint(hwnd, &ps);
    RECT client;
    ::GetClientRect(hwnd, &client);
    ::FillRect(dc, &client, ::GetSysColorBrush(COLOR_WINDOW));
    ::SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = g_progress->font ? ::SelectObject(dc, g_progress->font) : 0;
    RECT caption = client;
    caption.top = 14;
    caption.bottom = 42;
    ::DrawTextW(dc, g_progress->text.c_str(), -1, &caption,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DrawProgressRow(dc, client.right, g_progress->download_text,
                    g_progress->download_percent, 52, g_progress->tick);
    DrawProgressRow(dc, client.right, g_progress->install_text,
                    g_progress->install_percent, 104, g_progress->tick);
    if (old) ::SelectObject(dc, old);
    ::EndPaint(hwnd, &ps);
    return 0;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

HWND CreateProgressWindow() {
  WNDCLASSW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.lpfnWndProc = ProgressWndProc;
  wc.hInstance = ::GetModuleHandleW(nullptr);
  wc.hCursor = ::LoadCursorW(0, IDC_WAIT);
  wc.hbrBackground = ::GetSysColorBrush(COLOR_WINDOW);
  wc.lpszClassName = kProgressClass;
  if (!::RegisterClassW(&wc) && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    return 0;
  const int w = 460, h = 210;
  RECT work = {0, 0, 0, 0};
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int x = work.left + ((work.right - work.left) - w) / 2;
  const int y = work.top + ((work.bottom - work.top) - h) / 2;
  HWND hwnd = ::CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
      kProgressClass, L"Crazy Error Asseter",
      WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, 0, 0, wc.hInstance, 0);
  if (!hwnd) return 0;
  ::ShowWindow(hwnd, SW_SHOW);
  ::UpdateWindow(hwnd);
  ::SetTimer(hwnd, 1, 40, 0);
  return hwnd;
}

struct InstallJob {
  std::wstring runtime_dir;
  bool result;
  HWND window;
  RuntimeError error;
};

DWORD WINAPI InstallWorker(LPVOID param) {
  InstallJob* job = reinterpret_cast<InstallJob*>(param);
  job->result = InstallRuntimeFiles(job->runtime_dir, job->window,
                                    &job->error);
  ::PostMessageW(job->window, kMsgInstallDone, 0, 0);
  return 0;
}

bool InstallRuntimeWithProgress(const std::wstring& runtime_dir,
                                const std::wstring& caption,
                                const std::wstring& download_text,
                                const std::wstring& install_text,
                                RuntimeError* error) {
  ProgressState state;
  state.text = caption;
  state.download_text = download_text;
  state.install_text = install_text;
  state.font = SystemUIFont();
  g_progress = &state;
  HWND window = CreateProgressWindow();
  if (!window) {
    g_progress = nullptr;
    if (state.font) ::DeleteObject(state.font);
    return InstallRuntimeFiles(runtime_dir, 0, error);
  }
  InstallJob job;
  job.runtime_dir = runtime_dir;
  job.result = false;
  job.window = window;
  HANDLE thread = ::CreateThread(0, 0, InstallWorker, &job, 0, 0);
  if (!thread) {
    job.result = InstallRuntimeFiles(runtime_dir, 0, error);
  } else {
    MSG msg;
    while (::GetMessageW(&msg, 0, 0, 0) > 0) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
    ::CloseHandle(thread);
    *error = job.error;
  }
  ::KillTimer(window, 1);
  ::DestroyWindow(window);
  g_progress = nullptr;
  if (state.font) ::DeleteObject(state.font);
  return job.result;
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

/*
 A hidden-to-tray Modern window is still a running UI. A second CEA.exe must
 restore it instead of treating the new process's clean exit as a bootstrap
 failure and reinstalling the App Runtime MSIX packages.
*/
BOOL CALLBACK FindAnyModernWindow(HWND hwnd, LPARAM data) {
  wchar_t cls[64] = {0};
  ::GetClassNameW(hwnd, cls, 64);
  if (::lstrcmpW(cls, L"WinUIDesktopWin32WindowClass") != 0) return TRUE;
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

/*
 A start without a main window is a silent bootstrap failure (missing App
 Runtime), not a running UI. Scope the probe to this PID so an older Modern
 window can never be mistaken for the new process. `windowed` tells the caller
 whether the runtime ever worked: once a Modern window has appeared, a later
 exit is a normal quit and must never trigger a runtime install or fallback.
*/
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

/*
 The launcher never builds a UI, but its prompts must follow the user's
 language. config.ini sits next to CEA.exe and the locale tables are embedded
 as RCDATA, so no plaintext language files are needed in the release bundle.
*/
std::wstring LocalizedMessage(const std::string& config_path, const char* key,
                              const wchar_t* fallback) {
  cea::AppConfig config;
  std::string error;
  cea::LoadConfig(config_path, &config, &error);
  if (!cea::IsSupportedLanguage(config.language)) config.language = "auto";
  cea::LocaleTable table;
  const std::string name = cea::LocaleFileName(config.language);
  if (!table.LoadFromFile(name, &error) &&
      !table.LoadFromFile("en-US.json", &error)) {
    return fallback;
  }
  const std::string text = table.Get(key);
  return text.empty() ? std::wstring(fallback) : cea::Utf8ToWide(text);
}

/*
 Report a concrete reason (for example a network failure) plus the HRESULT, so
 the user can tell a download problem from a failed silent install.
*/
std::string RuntimeErrorReason(const cea::LocaleTable& table,
                               const RuntimeError& error) {
  const char* key = cea::keys::kMsgRuntimeErrorUnknown;
  const char* fallback = "Unknown error";
  switch (error.kind) {
    case kRuntimeErrorNetwork:
      key = cea::keys::kMsgRuntimeErrorNetwork; fallback = "Network problem"; break;
    case kRuntimeErrorServer:
      key = cea::keys::kMsgRuntimeErrorServer; fallback = "Server error"; break;
    case kRuntimeErrorDisk:
      key = cea::keys::kMsgRuntimeErrorDisk; fallback = "Could not write to disk"; break;
    case kRuntimeErrorCanceled:
      key = cea::keys::kMsgRuntimeErrorCanceled; fallback = "Download canceled"; break;
    case kRuntimeErrorInstall:
      key = cea::keys::kMsgRuntimeErrorInstall; fallback = "Installer did not finish"; break;
    case kRuntimeErrorVerify:
      key = cea::keys::kMsgRuntimeErrorVerify;
      fallback = "Runtime packages not found after installation"; break;
    case kRuntimeErrorStart:
      key = cea::keys::kMsgRuntimeErrorStart;
      fallback = "Modern UI could not start"; break;
    default: break;
  }
  std::string reason = table.Get(key);
  if (reason.empty()) reason = fallback;
  char code[32];
  std::snprintf(code, sizeof(code), " (0x%08lX)", error.code);
  std::string message = reason + code;
  if (!error.detail.empty()) message += "\n" + error.detail;
  return message;
}

std::wstring RuntimeErrorMessage(const std::string& config_path,
                                 const RuntimeError& error) {
  /* A Modern startup crash is not an installation failure; do not reuse the
     "An error occurred during installation" wrapper for it. */
  const bool start_failure = error.kind == kRuntimeErrorStart;
  static const wchar_t kFallback[] =
      L"An error occurred during installation: {0}.\n"
      L"Falling back to Legacy for this launch...";
  static const wchar_t kStartFallback[] =
      L"Modern UI could not start: {0}.\n"
      L"Falling back to Legacy for this launch...";
  cea::AppConfig config;
  std::string cfg_error;
  cea::LoadConfig(config_path, &config, &cfg_error);
  if (!cea::IsSupportedLanguage(config.language)) config.language = "auto";
  cea::LocaleTable table;
  const std::string name = cea::LocaleFileName(config.language);
  const std::string reason =
      (table.LoadFromFile(name, &cfg_error) ||
       table.LoadFromFile("en-US.json", &cfg_error))
          ? RuntimeErrorReason(table, error)
          : std::string("Unknown error");
  const std::wstring wide_reason = cea::Utf8ToWide(reason);
  const char* wrapper = start_failure ? cea::keys::kMsgRuntimeStartError
                                      : cea::keys::kMsgRuntimeInstallError;
  if (!table.Has(wrapper)) {
    std::wstring fallback(start_failure ? kStartFallback : kFallback);
    const std::size_t pos = fallback.find(L"{0}");
    if (pos != std::wstring::npos) fallback.replace(pos, 3, wide_reason);
    return fallback;
  }
  return cea::Utf8ToWide(table.Format(wrapper, reason));
}

/* A tray-resident Modern front end still owns its line mutex while its window
   is hidden; do not open Legacy just because no window is visible. */
bool ModernInstanceAlive() {
  HANDLE mutex = ::CreateMutexW(0, FALSE, L"Local\\CEA_SingleInstance_Modern");
  if (!mutex) return false;
  const bool busy = ::GetLastError() == ERROR_ALREADY_EXISTS;
  ::CloseHandle(mutex);
  return busy;
}

bool PromptRuntimeInstall(const std::string& config_path) {
  static const wchar_t kFallback[] =
      L"This version of Windows supports the Modern UI, but Windows App "
      L"Runtime is missing.\nInstall it now?";
  return ::MessageBoxW(0,
      LocalizedMessage(config_path, cea::keys::kMsgRuntimeInstallPrompt,
                       kFallback).c_str(),
      L"Crazy Error Asseter",
      MB_ICONINFORMATION | MB_YESNO | MB_DEFBUTTON1) == IDYES;
}

/* 0x80670016 is "Package dependency criteria could not be resolved" from
   MddBootstrapInitialize2 (facility 0x67, dynamic dependency). Only these
   HRESULTs mean the App Runtime is actually missing. Fail-fast status codes
   such as 0xC0000409 or 0xC0000602 are Modern startup crashes; installing
   MSIX again cannot fix them. */
bool IsBootstrapRuntimeFailure(unsigned long code) {
  return (code & 0xFFFF0000UL) == 0x80670000UL;
}

/*
 Start the front end first. Only a real bootstrap failure installs the App
 Runtime MSIX (which needs elevation); a clean exit caused by single-instance
 activation, an installed runtime and a hidden-to-tray window never warn.
*/
int LaunchModernResilient(const std::wstring& exe,
                           const std::wstring& runtime_dir,
                           const std::wstring& legacy_exe,
                           const std::string& config_path) {
  if (AnyModernWindow() || ModernInstanceAlive()) {
    cea::ActivateExistingInstance(L"Modern");
    return 0;
  }
  LaunchLog("launch modern: " + cea::WideToUtf8(exe));
  const ModernLaunchResult first = LaunchModernWindowed(exe, 15000);
  /*
   The runtime demonstrably worked: a later exit is the user quitting (or a
   tray shutdown), never a reason to install MSIX or open the Win32 front end.
  */
  if (first.windowed) return 0;
  if (first.code == 0) {
    /*
     WinUI single-instance handoff exits 0 without creating a window. The
     Windows App SDK bootstrapper reports an HRESULT on real failures.
    */
    LaunchLog("modern exited cleanly without a window; no runtime install");
    if (AnyModernWindow() || ModernInstanceAlive()) {
      cea::ActivateExistingInstance(L"Modern");
      return 0;
    }
  } else if (!cea::caps::IsModernOs(ReadOsVersion()) ||
             !IsBootstrapRuntimeFailure(static_cast<unsigned long>(first.code))) {
    /* Runtime packages are present (or the OS is not Modern-capable): report
       the startup failure honestly and use Legacy instead of reinstalling. */
    LaunchLog("modern startup failed, no runtime install; code=" +
              std::to_string(first.code));
    RuntimeError start_error;
    start_error.kind = kRuntimeErrorStart;
    start_error.code = static_cast<unsigned long>(first.code);
    ::MessageBoxW(0, RuntimeErrorMessage(config_path, start_error).c_str(),
                  L"Crazy Error Asseter", MB_ICONWARNING | MB_OK);
  } else if (PromptRuntimeInstall(config_path)) {
    /*
     The OS qualifies for Modern and only the runtime is missing. Ask once,
     then install with a progress window: bundled MSIX if present, otherwise
     Microsoft's official silent installer downloaded on demand.
    */
    static const wchar_t kProgressFallback[] = L"Installing Windows Runtime.";
    RuntimeError error;
    const bool installed = InstallRuntimeWithProgress(
        runtime_dir,
        LocalizedMessage(config_path, cea::keys::kMsgRuntimeInstallProgress,
                         kProgressFallback),
        LocalizedMessage(config_path, cea::keys::kMsgRuntimeInstallDownload,
                         L"Download"),
        LocalizedMessage(config_path, cea::keys::kMsgRuntimeInstallInstall,
                         L"Install"),
        &error);
    if (installed) {
      const ModernLaunchResult retry = LaunchModernWindowed(exe, 20000);
      if (retry.windowed) return 0;
      if (AnyModernWindow()) {
        cea::ActivateExistingInstance(L"Modern");
        return 0;
      }
      /* Packages are present but Modern still failed: say so, never fall
         back silently after showing a completed progress window. */
      LaunchLog("modern still unavailable after runtime install; code=" +
                std::to_string(retry.code));
      RuntimeError start_error;
      start_error.kind = kRuntimeErrorStart;
      start_error.code = static_cast<unsigned long>(retry.code);
      ::MessageBoxW(0, RuntimeErrorMessage(config_path, start_error).c_str(),
                    L"Crazy Error Asseter", MB_ICONWARNING | MB_OK);
    } else {
      LaunchLog("runtime install failed; falling back to Legacy");
      ::MessageBoxW(0, RuntimeErrorMessage(config_path, error).c_str(),
                    L"Crazy Error Asseter", MB_ICONWARNING | MB_OK);
    }
  } else {
    LaunchLog("runtime install declined");
  }
  LaunchLog("modern unavailable; falling back to " + cea::WideToUtf8(legacy_exe));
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
  /*
   One-shot helper flags are handled before any job or path setup: these
   processes never own children and must not re-arm KILL_ON_JOB_CLOSE.
   A generated UAC sample is a copy of this launcher. The loader has already
   shown the consent prompt; starting another front end only causes crashes.
  */
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    const std::string arg(argv[i]);
    if (arg.find("--cea-uac-sample") == 0) {
      CloseChildJob();
      return 0;
    }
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
    const std::wstring legacy_exe = exe_dir + L"\\core\\legacy\\" +
        (is64 ? L"legacy.exe" : L"legacy_x86.exe");
    if (is64 && cea::caps::IsModernOs(version)) {
      const std::wstring exe = exe_dir + L"\\core\\modern\\modern.exe";
      if (FileExists(exe)) {
        LaunchModernResilient(exe, exe_dir + L"\\runtime", legacy_exe,
                             paths.config_path);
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
