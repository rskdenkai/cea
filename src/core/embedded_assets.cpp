#include "embedded_assets.h"

#include "../../resources/asset_ids.h"
#include "../../resources/asset_table.h"
#include "locale.h"
#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace cea {
namespace {

struct AssetName {
  unsigned int id;
  const char* name;
};

#define CEA_ASSET_ROW(id, name) {id, name},
const AssetName kAssets[] = {
    CEA_ASSET_TABLE(CEA_ASSET_ROW)
};
#undef CEA_ASSET_ROW

std::string BaseName(const std::string& path) {
  const std::string::size_type slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsAlpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

std::string ReadExternalLocale(const std::string& root,
                               const std::string& code) {
  if (root.empty() || code.empty()) {
    return std::string();
  }
  std::string text, error;
  if (!ReadTextFile(JoinPath(root, code + ".json"), &text, &error)) {
    return std::string();
  }
  return text;
}

struct NamedCode {
  std::string name;
  std::string code;
};

bool NamedCodeLess(const NamedCode& a, const NamedCode& b) {
  if (a.name != b.name) return a.name < b.name;
  return a.code < b.code;
}

std::vector<std::string> SortByDisplayName(
    const std::vector<std::string>& codes, const std::string& external_root) {
  std::vector<NamedCode> named;
  named.reserve(codes.size());
  for (std::size_t i = 0; i < codes.size(); ++i) {
    NamedCode entry = {LocaleDisplayName(codes[i], external_root), codes[i]};
    named.push_back(entry);
  }
  std::sort(named.begin(), named.end(), NamedCodeLess);
  std::vector<std::string> sorted;
  sorted.reserve(named.size());
  for (std::size_t i = 0; i < named.size(); ++i)
    sorted.push_back(named[i].code);
  return sorted;
}

}

VersionChannel EmbeddedVersionChannel() {
  const std::string version = EmbeddedVersion();
  if (version.empty() || !IsAlpha(version[version.size() - 1])) {
    return kVersionRelease;
  }
  for (std::size_t i = 0; i + 1 < version.size(); ++i) {
    if (!IsDigit(version[i]) && version[i] != '.') return kVersionRelease;
  }
  const char tag = version[version.size() - 1];
  if (tag == 'a' || tag == 'A') return kVersionAlpha;
  if (tag == 'b' || tag == 'B') return kVersionBeta;
  return kVersionRelease;
}

bool ExternalLocaleEnabled() {
  return true;
}

unsigned int EmbeddedAssetId(const std::string& name) {
  const std::string base = BaseName(name);
  for (std::size_t i = 0; i < sizeof(kAssets) / sizeof(kAssets[0]); ++i) {
    if (base == kAssets[i].name) return kAssets[i].id;
  }
  return 0;
}

std::string EmbeddedVersion() {
  std::string text;
  if (!ReadEmbeddedText(CEA_RES_VERSION, &text)) return std::string();
  if (text.size() >= 3 &&
      static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.erase(0, 3);
  }
  const std::string::size_type begin = text.find_first_not_of(" \t\r\n");
  const std::string::size_type end = text.find_last_not_of(" \t\r\n");
  if (begin == std::string::npos) return std::string();
  return text.substr(begin, end - begin + 1);
}

std::vector<std::string> EmbeddedLocaleCodes() {
  std::vector<std::string> codes;
  for (std::size_t i = 0; i < sizeof(kAssets) / sizeof(kAssets[0]); ++i) {
    const std::string name = kAssets[i].name;
    const std::string::size_type dot = name.rfind('.');
    if (dot == std::string::npos || name.substr(dot) != ".json") continue;
    if (!::FindResourceW(nullptr, MAKEINTRESOURCEW(kAssets[i].id),
                         RT_RCDATA)) continue;
    codes.push_back(name.substr(0, dot));
  }
  std::sort(codes.begin(), codes.end());
  codes.erase(std::unique(codes.begin(), codes.end()), codes.end());
  return codes;
}

std::vector<std::string> AvailableLocaleCodes(const std::string& external_root) {
  std::vector<std::string> codes = EmbeddedLocaleCodes();
  if (ExternalLocaleEnabled() && !external_root.empty()) {
    WIN32_FIND_DATAW data;
    ZeroMemory(&data, sizeof(data));
    const std::wstring pattern =
        Utf8ToWide(JoinPath(external_root, "*.json"));
    const HANDLE find = ::FindFirstFileW(pattern.c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
      do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string name = WideToUtf8(data.cFileName);
        const std::string::size_type dot = name.rfind('.');
        if (dot == std::string::npos || name.substr(dot) != ".json") continue;
        codes.push_back(name.substr(0, dot));
      } while (::FindNextFileW(find, &data));
      ::FindClose(find);
    }
  }
  std::sort(codes.begin(), codes.end());
  codes.erase(std::unique(codes.begin(), codes.end()), codes.end());
  return SortByDisplayName(codes, external_root);
}

