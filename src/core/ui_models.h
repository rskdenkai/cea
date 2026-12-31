#ifndef CEA_CORE_UI_MODELS_H
#define CEA_CORE_UI_MODELS_H

#include "locale.h"

#include <string>
#include <vector>

namespace cea {

struct LocalizedText {
  const char* key;
  std::string override_text;

  static LocalizedText FromKey(const char* key);
  static LocalizedText FromText(const std::string& text);

  std::string Resolve(const LocaleTable& table) const;
};

struct DialogContent {
  LocalizedText title;
  LocalizedText instruction;
  LocalizedText content;
  LocalizedText verification;
  std::vector<LocalizedText> buttons;
  unsigned int icon_flags;
  unsigned int button_flags;
};

struct ToastContent {
  LocalizedText title;
  LocalizedText body;
  LocalizedText source;
  std::vector<LocalizedText> actions;
};

struct BalloonContent {
  LocalizedText title;
  LocalizedText text;
  std::string source_path;
  int source_index;
  std::string icon_kind;
  std::string icon_path;
  int icon_index;
  unsigned int duration_ms;
  // Opened when the user clicks the balloon; used by the capture-done notification.
  std::string click_path;
  BalloonContent() : source_index(0), icon_index(0), duration_ms(0) {}
};

struct CaptureRequest {
  std::string target;
  std::string output_dir;
  std::vector<bool> enabled_kinds;
};

DialogContent DefaultDialogContent();
unsigned int DialogIconFlags(const std::string& icon);
unsigned int DialogButtonFlags(const std::string& buttons);
ToastContent   DefaultToastContent();
BalloonContent DefaultBalloonContent();

}

#endif
