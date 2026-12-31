#ifndef CEA_CORE_WIN_TEXT_H
#define CEA_CORE_WIN_TEXT_H

#include <algorithm>
#include <string>
#include <vector>

namespace cea {

// Internal strings are UTF-8; convert to UTF-16 only before Win32 W calls.
std::wstring Utf8ToWide(const std::string& text);
std::string WideToUtf8(const std::wstring& text);

int LocaleCompare(const std::wstring& a, const std::wstring& b);

// "Auto" / "None" / "Default" / "Follow system" entries in any shipped locale:
// these stay pinned at the top of a locale-sorted combo instead of being sorted.
bool IsDynamicComboLabel(const std::wstring& label);

template <typename T, typename Label>
void SortIdsByLocale(std::vector<T>* ids, Label label) {
  std::stable_sort(ids->begin(), ids->end(), [&label](const T& a, const T& b) {
    return LocaleCompare(label(a), label(b)) < 0;
  });
}

}

#endif