bool ReadEmbeddedAsset(unsigned int id, std::vector<unsigned char>* out) {
  if (out == 0 || id == 0) return false;
  const HRSRC found =
      ::FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
  if (!found) return false;
  const DWORD size = ::SizeofResource(nullptr, found);
  const HGLOBAL loaded = ::LoadResource(nullptr, found);
  if (!loaded || size == 0) return false;
  const void* data = ::LockResource(loaded);
  if (!data) return false;
  const unsigned char* bytes = static_cast<const unsigned char*>(data);
  out->assign(bytes, bytes + size);
  return true;
}

bool ReadEmbeddedText(unsigned int id, std::string* out) {
  if (out == 0) return false;
  std::vector<unsigned char> bytes;
  if (!ReadEmbeddedAsset(id, &bytes)) return false;
  out->assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  return true;
}

bool ReadEmbeddedAssetByName(const std::string& path,
                             std::vector<unsigned char>* out) {
  return ReadEmbeddedAsset(EmbeddedAssetId(path), out);
}

bool ReadEmbeddedTextByName(const std::string& path, std::string* out) {
  return ReadEmbeddedText(EmbeddedAssetId(path), out);
}

std::vector<std::string> ExportableLocaleCodes(
    const std::string& external_root) {
  const std::vector<std::string> all = AvailableLocaleCodes(external_root);
  std::vector<std::string> codes;
  codes.push_back("en-US");
  for (std::size_t i = 0; i < all.size(); ++i) {
    if (all[i] == "en-US") continue;
    std::string head = all[i].substr(0, 3);
    for (std::size_t j = 0; j < head.size(); ++j) {
      if (head[j] >= 'A' && head[j] <= 'Z')
        head[j] = static_cast<char>(head[j] - 'A' + 'a');
    }
    if (head == "zh-") continue;
    codes.push_back(all[i]);
  }
  return codes;
}

bool ExportLocaleFile(const std::string& root, const std::string& code,
                       std::string* out_path, std::string* error) {
  if (root.empty()) {
    if (error) *error = "empty locale root";
    return false;
  }
  const std::vector<std::string> allowed = ExportableLocaleCodes(root);
  if (std::find(allowed.begin(), allowed.end(), code) == allowed.end()) {
    if (error) *error = code;
    return false;
  }
  if (!::CreateDirectoryW(Utf8ToWide(root).c_str(), 0) &&
      ::GetLastError() != ERROR_ALREADY_EXISTS) {
    if (error) *error = root;
    return false;
  }
  const std::string target = JoinPath(root, code + ".json");
  if (out_path) *out_path = target;
  std::string existing, ignored;
  if (ReadTextFile(target, &existing, &ignored)) return true;
  std::string english;
  if (!ReadEmbeddedTextByName("en-US.json", &english)) {
    if (error) *error = "en-US.json";
    return false;
  }
  std::string text = english;
  if (code != "en-US") {
    std::string source;
    if (!ReadEmbeddedTextByName(code + ".json", &source)) source = english;
    if (!FillLocaleFromEnglish(source, english, &text, error)) return false;
  }
  /* Translator notes live in their own note.txt asset so the shipped locale
     files stay pure JSON. Only the exported copy gets a block-comment header;
     LocaleTable::SkipSpace already skips such headers before the object. */
  std::string note;
  if (ReadEmbeddedTextByName("note.txt", &note)) {
    if (note.size() >= 3 &&
        static_cast<unsigned char>(note[0]) == 0xEF &&
        static_cast<unsigned char>(note[1]) == 0xBB &&
        static_cast<unsigned char>(note[2]) == 0xBF) {
      note.erase(0, 3);
    }
    const std::string::size_type end = note.find_last_not_of(" \t\r\n");
    if (end == std::string::npos) note.clear();
    else note.erase(end + 1);
    if (!note.empty()) text = "/*\n" + note + "\n*/\n" + text;
  }
  return WriteTextFile(target, text, error);
}

std::string LocaleDisplayName(const std::string& code) {
  return LocaleDisplayName(code, std::string());
}

std::string LocaleDisplayName(const std::string& code,
                              const std::string& external_root) {
  std::string error;
  const std::string loose = ReadExternalLocale(external_root, code);
  if (!loose.empty()) {
    LocaleTable table;
    if (table.LoadFromString(loose, &error)) {
      const std::string name = table.Get("language");
      if (!name.empty()) return name;
    }
  }
  std::string text;
  if (!ReadEmbeddedTextByName(code + ".json", &text)) return code;
  LocaleTable table;
  if (!table.LoadFromString(text, &error)) return code;
  const std::string name = table.Get("language");
  return name.empty() ? code : name;
}

}
