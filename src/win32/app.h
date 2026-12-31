#ifndef CEA_WIN32_APP_H
#define CEA_WIN32_APP_H

#include "../core/balloon_win.h"
#include "../core/main_window.h"

namespace cea {
namespace win32 {

OsVersion ReadWin32OsVersion(std::string* diagnostic);

// Win32 (Vista~8.1) app layer; MainWindowSink connects window actions to Toast / TaskDialog / capture.
class Win32App : public MainWindowSink {
 public:
  Win32App();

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
  void RegisterToastIdentity();
  void SetStatus(const std::string& text);

  std::string locale_root_;
  std::string config_path_;
  LocaleTable locale_;
  AppConfig config_;
  OsVersion version_;
  MainWindow* window_;
  BalloonPresenter* presenter_;
};

}
}

#endif
