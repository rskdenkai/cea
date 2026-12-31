#ifndef CEA_CORE_BALLOON_WIN_H
#define CEA_CORE_BALLOON_WIN_H

#include "locale.h"
#include "status.h"
#include "ui_models.h"

#include <string>

namespace cea {

class BalloonPresenter {
 public:
  // relive=true isolates the shell icon GUID from the Win32 front end.
  explicit BalloonPresenter(bool relive = false);
  ~BalloonPresenter();

  Status Show(const BalloonContent& content, const LocaleTable& table,
              std::string* diagnostic);

  bool IsShown() const { return added_; }

  void Dismiss();

  // Opens the path associated with the balloon when the user clicks it.
  void Activate();

 private:
  BalloonPresenter(const BalloonPresenter&);
  BalloonPresenter& operator=(const BalloonPresenter&);
  void Cleanup();
  bool EnsureHost();

  void* host_window_;
  bool relive_;
  bool added_;
  bool class_registered_;
  void* custom_icon_;
  void* tray_icon_;
  unsigned int icon_data_size_;
  std::wstring launch_path_;
};

// DismissOwnBalloons clears a shell-owned bubble this process is showing; hiding our windows cannot remove it.
void DismissOwnBalloons();

}

#endif
