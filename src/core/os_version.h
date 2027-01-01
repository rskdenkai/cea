#ifndef CEA_CORE_OS_VERSION_H
#define CEA_CORE_OS_VERSION_H

#include <string>

namespace cea {

struct OsVersion {
  unsigned int major;
  unsigned int minor;
  unsigned int build;
  /* VER_PLATFORM_WIN32_WINDOWS vs VER_PLATFORM_WIN32_NT: Windows 95/98/ME
     and NT 4.0 both report 4.0, so ReliveEX needs the platform to tell them
     apart. Zero means unknown, which keeps the three main lines unchanged. */
  unsigned int platform;

  OsVersion() : major(0), minor(0), build(0), platform(0) {}
  OsVersion(unsigned int ma, unsigned int mi, unsigned int bu)
      : major(ma), minor(mi), build(bu), platform(0) {}
  OsVersion(unsigned int ma, unsigned int mi, unsigned int bu,
            unsigned int pf)
      : major(ma), minor(mi), build(bu), platform(pf) {}

  bool IsAtLeast(unsigned int ma, unsigned int mi, unsigned int bu = 0) const;
};

std::string OsDisplayName(const OsVersion& v);

/*
 Non-mainstream builds (Developer/Consumer/Technical/Insider previews and
 Server editions) need a distinct display name and a startup warning. The
 three front ends share this detection so their first log lines agree.
*/
struct OsIdentity {
  OsVersion version;
  bool prerelease;
  bool server;
  std::string name;
  OsIdentity() : prerelease(false), server(false) {}
};

OsIdentity DetectOsIdentity();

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

/*
 kRelive: Win2000 (5.0)~XP (5.2); kWin32: Vista (6.0)~8.1 (6.3); kModern: Win10 1809+ / Win11.
 A forced -win32 run on Win10/11 still uses the kWin32 layer.
*/
enum class RuntimeLine { kRelive, kWin32, kModern };
RuntimeLine SuggestLine(const OsVersion& v);
const char* RuntimeLineLabel(RuntimeLine line);
bool IsReliveOs(const OsVersion& v);
// Experimental ReliveEX line: Windows 95/98/ME (4.0/4.10/4.90) and NT 4.0.
bool IsReliveExOs(const OsVersion& v);
bool IsModernOs(const OsVersion& v);

}
}

#endif
