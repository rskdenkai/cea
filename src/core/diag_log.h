#ifndef CEA_CORE_DIAG_LOG_H
#define CEA_CORE_DIAG_LOG_H

#include <string>

namespace cea {

// Appends one timestamped line to %TEMP%\CEA_diag.log. Uses Win2000-era APIs
// only, so it is safe from every front end and from inside a crash handler.
void DiagLogf(const char* tag, const char* format, ...);

// UTF-8 path of the diagnostic log, for the UI to show the user where to look.
std::string DiagLogPath();

// Installs a last-chance SEH filter: on an unhandled exception it writes the
// exception record to %TEMP%\CEA_crash.log and a minidump to
// %TEMP%\CEA_crash_<pid>.dmp (when dbghelp.dll is available).
void InstallCrashHandler();

// Called by the launcher/core before any operation that must survive the
// parent's job object (in-app elevation restart).
void RelaxChildJobForElevation();

}

#endif
