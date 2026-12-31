#ifndef CEA_CORE_AUMID_REGISTRY_H
#define CEA_CORE_AUMID_REGISTRY_H

#include "status.h"
#include "toast_xml.h"

#include <string>

namespace cea {


extern const char* const kCaptureNotificationAumid;
extern const char* const kUserAumidPrefix;

Status RegisterAppIdentity(const ToastRegions& regions, std::string* diagnostic);

Status RegisterCaptureNotificationIdentity(const ToastRegions& regions,
                                           std::string* diagnostic);

unsigned int UnregisterUserAppIdentities(std::string* diagnostic);

std::string NextUserToastAumid();

void ScheduleUserIdentityCleanup();

std::string NormalizeUserAumid(const std::string& value);

std::string NormalizeAumid(const std::string& value);

// Win8.x needs a Start-screen shortcut with PKEY_AppUserModel_ID; Win10+ uses the registry key.
Status RegisterToastShortcut(const std::string& aumid,
                             const std::string& display_name,
                             const std::string& icon_path,
                             std::string* diagnostic);

std::string ResolveToastIconPath(const std::string& raw_path);

}

#endif
