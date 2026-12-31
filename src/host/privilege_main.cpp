// privilegehost.exe is a GUI-less elevation broker. It starts the elevated
// Legacy front end only after the retiring instance has fully exited, so the
// handoff can never leave two visible windows. CEA must pass the host flag.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cwchar>
#include <string>
#include <vector>

namespace {

struct Options {
  std::wstring target;
  std::wstring line;
  std::wstring page;
  unsigned long pid;
  bool launched_by_cea;
  Options() : pid(0), launched_by_cea(false) {}
};

unsigned long ToPid(const std::wstring& text) {
  unsigned long value = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] < L'0' || text[i] > L'9') break;
    value = value * 10 + static_cast<unsigned long>(text[i] - L'0');
  }
  return value;
}

Options ParseCommandLine() {
  Options options;
  int count = 0;
  LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &count);
  if (!argv) return options;
  for (int i = 1; i < count; ++i) {
    const std::wstring arg(argv[i] ? argv[i] : L"");
    if (arg.compare(0, 2, L"--") != 0) continue;
    const std::wstring::size_type eq = arg.find(L'=');
    if (eq == std::wstring::npos) continue;
    const std::wstring key = arg.substr(2, eq - 2);
    const std::wstring value = arg.substr(eq + 1);
    if (key == L"cea-privilege-host" && value == L"1")
      options.launched_by_cea = true;
    else if (key == L"cea-wait-pid") options.pid = ToPid(value);
    else if (key == L"cea-target") options.target = value;
    else if (key == L"cea-line") options.line = value;
    else if (key == L"cea-page") options.page = value;
  }
  ::LocalFree(argv);
  return options;
}

std::wstring LeafName(const std::wstring& path) {
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  std::wstring leaf = slash == std::wstring::npos ? path : path.substr(slash + 1);
  for (std::size_t i = 0; i < leaf.size(); ++i) {
    if (leaf[i] >= L'A' && leaf[i] <= L'Z') leaf[i] += L'a' - L'A';
  }
  return leaf;
}

// The retiring PID must belong to CEA; an already exited predecessor is fine.
bool ProcessIsCea(unsigned long pid) {
  if (!pid) return false;
  HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return true;
  PROCESSENTRY32W entry;
  ZeroMemory(&entry, sizeof(entry));
  entry.dwSize = sizeof(entry);
  std::wstring name;
  if (::Process32FirstW(snap, &entry)) {
    do {
      if (entry.th32ProcessID == pid) {
        name = LeafName(entry.szExeFile);
        break;
      }
    } while (::Process32NextW(snap, &entry));
  }
  ::CloseHandle(snap);
  if (name.empty()) return true;
  return name == L"cea.exe" || name == L"legacy.exe" ||
         name == L"legacy_x86.exe" || name == L"relive.exe" ||
         name == L"modern.exe" || name == L"cea_modern.exe";
}

void WaitForPredecessor(unsigned long pid) {
  HANDLE previous = ::OpenProcess(SYNCHRONIZE, FALSE, pid);
  if (!previous) {
    ::Sleep(300);
    return;
  }
  ::WaitForSingleObject(previous, 15000);
  ::CloseHandle(previous);
}

bool StartFrontEnd(const Options& options) {
  std::wstring args = L"--cea-elevated-restart=1 --cea-wait-pid=";
  args += std::to_wstring(options.pid);
  if (LeafName(options.target) == L"cea.exe") {
    if (options.line == L"Relive") args += L" -relive";
    else if (options.line == L"Win32") args += L" -win32";
  }
  if (!options.page.empty()) args += L" --cea-page=" + options.page;
  std::wstring cmd = L"\"" + options.target + L"\" " + args;
  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  const BOOL ok = ::CreateProcessW(options.target.c_str(), &writable[0],
                                   0, 0, FALSE, 0, 0, 0, &si, &pi);
  if (ok) {
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
  }
  return ok != FALSE;
}

}

int main() {
  const Options options = ParseCommandLine();
  if (!options.launched_by_cea || options.target.empty() ||
      ::GetFileAttributesW(options.target.c_str()) == INVALID_FILE_ATTRIBUTES ||
      !ProcessIsCea(options.pid)) return 0;
  WaitForPredecessor(options.pid);
  return StartFrontEnd(options) ? 0 : 1;
}
