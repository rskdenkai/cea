#include "credit_list.h"

#include "embedded_assets.h"
#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstddef>

namespace cea {
namespace {

// Canonical "xx-XX" only: zh-TW, en-US, ja-JP. All-lowercase tags are rejected.
bool IsLanguageTag(const std::string& tag) {
  return tag.size() == 5 && tag[0] >= 'a' && tag[0] <= 'z' &&
         tag[1] >= 'a' && tag[1] <= 'z' && tag[2] == '-' &&
         tag[3] >= 'A' && tag[3] <= 'Z' && tag[4] >= 'A' && tag[4] <= 'Z';
}

std::string UpperAscii(std::string s) {
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] >= 'a' && s[i] <= 'z') s[i] = static_cast<char>(s[i] - 32);
  }
  return s;
}

std::string Trim(const std::string& s) {
  std::string::size_type b = 0;
  std::string::size_type e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' ||
                   s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
  return s.substr(b, e - b);
}

struct Field {
  std::string key;
  std::vector<std::string> values;
};

std::vector<Field> ParseFields(const std::string& block) {
  std::vector<Field> fields;
  std::vector<std::string> quoted;
  std::vector<std::string::size_type> starts;
  std::vector<std::string::size_type> ends;
  std::string::size_type pos = 0;
  while (pos < block.size()) {
    const std::string::size_type open = block.find('"', pos);
    if (open == std::string::npos) break;
    const std::string::size_type close = block.find('"', open + 1);
    if (close == std::string::npos) break;
    quoted.push_back(block.substr(open + 1, close - open - 1));
    starts.push_back(open);
    ends.push_back(close);
    pos = close + 1;
  }
  const std::size_t count = quoted.size();
  std::size_t i = 0;
  while (i + 1 < count) {
    const std::string between =
        block.substr(ends[i] + 1, starts[i + 1] - ends[i] - 1);
    if (between.find(':') == std::string::npos) { ++i; continue; }
    Field field;
    field.key = Trim(quoted[i]);
    field.values.push_back(quoted[i + 1]);
    std::size_t j = i + 2;
    while (j < count) {
      const std::string sep =
          block.substr(ends[j - 1] + 1, starts[j] - ends[j - 1] - 1);
      if (sep.find(':') != std::string::npos ||
          sep.find(',') == std::string::npos) break;
      field.values.push_back(quoted[j]);
      ++j;
    }
    fields.push_back(field);
    i = j;
  }
  return fields;
}

}

std::vector<CreditEntry> ParseCreditList(const std::string& text) {
  std::vector<CreditEntry> entries;
  std::string::size_type pos = 0;
  while (pos < text.size()) {
    const std::string::size_type open = text.find('{', pos);
    if (open == std::string::npos) break;
    const std::string::size_type close = text.find('}', open + 1);
    if (close == std::string::npos) break;
    const std::string block = text.substr(open + 1, close - open - 1);
    const std::vector<Field> fields = ParseFields(block);
    CreditEntry entry;
    bool has_username = false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
      const std::string& key = fields[i].key;
      const std::vector<std::string>& values = fields[i].values;
      if (key == "username" && !values.empty()) {
        entry.username = values[0];
        has_username = true;
      } else if (key == "avatar" && !values.empty()) {
        entry.avatar = values[0];
      } else if (key == "content" && !values.empty()) {
        entry.content = values[0];
      } else if (key == "url_name") {
        entry.url_names = values;
      } else if (key == "url_link") {
        entry.url_links = values;
      } else if (key.compare(0, 9, "username.") == 0 && !values.empty() &&
                 IsLanguageTag(key.substr(9))) {
        entry.localized_usernames.push_back(
            std::make_pair(key.substr(9), values[0]));
      } else if (key.compare(0, 8, "content.") == 0 && !values.empty() &&
                 IsLanguageTag(key.substr(8))) {
        entry.localized_contents.push_back(
            std::make_pair(key.substr(8), values[0]));
      }
    }
    if (has_username) entries.push_back(entry);
    pos = close + 1;
  }
  return entries;
}

