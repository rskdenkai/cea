#ifndef CEA_CORE_HOTKEY_H
#define CEA_CORE_HOTKEY_H

#include <string>

namespace cea {

enum HotkeyModifier : unsigned int {
  kModAlt = 0x0001,
  kModControl = 0x0002,
  kModShift = 0x0004,
  kModWin = 0x0008
};

struct HotkeyCombo {
  unsigned int modifiers;
  unsigned int vk;

  HotkeyCombo() : modifiers(0), vk(0) {}
  HotkeyCombo(unsigned int m, unsigned int v) : modifiers(m), vk(v) {}
  bool Valid() const { return modifiers != 0 && vk != 0; }
};

bool ParseHotkey(const std::string& text, HotkeyCombo* out, std::string* error);

std::string HotkeyToString(const HotkeyCombo& combo);

}

#endif
