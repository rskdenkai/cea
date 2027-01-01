#include "locale.h"

#include "embedded_assets.h"
#include "text_io.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace cea {
namespace {

void AppendUtf8(unsigned int cp, std::string* out) {
  if (cp <= 0x7F) {
    out->push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

bool Hex4(const std::string& s, std::size_t pos, unsigned int* value) {
  if (pos + 4 > s.size()) return false;
  unsigned int v = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    const char c = s[pos + i];
    v <<= 4;
    if (c >= '0' && c <= '9')      v |= static_cast<unsigned int>(c - '0');
    else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned int>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned int>(c - 'A' + 10);
    else return false;
  }
  *value = v;
  return true;
}

bool IsSpace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void SkipSpace(const std::string& s, std::size_t* pos) {
  for (;;) {
    while (*pos < s.size() && IsSpace(s[*pos])) ++(*pos);
    if (*pos + 1 < s.size() && s[*pos] == '/' && s[*pos + 1] == '/') {
      while (*pos < s.size() && s[*pos] != '\n' && s[*pos] != '\r') ++(*pos);
      continue;
    }
    /* Language files use a block header for translator notes; line comments
       are still accepted so older exports keep working. */
    if (*pos + 1 < s.size() && s[*pos] == '/' && s[*pos + 1] == '*') {
      *pos += 2;
      while (*pos + 1 < s.size() &&
             !(s[*pos] == '*' && s[*pos + 1] == '/')) ++(*pos);
      *pos = (*pos + 1 < s.size()) ? *pos + 2 : s.size();
      continue;
    }
    break;
  }
}

bool ReadString(const std::string& s, std::size_t* pos, std::string* out) {
  if (*pos >= s.size() || s[*pos] != '"') return false;
  ++(*pos);
  out->clear();
  while (*pos < s.size()) {
    const char c = s[*pos];
    if (c == '"') {
      ++(*pos);
      return true;
    }
    if (c != '\\') {
      out->push_back(c);
      ++(*pos);
      continue;
    }
    ++(*pos);
    if (*pos >= s.size()) return false;
    const char e = s[*pos];
    ++(*pos);
    switch (e) {
      case '"':  out->push_back('"');  break;
      case '\\': out->push_back('\\'); break;
      case '/':  out->push_back('/');  break;
      case 'b':  out->push_back('\b'); break;
      case 'f':  out->push_back('\f'); break;
      case 'n':  out->push_back('\n'); break;
      case 'r':  out->push_back('\r'); break;
      case 't':  out->push_back('\t'); break;
      case 'u': {
        unsigned int cp = 0;
        if (!Hex4(s, *pos, &cp)) return false;
        *pos += 4;
        // Surrogate pair: high 0xD800~0xDBFF must be followed by \uDC00~\uDFFF.
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          if (*pos + 6 > s.size() || s[*pos] != '\\' || s[*pos + 1] != 'u') return false;
          unsigned int low = 0;
          if (!Hex4(s, *pos + 2, &low)) return false;
          if (low < 0xDC00 || low > 0xDFFF) return false;
          *pos += 6;
          cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
        }
        AppendUtf8(cp, out);
        break;
      }
      default: return false;
    }
  }
  return false;
}

std::string ReplaceAll(const std::string& text, const std::string& from,
                       const std::string& to) {
  std::string result;
  result.reserve(text.size());
  std::size_t cursor = 0;
  for (;;) {
    const std::string::size_type hit = text.find(from, cursor);
    if (hit == std::string::npos) {
      result.append(text, cursor, std::string::npos);
      return result;
    }
    result.append(text, cursor, hit - cursor);
    result.append(to);
    cursor = hit + from.size();
  }
}

}

LocaleTable::LocaleTable() {}

bool LocaleTable::LoadFromFile(const std::string& path, std::string* error) {
  std::string json;
  std::string file_error;
  bool loaded = false;
  if (ExternalLocaleEnabled() && ReadTextFile(path, &json, &file_error)) {
    loaded = LoadFromString(json, error);
  } else {
    if (!ReadEmbeddedTextByName(path, &json)) {
      if (error) *error = file_error.empty() ? "language asset missing" : file_error;
      return false;
    }
    loaded = LoadFromString(json, error);
  }
  if (loaded && path.find("en-US.json") == std::string::npos) {
    std::string english;
    LocaleTable base;
    if (ReadEmbeddedTextByName("en-US.json", &english) &&
        base.LoadFromString(english, nullptr)) {
      FillMissingFrom(base);
    }
  }
  return loaded;
}

