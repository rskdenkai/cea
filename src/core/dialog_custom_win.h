#ifndef CEA_CORE_DIALOG_CUSTOM_WIN_H
#define CEA_CORE_DIALOG_CUSTOM_WIN_H

#include "locale.h"
#include "status.h"
#include "ui_models.h"

#include <string>
#include <vector>

namespace cea {

struct DialogCustomization {
  std::string title_icon_path;
  int title_icon_index;
  std::string body_icon_path;
  int body_icon_index;
  std::string title_icon_kind;
  std::string font_face;
  int font_size;

  DialogCustomization();
};

unsigned int CountIconsInFile(const std::string& path);

std::vector<std::string> IconIndexChoices(const std::string& path);

Status ShowCustomDialog(const DialogCustomization& custom,
                        const DialogContent& content,
                        const LocaleTable& table, void* parent_hwnd,
                        std::string* diagnostic);

}

#endif
