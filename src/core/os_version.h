#ifndef CEA_CORE_OS_VERSION_H
#define CEA_CORE_OS_VERSION_H

#include <string>

namespace cea {

struct OsVersion {
  unsigned int major;
  unsigned int minor;
  unsigned int build;

  OsVersion() : major(0), minor(0), build(0) {}
  OsVersion(unsigned int ma, unsigned int mi, unsigned int bu)
      : major(ma), minor(mi), build(bu) {}

  bool IsAtLeast(unsigned int ma, unsigned int mi, unsigned int bu = 0) const;
};

std::string OsDisplayName(const OsVersion& v);

namespace caps {


bool HasDwm(const OsVersion& v);
bool HasTaskDialog(const OsVersion& v);
bool HasSetProcessDpiAware(const OsVersion& v);
bool HasPerMonitorDpiV1(const OsVersion& v);
bool HasGetDpiForWindow(const OsVersion& v);
bool MayHaveWinRtToast(const OsVersion& v);
bool HasLayeredWindowAttributes(const OsVersion& v);
bool SupportsBalloon(const OsVersion& v);
// XP / Server 2003 draw desktop icon labels with a transparent shadow style.
bool HasDesktopIconTextShadow(const OsVersion& v);

enum class NotificationPlan { kToast, kBalloon, kMessageBox };
NotificationPlan PreferredNotification(const OsVersion& v);

// kRelive: Win2000 (5.0)~XP (5.2); kWin32: Vista (6.0)~8.1 (6.3); kModern: Win10 1809+ / Win11.
// A forced -win32 run on Win10/11 still uses the kWin32 layer.
enum class RuntimeLine { kRelive, kWin32, kModern };
RuntimeLine SuggestLine(const OsVersion& v);
const char* RuntimeLineLabel(RuntimeLine line);
bool IsReliveOs(const OsVersion& v);
bool IsModernOs(const OsVersion& v);

}
}

#endif
