#ifndef CEA_CORE_DIALOG_HOST_WIN_H
#define CEA_CORE_DIALOG_HOST_WIN_H

#include "status.h"

#include <string>

namespace cea {

struct HeadlessDialogSpec {
  std::string title;
  std::string instruction;
  std::string content;
  std::string icon;
  std::string buttons;
  std::string width;
  std::string api;
  std::string title_icon_kind;
  std::string title_icon_path;
  int title_icon_index;
  std::string body_icon_path;
  int body_icon_index;

  HeadlessDialogSpec();
};

Status ShowHeadlessDialog(const HeadlessDialogSpec& spec, void* parent_hwnd,
                          std::string* diagnostic);

}

#endif
