#ifndef CEA_CORE_SINGLE_INSTANCE_H
#define CEA_CORE_SINGLE_INSTANCE_H

namespace cea {

// One UI per product line ("Win32" / "Relive" / "Modern"); the mutex handle lives until process exit.
bool AcquireSingleInstance(const wchar_t* line);

void ActivateExistingInstance(const wchar_t* line);

// Marks the handoff window so a stray launch cannot re-show the retiring window.
void BeginElevationHandoff();
void EndElevationHandoff();

// Drops the mutex before the current process exits, so an elevated replacement can start immediately.
void ReleaseSingleInstance();

// Retries AcquireSingleInstance while a previous instance is shutting down.
// Returns true only when this process now owns the mutex.
bool WaitForSingleInstance(const wchar_t* line, unsigned int timeout_ms);

// A retiring instance can release its mutex before its window is destroyed.
// Wait for that window, so an elevated replacement never builds a second one.
bool WaitForPeerWindow(const wchar_t* line, unsigned int timeout_ms);

// An elevated replacement waits for the retiring PID (--cea-wait-pid=N) to be
// gone before it builds a window, so the two cannot overlap.
void WaitForPredecessor();

}

#endif
