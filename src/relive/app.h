#ifndef CEA_RELIVE_APP_H
#define CEA_RELIVE_APP_H

#include "../core/balloon_win.h"
#include "../core/main_window.h"
#include "compat_api.h"

namespace cea {
namespace relive {

OsVersion ReadReliveOsVersion(std::string* diagnostic);

// Relive (Win2000-XP): C++11 only, no GDI+ / Vista+ static imports.
class ReliveApp : public MainWindowSink {
 public:
  ReliveApp();

  Status Bootstrap(const std::string& locale_root, const std::string& config_path,
                   const OsVersion& version, int argc, char** argv,
                   std::string* diagnostic);

  int Run();

  const LocaleTable& locale() const { return locale_; }
  const AppConfig& config() const { return config_; }

  void OnCaptureNow();
  void OnCompose();
  void OnPreviewDialog();
  void OnShowNotification();
  void OnRestartElevated();
  void OnExportToastXml();
  void OnRegisterAppIdentity();
  void OnUnregisterAppIdentities();
  void OnPreviewToast();
  void OnPreviewBalloon();
  void OnGenerateUac();
  void OnConfigEdited();
  bool OnLanguageChanged(const std::string& language, std::string* error);

  void NotifyCaptureDone(const std::string& produced);

 private:
  Status ShowNotification(BalloonPresenter* presenter, std::string* diagnostic);
  void SetStatus(const std::string& text);

  std::string locale_root_;
  std::string config_path_;
  LocaleTable locale_;
  AppConfig config_;
  OsVersion version_;
  CompatApi compat_;
  MainWindow* window_;
  BalloonPresenter* presenter_;
};

}
}

#endif
