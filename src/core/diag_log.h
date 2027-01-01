#ifndef CEA_CORE_DIAG_LOG_H
#define CEA_CORE_DIAG_LOG_H

#include <string>

namespace cea {

/*
 Appends one timestamped line to %TEMP%\CEA_diag.log. Uses Win2000-era APIs
 only, so it is safe from every front end and from inside a crash handler.
*/
void DiagLogf(const char* tag, const char* format, ...);

std::string DiagLogPath();

void InstallCrashHandler();

/*
 Called by the launcher/core before any operation that must survive the
 parent's job object (in-app elevation restart).
*/
void RelaxChildJobForElevation();

}

#endif