bool LocaleTable::LoadFromString(const std::string& json, std::string* error) {
  std::map<std::string, std::string> parsed;
  std::size_t pos = 0;
  SkipSpace(json, &pos);
  if (pos >= json.size() || json[pos] != '{') {
    if (error) *error = "expected '{'";
    return false;
  }
  ++pos;
  SkipSpace(json, &pos);
  if (pos < json.size() && json[pos] == '}') {
    entries_.swap(parsed);
    return true;
  }

  for (;;) {
    SkipSpace(json, &pos);
    std::string key;
    if (!ReadString(json, &pos, &key)) {
      if (error) *error = "invalid string key";
      return false;
    }
    SkipSpace(json, &pos);
    if (pos >= json.size() || json[pos] != ':') {
      if (error) *error = "expected ':'";
      return false;
    }
    ++pos;
    SkipSpace(json, &pos);
    std::string value;
    if (!ReadString(json, &pos, &value)) {
      if (error) *error = "invalid string value for key: " + key;
      return false;
    }
    parsed[key] = value;
    SkipSpace(json, &pos);
    if (pos >= json.size()) {
      if (error) *error = "unexpected end of object";
      return false;
    }
    if (json[pos] == '}') {
      entries_.swap(parsed);
      return true;
    }
    if (json[pos] != ',') {
      if (error) *error = "expected ',' or '}'";
      return false;
    }
    ++pos;
  }
}

bool LocaleTable::Has(const char* key) const {
  if (key == 0) return false;
  return entries_.find(key) != entries_.end();
}

std::string LocaleTable::Get(const char* key) const {
  if (key == 0) return std::string();
  const std::map<std::string, std::string>::const_iterator it = entries_.find(key);
  return it == entries_.end() ? std::string() : it->second;
}

void LocaleTable::FillMissingFrom(const LocaleTable& fallback) {
  for (std::map<std::string, std::string>::const_iterator it =
           fallback.entries_.begin(); it != fallback.entries_.end(); ++it) {
    std::map<std::string, std::string>::iterator target =
        entries_.find(it->first);
    if (target == entries_.end() || target->second.empty())
      entries_[it->first] = it->second;
  }
}

void LocaleTable::StripAccelerators() {
  for (std::map<std::string, std::string>::iterator it = entries_.begin();
       it != entries_.end(); ++it) {
    const std::string& text = it->second;
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
      if (text[i] != '&') { out += text[i]; continue; }
      if (i + 1 < text.size() && text[i + 1] == '&') {
        out += '&';
        ++i;
      }
    }
    it->second.swap(out);
  }
}

