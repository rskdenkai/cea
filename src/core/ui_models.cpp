#include "ui_models.h"

#include "ui_keys.h"

namespace cea {

LocalizedText LocalizedText::FromKey(const char* key) {
  LocalizedText t;
  t.key = key;
  return t;
}

LocalizedText LocalizedText::FromText(const std::string& text) {
  LocalizedText t;
  t.key = 0;
  t.override_text = text;
  return t;
}

std::string LocalizedText::Resolve(const LocaleTable& table) const {
  if (!override_text.empty()) return override_text;
  if (key == 0) return std::string();
  return table.Get(key);
}

DialogContent DefaultDialogContent() {
  DialogContent c;
  c.title        = LocalizedText::FromKey(keys::kDialogTitle);
  c.instruction  = LocalizedText::FromKey(keys::kDialogInstruction);
  c.content      = LocalizedText::FromKey(keys::kDialogContent);
  c.verification = LocalizedText::FromKey(keys::kDialogVerification);
  c.buttons.push_back(LocalizedText::FromKey(keys::kButtonOk));
  c.buttons.push_back(LocalizedText::FromKey(keys::kButtonCancel));
  c.icon_flags = 0x40;
  c.button_flags = 0;
  return c;
}

unsigned int DialogIconFlags(const std::string& icon) {
  if (icon == "warning") return 0x30;
  if (icon == "error") return 0x10;
  if (icon == "question") return 0x20;
  if (icon == "none") return 0;
  return 0x40;
}

unsigned int DialogButtonFlags(const std::string& buttons) {
  if (buttons == "okcancel") return 1;
  if (buttons == "yesno") return 4;
  if (buttons == "retrycancel") return 5;
  if (buttons.find('|') != std::string::npos) {
    bool ok = false, cancel = false, yes = false, no = false, retry = false;
    std::string::size_type start = 0;
    while (start <= buttons.size()) {
      const std::string::size_type bar = buttons.find('|', start);
      const std::string part = buttons.substr(
          start, bar == std::string::npos ? std::string::npos : bar - start);
      if (part == "ok") ok = true;
      else if (part == "cancel") cancel = true;
      else if (part == "yes") yes = true;
      else if (part == "no") no = true;
      else if (part == "retry") retry = true;
      if (bar == std::string::npos) break;
      start = bar + 1;
    }
    if (yes || no) return 4;
    if (retry) return 5;
    if (ok && cancel) return 1;
  }
  return 0;
}

ToastContent DefaultToastContent() {
  ToastContent c;
  c.title  = LocalizedText::FromKey(keys::kToastTitle);
  c.body   = LocalizedText::FromKey(keys::kToastBody);
  c.source = LocalizedText::FromText(keys::kAppBrand);
  c.actions.push_back(LocalizedText::FromKey(keys::kToastButtonOpen));
  return c;
}

BalloonContent DefaultBalloonContent() {
  BalloonContent c;
  c.title = LocalizedText::FromKey(keys::kBalloonTitle);
  c.text  = LocalizedText::FromKey(keys::kBalloonText);
  return c;
}

}
