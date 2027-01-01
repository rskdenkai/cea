/*
 i686 libgcc.a (GCC 16.2) imports Vista-only APIs through __imp_ thunks; Win2000/XP loaders reject the exe before main.
 Defining those data symbols here redirects the calls to the Win2000-level implementations below.
 Re-check objdump -p after changing the toolchain or GCC version.
*/

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0500
#include <windows.h>

namespace {

// Same layout as RTL_CONDITION_VARIABLE without the Vista-only declarations.
typedef struct CeaCondVar {
  void* Ptr;
} CeaCondVar;

struct CeaCond {
  CRITICAL_SECTION lock;
  HANDLE signal;
  HANDLE broadcast;
  LONG waiters;
};

CeaCond* CondGet(CeaCondVar* cv) {
  if (!cv) return 0;
  CeaCond* current = static_cast<CeaCond*>(cv->Ptr);
  if (current) return current;
  CeaCond* made = static_cast<CeaCond*>(LocalAlloc(LPTR, sizeof(CeaCond)));
  if (!made) return 0;
  ::InitializeCriticalSection(&made->lock);
  made->signal = ::CreateEventW(0, FALSE, FALSE, 0);
  made->broadcast = ::CreateEventW(0, TRUE, FALSE, 0);
  if (!made->signal || !made->broadcast) {
    if (made->signal) ::CloseHandle(made->signal);
    if (made->broadcast) ::CloseHandle(made->broadcast);
    ::DeleteCriticalSection(&made->lock);
    ::LocalFree(made);
    return 0;
  }
  const LONG previous = ::InterlockedCompareExchange(
      reinterpret_cast<LONG*>(&cv->Ptr), reinterpret_cast<LONG>(made), 0);
  if (previous != 0) {
    ::CloseHandle(made->signal);
    ::CloseHandle(made->broadcast);
    ::DeleteCriticalSection(&made->lock);
    ::LocalFree(made);
    return reinterpret_cast<CeaCond*>(previous);
  }
  return made;
}

DWORD WINAPI CompatGetThreadId(HANDLE thread) {
  if (!thread || thread == ::GetCurrentThread()) return ::GetCurrentThreadId();
  typedef LONG(NTAPI* FnNtQueryInformationThread)(HANDLE, ULONG, PVOID, ULONG,
                                                  PULONG);
  HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
  if (ntdll) {
    FnNtQueryInformationThread fn =
        reinterpret_cast<FnNtQueryInformationThread>(
            ::GetProcAddress(ntdll, "NtQueryInformationThread"));
    if (fn) {
      unsigned char info[48] = {0};
      ULONG returned = 0;
      if (fn(thread, 0, info, sizeof(info), &returned) >= 0) {
        DWORD id = 0;
        CopyMemory(&id, info + 12, sizeof(id));
        if (id) return id;
      }
    }
  }
  return 0;
}

void WINAPI CompatInitializeConditionVariable(CeaCondVar* cv) {
  if (cv && !cv->Ptr) cv->Ptr = 0;
}

BOOL WINAPI CompatSleepConditionVariableCS(CeaCondVar* cv,
                                           CRITICAL_SECTION* cs,
                                           DWORD milliseconds) {
  CeaCond* cond = CondGet(cv);
  if (!cond || !cs) {
    ::SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return FALSE;
  }
  ::EnterCriticalSection(&cond->lock);
  ::InterlockedIncrement(&cond->waiters);
  ::LeaveCriticalSection(&cond->lock);

  ::LeaveCriticalSection(cs);
  const HANDLE handles[2] = {cond->broadcast, cond->signal};
  const DWORD result =
      ::WaitForMultipleObjects(2, handles, FALSE, milliseconds);
  ::EnterCriticalSection(cs);

  ::EnterCriticalSection(&cond->lock);
  const LONG left = ::InterlockedDecrement(&cond->waiters);
  if (left == 0 && result == WAIT_OBJECT_0) ::ResetEvent(cond->broadcast);
  ::LeaveCriticalSection(&cond->lock);
  if (result == WAIT_TIMEOUT) {
    ::SetLastError(ERROR_TIMEOUT);
    return FALSE;
  }
  return result == WAIT_OBJECT_0 || result == WAIT_OBJECT_0 + 1;
}

void WINAPI CompatWakeConditionVariable(CeaCondVar* cv) {
  CeaCond* cond = CondGet(cv);
  if (!cond) return;
  ::EnterCriticalSection(&cond->lock);
  if (cond->waiters > 0) ::SetEvent(cond->signal);
  ::LeaveCriticalSection(&cond->lock);
}

void WINAPI CompatWakeAllConditionVariable(CeaCondVar* cv) {
  CeaCond* cond = CondGet(cv);
  if (!cond) return;
  ::EnterCriticalSection(&cond->lock);
  if (cond->waiters > 0) ::SetEvent(cond->broadcast);
  ::LeaveCriticalSection(&cond->lock);
}

}

// These must be global: libgcc.a refers to them from another object.
void* cea_imp_get_thread_id asm("__imp__GetThreadId@4") =
    reinterpret_cast<void*>(&CompatGetThreadId);
void* cea_imp_initialize_condition_variable
    asm("__imp__InitializeConditionVariable@4") =
        reinterpret_cast<void*>(&CompatInitializeConditionVariable);
void* cea_imp_sleep_condition_variable_cs
    asm("__imp__SleepConditionVariableCS@12") =
        reinterpret_cast<void*>(&CompatSleepConditionVariableCS);
void* cea_imp_wake_condition_variable
    asm("__imp__WakeConditionVariable@4") =
        reinterpret_cast<void*>(&CompatWakeConditionVariable);
void* cea_imp_wake_all_condition_variable
    asm("__imp__WakeAllConditionVariable@4") =
        reinterpret_cast<void*>(&CompatWakeAllConditionVariable);
