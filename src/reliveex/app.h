#ifndef CEA_RELIVEEX_APP_H
#define CEA_RELIVEEX_APP_H

#include "../core/main_window.h"
#include "compat_api.h"

namespace cea {
namespace reliveex {

OsVersion ReadReliveExOsVersion(std::string* diagnostic);

// ReliveEX (Win95-ME / NT4): C++11, MSLU supplies the missing W APIs.
class ReliveExApp : public MainWindowSink {
 public:
  ReliveExApp();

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

 private:
  Status ShowNotification(std::string* diagnostic);
  void SetStatus(const std::string& text);

  std::string locale_root_;
  std::string config_path_;
  LocaleTable locale_;
  AppConfig config_;
  OsVersion version_;
  CompatApi compat_;
  MainWindow* window_;
};

}
}

#endif
