#include "win_text.h"

#include <cwctype>
#include <cstddef>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cea {
namespace {

/* Windows 95 and NT 4.0 kernel32 has no CP_UTF8 codepage; MSLU only converts
   UTF-16 to the ANSI codepage. UTF-8 is the on-disk/in-memory format for every
   locale file, credit list and path, so decode it ourselves on those systems. */
std::wstring DecodeUtf8(const std::string& text) {
  std::wstring out;
  for (std::size_t i = 0; i < text.size();) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    unsigned int cp = 0;
    int extra = 0;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F; extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F; extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07; extra = 3;
    } else {
      ++i;
      out += L'?';
      continue;
    }
    ++i;
    int consumed = 0;
    for (int k = 0; k < extra && i < text.size(); ++k, ++i, ++consumed) {
      const unsigned char next = static_cast<unsigned char>(text[i]);
      if ((next & 0xC0) != 0x80) break;
      cp = (cp << 6) | (next & 0x3F);
    }
    if (consumed != extra) {
      out += L'?';
      continue;
    }
    out += static_cast<wchar_t>(cp > 0xFFFF ? 0xFFFD : cp);
  }
  return out;
}

std::string EncodeUtf8(const std::wstring& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const unsigned int cp = static_cast<unsigned int>(text[i]) & 0xFFFF;
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }
  return out;
}

}

std::wstring Utf8ToWide(const std::string& text) {
#ifdef _WIN32
  if (text.empty()) return std::wstring();
  const int needed = ::MultiByteToWideChar(
      CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), 0, 0);
  if (needed <= 0) return DecodeUtf8(text);
  std::wstring out(static_cast<std::size_t>(needed), L'\0');
  if (!::MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                             static_cast<int>(text.size()), &out[0], needed))
    return DecodeUtf8(text);
  return out;
#else
  return std::wstring(text.begin(), text.end());
#endif
}

std::string WideToUtf8(const std::wstring& text) {
#ifdef _WIN32
  if (text.empty()) return std::string();
  const int needed = ::WideCharToMultiByte(
      CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), 0, 0, 0, 0);
  if (needed <= 0) return EncodeUtf8(text);
  std::string out(static_cast<std::size_t>(needed), '\0');
  if (!::WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                             static_cast<int>(text.size()), &out[0], needed,
                             0, 0))
    return EncodeUtf8(text);
  return out;
#else
  return std::string(text.begin(), text.end());
#endif
}

int LocaleCompare(const std::wstring& a, const std::wstring& b) {
#ifdef _WIN32
  const int result = ::CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE,
                                      a.c_str(), -1, b.c_str(), -1);
  if (result == CSTR_LESS_THAN) return -1;
  if (result == CSTR_GREATER_THAN) return 1;
  return 0;
#else
  return a < b ? -1 : (a > b ? 1 : 0);
#endif
}

bool IsDynamicComboLabel(const std::wstring& label) {
  std::wstring text;
  for (std::size_t i = 0; i < label.size(); ++i) {
    const wchar_t ch = label[i];
    if (ch <= L' ' || ch == L'(' || ch == L')' || ch == L'（' || ch == L'）' ||
        ch == L'[' || ch == L']' || ch == L'*') continue;
    text += static_cast<wchar_t>(::towlower(ch));
  }
  if (text.empty()) return false;
  static const wchar_t* const kPinned[] = {
      L"auto", L"automatic", L"自動", L"自动", L"オート", L"自動設定",
      L"none", L"無", L"无", L"なし", L"無し",
      L"default", L"預設", L"默认", L"既定", L"デフォルト", L"標準",
      L"system", L"followsystem", L"systemdefault", L"usesystem",
      L"跟隨系統", L"跟随系统", L"系統預設", L"系统默认", L"跟隨系統設定",
      L"システム", L"システム既定", L"システムに従う",
  };
  const std::size_t count = sizeof(kPinned) / sizeof(kPinned[0]);
  for (std::size_t i = 0; i < count; ++i)
    if (text == kPinned[i]) return true;
  return false;
}

}
