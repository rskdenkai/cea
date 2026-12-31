#ifndef CEA_WIN32_TOAST_H
#define CEA_WIN32_TOAST_H

#include "../core/config.h"
#include "../core/locale.h"
#include "../core/os_version.h"
#include "../core/status.h"
#include "../core/ui_models.h"

#include <string>

namespace cea {
namespace win32 {

// Desktop WinRT toasts need an AUMID and are only stable from Win10; never link WinRT statically.
class ToastBackend {
 public:
  virtual ~ToastBackend() {}
  virtual bool IsAvailable() const = 0;
  virtual Status Show(const ToastContent& content, const LocaleTable& table,
                      const AppConfig& config) = 0;
};

class NullToastBackend : public ToastBackend {
 public:
  bool IsAvailable() const override { return false; }
  Status Show(const ToastContent&, const LocaleTable&, const AppConfig&) override;
};

class WinRtToastBackend : public ToastBackend {
 public:
  explicit WinRtToastBackend(const OsVersion& version);
  bool IsAvailable() const override;
  Status Show(const ToastContent& content, const LocaleTable& table,
              const AppConfig& config) override;

 private:
  bool ProbeWinRt();

  OsVersion version_;
  bool probed_;
  bool available_;
};

Status ShowToast(const ToastContent& content, const LocaleTable& table,
                 const AppConfig& config, const OsVersion& version,
                 std::string* diagnostic);

}
}

#endif
