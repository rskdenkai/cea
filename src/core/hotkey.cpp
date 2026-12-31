#include "hotkey.h"

#include <cctype>
#include <vector>

namespace cea {
namespace {

std::string Upper(const std::string& s) {
  std::string r(s);
  for (std::size_t i = 0; i < r.size(); ++i) {
    r[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(r[i])));
  }
  return r;
}

std::vector<std::string> Split(const std::string& text) {
  std::vector<std::string> parts;
  std::string current;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '+' || c == '-') {
      if (!current.empty()) parts.push_back(Upper(current));
      current.clear();
    } else if (c != ' ' && c != '\t') {
      current.push_back(c);
    }
  }
  if (!current.empty()) parts.push_back(Upper(current));
  return parts;
}

bool FunctionKey(const std::string& s, unsigned int* vk) {
  if (s.size() < 2 || s.size() > 3 || s[0] != 'F') return false;
  int n = 0;
  for (std::size_t i = 1; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    n = n * 10 + (s[i] - '0');
  }
  if (n < 1 || n > 12) return false;
  *vk = 0x70 + static_cast<unsigned int>(n - 1);
  return true;
}

bool NamedKey(const std::string& s, unsigned int* vk) {
  if (s == "PRINTSCREEN" || s == "PRTSC" || s == "SNAPSHOT") *vk = 0x2C;
  else if (s == "ESC" || s == "ESCAPE") *vk = 0x1B;
  else if (s == "SPACE") *vk = 0x20;
  else if (s == "TAB") *vk = 0x09;
  else if (s == "ENTER" || s == "RETURN") *vk = 0x0D;
  else if (s == "BACKSPACE") *vk = 0x08;
  else if (FunctionKey(s, vk)) return true;
  else return false;
  return true;
}

std::string ModifierName(unsigned int bit) {
  switch (bit) {
    case kModAlt: return "ALT";
    case kModControl: return "CTRL";
    case kModShift: return "SHIFT";
    case kModWin: return "WIN";
    default: return "";
  }
}

std::string VkName(unsigned int vk) {
  if (vk == 0x2C) return "PRINTSCREEN";
  if (vk >= 0x70 && vk <= 0x7B) {
    return "F" + std::to_string(vk - 0x70 + 1);
  }
  if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
  if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
  return "VK_" + std::to_string(vk);
}

}

bool ParseHotkey(const std::string& text, HotkeyCombo* out, std::string* error) {
  if (out == 0) return false;
  const std::vector<std::string> parts = Split(text);
  if (parts.empty()) {
    if (error) *error = "empty hotkey";
    return false;
  }
  HotkeyCombo combo;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::string& p = parts[i];
    if (p == "ALT") combo.modifiers |= kModAlt;
    else if (p == "CTRL" || p == "CONTROL") combo.modifiers |= kModControl;
    else if (p == "SHIFT") combo.modifiers |= kModShift;
    else if (p == "WIN" || p == "SUPER") combo.modifiers |= kModWin;
    else {
      if (combo.vk != 0) {
        if (error) *error = "more than one key specified: " + text;
        return false;
      }
      if (p.size() == 1 && p[0] >= 'A' && p[0] <= 'Z') combo.vk = static_cast<unsigned int>(p[0]);
      else if (p.size() == 1 && p[0] >= '0' && p[0] <= '9') combo.vk = static_cast<unsigned int>(p[0]);
      else if (!NamedKey(p, &combo.vk)) {
        if (error) *error = "unknown key: " + p;
        return false;
      }
    }
  }
  if (!combo.Valid()) {
    if (error) *error = "hotkey needs at least one modifier and one key: " + text;
    return false;
  }
  *out = combo;
  return true;
}

std::string HotkeyToString(const HotkeyCombo& combo) {
  std::string result;
  const unsigned int bits[] = {kModWin, kModControl, kModShift, kModAlt};
  for (std::size_t i = 0; i < sizeof(bits) / sizeof(bits[0]); ++i) {
    if (combo.modifiers & bits[i]) {
      if (!result.empty()) result += "+";
      result += ModifierName(bits[i]);
    }
  }
  if (!result.empty()) result += "+";
  result += VkName(combo.vk);
  return result;
}

}
