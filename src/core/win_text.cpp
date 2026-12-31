#include "win_text.h"

#include <cwctype>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cea {

std::wstring Utf8ToWide(const std::string& text) {
#ifdef _WIN32
  if (text.empty()) return std::wstring();
  const int needed = ::MultiByteToWideChar(
      CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), 0, 0);
  if (needed <= 0) return std::wstring();
  std::wstring out(static_cast<std::size_t>(needed), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        &out[0], needed);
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
  if (needed <= 0) return std::string();
  std::string out(static_cast<std::size_t>(needed), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        &out[0], needed, 0, 0);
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
