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
#include <map>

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

struct Value {
  std::string text;
  bool quoted;
};

struct Field {
  std::string key;
  std::vector<Value> values;
};

// Values are either "quoted strings" or bare shorthand identifiers; the
// distinction decides whether an URL is used verbatim or expanded.
std::vector<Value> ParseValues(const std::string& text) {
  std::vector<Value> values;
  std::string::size_type pos = 0;
  while (pos < text.size()) {
    while (pos < text.size() &&
           (text[pos] == ',' || text[pos] == ' ' || text[pos] == '\t' ||
            text[pos] == '\r' || text[pos] == '\n')) ++pos;
    if (pos >= text.size()) break;
    Value value;
    if (text[pos] == '"') {
      const std::string::size_type close = text.find('"', pos + 1);
      if (close == std::string::npos) break;
      value.text = text.substr(pos + 1, close - pos - 1);
      value.quoted = true;
      values.push_back(value);
      pos = close + 1;
    } else {
      std::string::size_type end = pos;
      while (end < text.size() && text[end] != ',' && text[end] != ';' &&
             text[end] != '"') ++end;
      value.text = Trim(text.substr(pos, end - pos));
      value.quoted = false;
      if (!value.text.empty()) values.push_back(value);
      pos = end;
    }
  }
  return values;
}

std::vector<Field> ParseFields(const std::string& block) {
  std::vector<Field> fields;
  std::string::size_type pos = 0;
  while (pos < block.size()) {
    const std::string::size_type end = block.find(';', pos);
    const std::string statement = block.substr(
        pos, end == std::string::npos ? std::string::npos : end - pos);
    const std::string::size_type colon = statement.find(':');
    if (colon != std::string::npos) {
      const std::string key_part = Trim(statement.substr(0, colon));
      if (key_part.size() >= 2 && key_part[0] == '"') {
        const std::string::size_type key_end = key_part.rfind('"');
        if (key_end != std::string::npos && key_end > 0) {
          Field field;
          field.key = key_part.substr(1, key_end - 1);
          field.values = ParseValues(statement.substr(colon + 1));
          if (!field.values.empty()) fields.push_back(field);
        }
      }
    }
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  return fields;
}

struct UrlShortcut {
  std::string label;
  std::string pattern;
};

typedef std::map<std::string, UrlShortcut> ShortcutMap;

// Files may declare their own shortcuts in a leading block; these defaults
// keep older lists (which use gh/yt/bl without a header) readable.
ShortcutMap DefaultShortcuts() {
  ShortcutMap map;
  UrlShortcut gh = {"GitHub", "https://github.com/*"};
  UrlShortcut bl = {"bilibili", "https://space.bilibili.com/*"};
  UrlShortcut yt = {"YouTube", "https://www.youtube.com/@*"};
  map["gh"] = gh;
  map["bl"] = bl;
  map["yt"] = yt;
  return map;
}

bool IsDefinitionBlock(const std::vector<Field>& fields) {
  if (fields.empty()) return false;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const std::string& key = fields[i].key;
    if (key == "username" || key.compare(0, 9, "username.") == 0 ||
        key == "avatar" || key == "content" ||
        key.compare(0, 8, "content.") == 0 ||
        key == "url_name" || key == "url_link") return false;
  }
  return true;
}

bool LooksLikeUrl(const std::string& text) {
  return text.find("://") != std::string::npos;
}

std::string ExpandPattern(const std::string& pattern,
                          const std::string& value) {
  const std::string::size_type star = pattern.find('*');
  if (star == std::string::npos) return value;
  return pattern.substr(0, star) + value + pattern.substr(star + 1);
}

void ResolveUrls(const std::vector<Field>& fields,
                 const ShortcutMap& shortcuts, CreditEntry* entry) {
  const Field* names = 0;
  const Field* links = 0;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (fields[i].key == "url_name") names = &fields[i];
    else if (fields[i].key == "url_link") links = &fields[i];
  }
  if (!names || !links) return;
  const std::size_t count = names->values.size() < links->values.size()
      ? names->values.size() : links->values.size();
  for (std::size_t i = 0; i < count; ++i) {
    const Value& name = names->values[i];
    const std::string& link = links->values[i].text;
    std::string label = name.text;
    std::string url = link;
    if (!name.quoted) {
      const ShortcutMap::const_iterator found = shortcuts.find(name.text);
      if (found != shortcuts.end()) {
        label = found->second.label;
        if (!LooksLikeUrl(link))
          url = ExpandPattern(found->second.pattern, link);
      }
    }
    entry->url_names.push_back(label);
    entry->url_links.push_back(url);
  }
}

}  // namespace

std::vector<CreditEntry> ParseCreditList(const std::string& text) {
  std::vector<CreditEntry> entries;
  ShortcutMap shortcuts = DefaultShortcuts();
  std::string::size_type pos = 0;
  while (pos < text.size()) {
    const std::string::size_type open = text.find('{', pos);
    if (open == std::string::npos) break;
    const std::string::size_type close = text.find('}', open + 1);
    if (close == std::string::npos) break;
    const std::string block = text.substr(open + 1, close - open - 1);
    const std::vector<Field> fields = ParseFields(block);
    if (IsDefinitionBlock(fields)) {
      for (std::size_t i = 0; i < fields.size(); ++i) {
        if (fields[i].values.size() < 2) continue;
        UrlShortcut shortcut = {fields[i].values[0].text,
                                fields[i].values[1].text};
        shortcuts[fields[i].key] = shortcut;
      }
      pos = close + 1;
      continue;
    }
    CreditEntry entry;
    bool has_username = false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
      const std::string& key = fields[i].key;
      const std::vector<Value>& values = fields[i].values;
      if (key == "username" && !values.empty()) {
        entry.username = values[0].text;
        has_username = true;
      } else if (key == "avatar" && !values.empty()) {
        entry.avatar = values[0].text;
      } else if (key == "content" && !values.empty()) {
        entry.content = values[0].text;
      } else if (key.compare(0, 9, "username.") == 0 && !values.empty() &&
                 IsLanguageTag(key.substr(9))) {
        entry.localized_usernames.push_back(
            std::make_pair(key.substr(9), values[0].text));
      } else if (key.compare(0, 8, "content.") == 0 && !values.empty() &&
                 IsLanguageTag(key.substr(8))) {
        entry.localized_contents.push_back(
            std::make_pair(key.substr(8), values[0].text));
      }
    }
    if (has_username) {
      ResolveUrls(fields, shortcuts, &entry);
      entries.push_back(entry);
    }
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