bool LoadCreditList(const std::string& path, std::vector<CreditEntry>* out,
                    std::string* error) {
  if (out == 0) return false;
  std::string text;
  if (!ReadEmbeddedTextByName(path, &text)) {
    if (!ReadTextFile(path, &text, error)) return false;
  }
  std::string cleaned;
  std::string::size_type line_start = 0;
  while (line_start <= text.size()) {
    const std::string::size_type line_end = text.find('\n', line_start);
    const std::string line = text.substr(
        line_start, line_end == std::string::npos ? std::string::npos
                                                 : line_end - line_start);
    if (Trim(line).compare(0, 1, "#") != 0) cleaned += line + "\n";
    if (line_end == std::string::npos) break;
    line_start = line_end + 1;
  }
  *out = ParseCreditList(cleaned);
  return true;
}

namespace {

std::string LocalizedOrDefault(
    const std::vector<std::pair<std::string, std::string> >& overrides,
    const std::string& language, const std::string& fallback) {
  const std::string wanted = UpperAscii(language);
  for (std::size_t i = 0; i < overrides.size(); ++i) {
    if (UpperAscii(overrides[i].first) == wanted) return overrides[i].second;
  }
  return fallback;
}

}

std::string CreditDisplayName(const CreditEntry& entry,
                              const std::string& language) {
  return LocalizedOrDefault(entry.localized_usernames, language,
                            entry.username);
}

std::string CreditDisplayContent(const CreditEntry& entry,
                                 const std::string& language) {
  return LocalizedOrDefault(entry.localized_contents, language,
                            entry.content);
}

namespace {

typedef int(WINAPI* FnCompareStringEx)(const wchar_t*, DWORD, const wchar_t*,
                                       int, const wchar_t*, int, void*, void*,
                                       void*);
typedef int(WINAPI* FnGetUserDefaultLocaleName)(wchar_t*, int);

// LOCALE_NAME_USER_DEFAULT; resolved at runtime so Win2000/XP keep using LCIDs.
const wchar_t kUserDefaultLocaleName[] = L"!x-sys-default-locale";

struct Collation {
  std::wstring locale;
  LCID lcid;
  FnCompareStringEx compare_ex;
};

// Never request an alternate-sort LCID (e.g. bopomofo) explicitly: XP can stall
// while loading that sort table. The OS default locale already carries the user's
// preferred sort method (stroke order on zh-TW, pinyin on zh-CN).
Collation MakeCollation(const std::string& language) {
  HMODULE kernel = ::GetModuleHandleW(L"kernel32.dll");
  FnCompareStringEx compare_ex = kernel
      ? reinterpret_cast<FnCompareStringEx>(
            ::GetProcAddress(kernel, "CompareStringEx")) : 0;
  Collation c;
  c.compare_ex = compare_ex;
  c.lcid = ::GetUserDefaultLCID();
  if (!compare_ex) return c;
  FnGetUserDefaultLocaleName get_name =
      reinterpret_cast<FnGetUserDefaultLocaleName>(
          ::GetProcAddress(kernel, "GetUserDefaultLocaleName"));
  wchar_t user_name[85] = {0};
  const bool same = get_name && get_name(user_name, 85) > 0 &&
      UpperAscii(WideToUtf8(user_name)) == UpperAscii(language);
  c.locale = same ? kUserDefaultLocaleName : Utf8ToWide(language);
  return c;
}

struct CreditLess {
  Collation collation;
  const std::string* language;

  bool operator()(const CreditEntry& a, const CreditEntry& b) const {
    const std::wstring left =
        Utf8ToWide(CreditDisplayName(a, *language));
    const std::wstring right =
        Utf8ToWide(CreditDisplayName(b, *language));
    const int result = collation.compare_ex
        ? collation.compare_ex(collation.locale.c_str(), NORM_IGNORECASE,
                               left.c_str(), -1, right.c_str(), -1, 0, 0, 0)
        : ::CompareStringW(collation.lcid, NORM_IGNORECASE,
                           left.c_str(), -1, right.c_str(), -1);
    if (result == CSTR_LESS_THAN) return true;
    if (result == CSTR_EQUAL || result == CSTR_GREATER_THAN) return false;
    return left < right;  // Comparison failed; keep a deterministic order.
  }
};

}

void SortCreditList(std::vector<CreditEntry>* entries,
                    const std::string& language) {
  if (!entries || entries->size() < 2) return;
  CreditLess less = {MakeCollation(language), &language};
  std::stable_sort(entries->begin(), entries->end(), less);
}

}