namespace {

std::string JsonQuote(const std::string& value) {
  const char* hex = "0123456789ABCDEF";
  std::string out;
  out.reserve(value.size() + 2);
  out.push_back('"');
  for (std::size_t i = 0; i < value.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(value[i]);
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          out += "\\u00";
          out += hex[c >> 4];
          out += hex[c & 0xF];
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out.push_back('"');
  return out;
}

struct ValueRange {
  std::string key;
  std::size_t begin;
  std::size_t end;
  std::size_t comment_pos;
  bool needs_newline;
  bool replace_value;
};

/* Metadata is meant to be edited by the translator, not marked untranslated. */
bool IsMetadataKey(const std::string& key) {
  return key == "translator" || key == "language" ||
         key == "font" || key == "font-fallback";
}

/* Keep the English source readable inside a // line comment: real line breaks
   would end the comment and put the rest of the sentence into the JSON. */
std::string CommentSuffix(const std::string& english) {
  if (english.empty()) return std::string();
  std::string safe;
  safe.reserve(english.size());
  for (std::size_t i = 0; i < english.size(); ++i) {
    const char c = english[i];
    switch (c) {
      case '\n': safe += "\\n"; break;
      case '\r': safe += "\\r"; break;
      case '\t': safe += "\\t"; break;
      default:
        safe += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
  }
  return " //" + safe;
}

struct Insertion {
  std::size_t pos;
  int order;
  std::size_t erase;
  std::string text;
};

bool InsertionLess(const Insertion& a, const Insertion& b) {
  if (a.pos != b.pos) return a.pos < b.pos;
  return a.order < b.order;
}

}

bool FillLocaleFromEnglish(const std::string& json,
                           const std::string& english_json,
                           std::string* out, std::string* error) {
  LocaleTable english;
  if (!english.LoadFromString(english_json, error)) return false;
  std::vector<ValueRange> blanks;
  std::map<std::string, bool> present;
  std::size_t pos = 0, tail_pos = 1;
  SkipSpace(json, &pos);
  if (pos >= json.size() || json[pos] != '{') {
    if (error) *error = "expected '{'";
    return false;
  }
  ++pos;
  bool closed = false;
  for (;;) {
    SkipSpace(json, &pos);
    if (pos < json.size() && json[pos] == '}') { closed = true; break; }
    std::string key;
    if (!ReadString(json, &pos, &key)) {
      if (error) *error = "invalid string key";
      return false;
    }
    SkipSpace(json, &pos);
    if (pos >= json.size() || json[pos] != ':') {
      if (error) *error = "expected ':'";
      return false;
    }
    ++pos;
    SkipSpace(json, &pos);
    ValueRange range;
    range.key = key;
    range.begin = pos;
    std::string value;
    if (!ReadString(json, &pos, &value)) {
      if (error) *error = "invalid string value";
      return false;
    }
    range.end = pos;
    present[key] = true;
    const std::string english_value = english.Get(key.c_str());
    /* An unchanged English string is just as untranslated as an empty one. */
    range.replace_value = !value.empty() && !english_value.empty() &&
                          value == english_value && !IsMetadataKey(key);
    const bool blank = value.empty() || range.replace_value;
    if (blank) blanks.push_back(range);
    SkipSpace(json, &pos);
    if (pos >= json.size()) {
      if (error) *error = "unexpected end of object";
      return false;
    }
    const bool has_comma = json[pos] == ',';
    if (!has_comma && json[pos] != '}') {
      if (error) *error = "expected ',' or '}'";
      return false;
    }
    if (has_comma) ++pos;
    /* The comment goes after the comma, otherwise it would swallow it. */
    range.comment_pos = has_comma ? pos : range.end;
    bool has_line_break = has_comma && pos < json.size() &&
                          (json[pos] == '\n' || json[pos] == '\r');
    if (!has_comma) {
      for (std::size_t i = range.end; i < pos; ++i) {
        if (json[i] == '\n' || json[i] == '\r') { has_line_break = true; break; }
      }
    }
    range.needs_newline = !has_line_break;
    tail_pos = pos;
    if (blank) blanks.back() = range;
    if (!has_comma) { closed = true; break; }
  }
  if (!closed) {
    if (error) *error = "unclosed object";
    return false;
  }
  if (!out) return true;
  std::vector<Insertion> insertions;
  /* Untranslated entries stay "" and carry the English text as a line comment. */
  for (std::size_t i = 0; i < blanks.size(); ++i) {
    const std::string text = english.Get(blanks[i].key.c_str());
    if (text.empty()) continue;
    Insertion comment = {blanks[i].comment_pos, 0, 0,
                         CommentSuffix(text) +
                             (blanks[i].needs_newline ? "\n" : "")};
    insertions.push_back(comment);
    if (blanks[i].replace_value) {
      Insertion value = {blanks[i].begin, 0,
                         blanks[i].end - blanks[i].begin, "\"\""};
      insertions.push_back(value);
    }
  }
  std::string extra;
  bool first = true;
  for (std::map<std::string, std::string>::const_iterator it =
           english.Entries().begin(); it != english.Entries().end(); ++it) {
    if (it->second.empty() || present.find(it->first) != present.end()) continue;
    extra += first ? ", " : "\n, ";
    extra += JsonQuote(it->first) + ": \"\"" + CommentSuffix(it->second);
    first = false;
  }
  if (!extra.empty()) {
    Insertion ins = {tail_pos, 1, 0, extra + "\n"};
    insertions.push_back(ins);
  }
  std::sort(insertions.begin(), insertions.end(), InsertionLess);
  std::string result = json;
  for (std::size_t i = insertions.size(); i-- > 0;) {
    if (insertions[i].erase)
      result.erase(insertions[i].pos, insertions[i].erase);
    result.insert(insertions[i].pos, insertions[i].text);
  }
  *out = result;
  return true;
}

std::string LocaleTable::Format(const char* key, const std::string& arg0) const {
  return ReplaceAll(Get(key), "{0}", arg0);
}

std::string LocaleTable::Format(const char* key, const std::string& arg0,
                                const std::string& arg1) const {
  return ReplaceAll(ReplaceAll(Get(key), "{0}", arg0), "{1}", arg1);
}

}
