#include "diag_log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>

namespace cea {
namespace {

std::wstring TempFilePath(const wchar_t* leaf) {
  wchar_t temp[MAX_PATH] = {0};
  const DWORD length = ::GetTempPathW(MAX_PATH, temp);
  if (length == 0 || length >= MAX_PATH) return std::wstring(leaf);
  return std::wstring(temp, length) + leaf;
}

std::string Utf8(const std::wstring& wide) {
  char buffer[MAX_PATH * 3] = {0};
  ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, buffer, sizeof(buffer),
                        0, 0);
  return std::string(buffer);
}

void WriteLine(const wchar_t* leaf, const char* data, std::size_t size) {
  if (!data || !size) return;
  HANDLE file = ::CreateFileW(TempFilePath(leaf).c_str(), FILE_APPEND_DATA,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  ::WriteFile(file, data, static_cast<DWORD>(size), &written, 0);
  ::CloseHandle(file);
}

void Stamp(char* out, std::size_t cap) {
  SYSTEMTIME now;
  ::GetLocalTime(&now);
  ::_snprintf(out, cap, "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu/%lu] ",
              static_cast<unsigned>(now.wYear), static_cast<unsigned>(now.wMonth),
              static_cast<unsigned>(now.wDay), static_cast<unsigned>(now.wHour),
              static_cast<unsigned>(now.wMinute), static_cast<unsigned>(now.wSecond),
              static_cast<unsigned>(now.wMilliseconds),
              static_cast<unsigned long>(::GetCurrentProcessId()),
              static_cast<unsigned long>(::GetCurrentThreadId()));
  out[cap - 1] = '\0';
}

void Trace(const char* tag, const char* format, va_list args) {
  char head[128] = {0};
  Stamp(head, sizeof(head));
  char body[900] = {0};
  if (format) ::_vsnprintf(body, sizeof(body) - 1, format, args);
  body[sizeof(body) - 1] = '\0';
  char line[1100] = {0};
  ::_snprintf(line, sizeof(line) - 1, "%s%-14s %s\r\n", head,
              tag ? tag : "APP", body);
  WriteLine(L"CEA_diag.log", line, std::strlen(line));
}

struct MiniDumpExceptionInfo {
  unsigned long thread_id;
  EXCEPTION_POINTERS* pointers;
  int client_pointers;
};

typedef BOOL(WINAPI* FnMiniDumpWriteDump)(HANDLE, unsigned long, HANDLE, int,
                                          void*, void*, void*);

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* pointers) {
  const unsigned long code = pointers && pointers->ExceptionRecord
      ? pointers->ExceptionRecord->ExceptionCode : 0;
  const void* address = pointers && pointers->ExceptionRecord
      ? pointers->ExceptionRecord->ExceptionAddress : 0;
  wchar_t module[MAX_PATH] = {0};
  ::GetModuleFileNameW(0, module, MAX_PATH);
  char line[1024] = {0};
  char head[128] = {0};
  Stamp(head, sizeof(head));
  ::_snprintf(line, sizeof(line) - 1,
              "%sCRASH        exception=0x%08lX address=0x%p module=%s\r\n",
              head, code, address, Utf8(module).c_str());
  WriteLine(L"CEA_crash.log", line, std::strlen(line));
  WriteLine(L"CEA_diag.log", line, std::strlen(line));
  // A minidump maps the fault address back to a function; dbghelp.dll is
  // optional and only loaded after the crash.
  HMODULE dbg = ::LoadLibraryW(L"dbghelp.dll");
  if (dbg) {
    FnMiniDumpWriteDump dump = reinterpret_cast<FnMiniDumpWriteDump>(
        ::GetProcAddress(dbg, "MiniDumpWriteDump"));
    if (dump) {
      wchar_t leaf[64] = {0};
      ::wsprintfW(leaf, L"CEA_crash_%lu.dmp",
                  static_cast<unsigned long>(::GetCurrentProcessId()));
      HANDLE file = ::CreateFileW(TempFilePath(leaf).c_str(), GENERIC_WRITE,
                                  FILE_SHARE_READ, 0, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, 0);
      if (file != INVALID_HANDLE_VALUE) {
        MiniDumpExceptionInfo info;
        info.thread_id = static_cast<unsigned long>(::GetCurrentThreadId());
        info.pointers = pointers;
        info.client_pointers = 0;
        dump(::GetCurrentProcess(), ::GetCurrentProcessId(), file,
             0x0002 /* MiniDumpWithDataSegs */, &info, 0, 0);
        ::CloseHandle(file);
      }
    }
    ::FreeLibrary(dbg);
  }
  return 1;  // EXCEPTION_EXECUTE_HANDLER: terminate after recording.
}

// Mirrors JOBOBJECT_EXTENDED_LIMIT_INFORMATION (same layout the launcher uses).
struct JobBasicLimit {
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
struct JobExtendedLimit {
  JobBasicLimit basic;
  unsigned long long io[6];
  std::size_t process_memory;
  std::size_t job_memory;
  std::size_t peak_process_memory;
  std::size_t peak_job_memory;
};

}

std::string DiagLogPath() {
  return Utf8(TempFilePath(L"CEA_diag.log"));
}

void DiagLogf(const char* tag, const char* format, ...) {
  va_list args;
  va_start(args, format);
  Trace(tag, format, args);
  va_end(args);
}

void TerminateLogger() {
  DiagLogf("CRASH", "std::terminate: unhandled C++ exception");
  ::ExitProcess(3);
}

void InstallCrashHandler() {
  ::SetUnhandledExceptionFilter(&CrashFilter);
  std::set_terminate(&TerminateLogger);
  wchar_t module[MAX_PATH] = {0};
  ::GetModuleFileNameW(0, module, MAX_PATH);
  DiagLogf("START", "exe=%s crash-filter=installed", Utf8(module).c_str());
}

void RelaxChildJobForElevation() {
  typedef HANDLE(WINAPI* FnOpenJobObjectW)(unsigned long, int, const wchar_t*);
  typedef BOOL(WINAPI* FnSetInformationJobObject)(HANDLE, int, void*,
                                                   unsigned long);
  HMODULE kernel = ::LoadLibraryW(L"kernel32.dll");
  if (!kernel) return;
  FnOpenJobObjectW open = reinterpret_cast<FnOpenJobObjectW>(
      ::GetProcAddress(kernel, "OpenJobObjectW"));
  FnSetInformationJobObject set_info =
      reinterpret_cast<FnSetInformationJobObject>(
          ::GetProcAddress(kernel, "SetInformationJobObject"));
  if (!open || !set_info) { ::FreeLibrary(kernel); return; }
  HANDLE job = open(0x0002 /* JOB_OBJECT_SET_ATTRIBUTES */, FALSE,
                   L"Local\\CEA_ChildJob");
  if (!job) {
    DiagLogf("JOB", "relax: no named job (err=%lu)",
             static_cast<unsigned long>(::GetLastError()));
    ::FreeLibrary(kernel);
    return;
  }
  // Clearing KILL_ON_JOB_CLOSE lets the elevated replacement survive when the
  // launcher closes its last job handle; the replacement inherits the job when
  // AppInfo attributes the elevated process to its requesting parent.
  JobExtendedLimit limits;
  ZeroMemory(&limits, sizeof(limits));
  const BOOL ok = set_info(job, 9 /* JobObjectExtendedLimitInformation */,
                           &limits, static_cast<unsigned long>(sizeof(limits)));
  DiagLogf("JOB", "relax: cleared kill-on-close ok=%d err=%lu", ok ? 1 : 0,
           static_cast<unsigned long>(::GetLastError()));
  ::CloseHandle(job);
  ::FreeLibrary(kernel);
}

}
