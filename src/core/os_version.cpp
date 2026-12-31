#include "os_version.h"

#include <cstdio>

namespace cea {

std::string OsDisplayName(const OsVersion& v) {
  if (v.major == 10 && v.minor == 0)
    return v.build >= 22000 ? "Windows 11" : "Windows 10";
  if (v.major > 10) return "Windows 11";
  if (v.major == 6) {
    if (v.minor == 0) return "Windows Vista";
    if (v.minor == 1) return "Windows 7";
    if (v.minor == 2) return "Windows 8";
    if (v.minor == 3) return "Windows 8.1";
  }
  if (v.major == 5) {
    if (v.minor == 0) return "Windows 2000";
    return "Windows XP";
  }
  char buffer[64] = {0};
  std::snprintf(buffer, sizeof(buffer), "Windows %u.%u", v.major, v.minor);
  return std::string(buffer);
}

bool OsVersion::IsAtLeast(unsigned int ma, unsigned int mi, unsigned int bu) const {
  if (major != ma) return major > ma;
  if (minor != mi) return minor > mi;
  return build >= bu;
}

namespace caps {

bool HasDwm(const OsVersion& v) { return v.IsAtLeast(6, 0); }

bool HasTaskDialog(const OsVersion& v) {
  return v.IsAtLeast(6, 0);
}

bool HasSetProcessDpiAware(const OsVersion& v) { return v.IsAtLeast(6, 0); }

bool HasPerMonitorDpiV1(const OsVersion& v) {
  return v.IsAtLeast(6, 3);
}

bool HasGetDpiForWindow(const OsVersion& v) {
  return v.IsAtLeast(10, 0, 14393);
}

bool MayHaveWinRtToast(const OsVersion& v) {
  return v.IsAtLeast(6, 2);
}

bool HasLayeredWindowAttributes(const OsVersion& v) { return v.IsAtLeast(5, 0); }

bool SupportsBalloon(const OsVersion& v) {
  return v.IsAtLeast(5, 0);
}

bool HasDesktopIconTextShadow(const OsVersion& v) {
  return v.major == 5 && (v.minor == 1 || v.minor == 2);
}

NotificationPlan PreferredNotification(const OsVersion& v) {
  if (MayHaveWinRtToast(v)) return NotificationPlan::kToast;
  if (SupportsBalloon(v)) return NotificationPlan::kBalloon;
  return NotificationPlan::kMessageBox;
}

bool IsReliveOs(const OsVersion& v) {
  return v.major == 5 || v.major < 5;
}

bool IsModernOs(const OsVersion& v) {
  return v.IsAtLeast(10, 0, 17763);
}

RuntimeLine SuggestLine(const OsVersion& v) {
  if (IsReliveOs(v)) return RuntimeLine::kRelive;
  if (IsModernOs(v)) return RuntimeLine::kModern;
  return RuntimeLine::kWin32;
}

const char* RuntimeLineLabel(RuntimeLine line) {
  if (line == RuntimeLine::kModern) return "Modern";
  if (line == RuntimeLine::kWin32) return "Legacy";
  return "Relive";
}

}
}
