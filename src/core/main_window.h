#ifndef CEA_CORE_MAIN_WINDOW_H
#define CEA_CORE_MAIN_WINDOW_H

#include "config.h"
#include "locale.h"
#include "os_version.h"
#include "status.h"

#include <string>

namespace cea {

class MainWindowSink {
 public:
  virtual ~MainWindowSink() {}

  virtual void OnCaptureNow() = 0;
  virtual void OnCompose() = 0;
  virtual void OnPreviewDialog() = 0;
  virtual void OnShowNotification() = 0;
  virtual void OnRestartElevated() = 0;
  virtual void OnExportToastXml() = 0;
  virtual void OnRegisterAppIdentity() = 0;
  virtual void OnUnregisterAppIdentities() = 0;
  virtual void OnPreviewToast() = 0;
  virtual void OnPreviewBalloon() = 0;
  virtual void OnGenerateUac() = 0;
  virtual void OnConfigEdited() = 0;

  virtual bool OnLanguageChanged(const std::string& language,
                                 std::string* error) = 0;
};

// Experimental ReliveEX line gets its own window class before MainWindow is created.
void SetReliveExMainWindow();

// Shared Win32 main window for the Win32 and Relive lines; only Win2000-level APIs, no dark mode or TaskDialog/Toast here.
class MainWindow {
 public:
  MainWindow(AppConfig* config, const LocaleTable* table, MainWindowSink* sink,
             const std::string& config_path, const OsVersion& version,
             bool classic_mode = false);
  ~MainWindow();

  int Show(std::string* diagnostic);

  void SetStatus(const std::string& text);

  void RefreshTexts();

  void* NativeHandle() const { return hwnd_; }

  const OsVersion& version() const { return version_; }
  AppConfig* config() const { return config_; }
  const LocaleTable* locale() const { return table_; }
  MainWindowSink* sink() const { return sink_; }
  const std::string& config_path() const { return config_path_; }
  bool classic_mode() const { return classic_mode_; }

  std::string CurrentPageName() const;
  void ApplyElevationResumePage();

 private:
  MainWindow(const MainWindow&);
  MainWindow& operator=(const MainWindow&);

  AppConfig* config_;
  const LocaleTable* table_;
  MainWindowSink* sink_;
  std::string config_path_;
  OsVersion version_;
  bool classic_mode_;
  void* hwnd_;
  void* log_hwnd_;
  int scale_percent_;
  bool hotkey_registered_;
};

}

#endif
