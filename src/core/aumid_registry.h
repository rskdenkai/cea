#ifndef CEA_CORE_AUMID_REGISTRY_H
#define CEA_CORE_AUMID_REGISTRY_H

#include "status.h"
#include "toast_xml.h"

#include <string>

namespace cea {


// Two disjoint namespaces keep the app notification and user toast identities from overwriting each other.
// User ids are CrazyErrorAsseter.*; CrazyErrorAsseterReg.Notify is reserved.
extern const char* const kCaptureNotificationAumid;
extern const char* const kUserAumidPrefix;

Status RegisterAppIdentity(const ToastRegions& regions, std::string* diagnostic);

Status RegisterCaptureNotificationIdentity(const ToastRegions& regions,
                                           std::string* diagnostic);

unsigned int UnregisterUserAppIdentities(std::string* diagnostic);

// A fresh CrazyErrorAsseter.toastN id bypasses the cached DisplayName / IconUri.
std::string NextUserToastAumid();

// Delayed cleanup keeps the identity alive while the toast is on screen.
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
