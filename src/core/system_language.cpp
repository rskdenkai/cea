#include "system_language.h"

#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cctype>
#include <vector>

namespace cea {
namespace {

/*
 EnumFontFamiliesExW with a face name filters to that family; the callback
 fires once per style. Must be CALLBACK (stdcall) on the x86 toolchain.
*/
int CALLBACK FontFaceProbe(const LOGFONTW*, const TEXTMETRICW*, DWORD,
                           LPARAM data) {
  *reinterpret_cast<bool*>(data) = true;
  return 0;
}

bool HasFontFace(const wchar_t* face) {
  if (!face || !face[0]) return false;
  HDC dc = ::GetDC(0);
  if (!dc) return false;
  LOGFONTW lf;
  ZeroMemory(&lf, sizeof(lf));
  lf.lfCharSet = DEFAULT_CHARSET;
  std::size_t i = 0;
  for (; i + 1 < LF_FACESIZE && face[i]; ++i) lf.lfFaceName[i] = face[i];
  lf.lfFaceName[i] = L'\0';
  bool found = false;
  ::EnumFontFamiliesExW(dc, &lf, &FontFaceProbe,
                        reinterpret_cast<LPARAM>(&found), 0);
  ::ReleaseDC(0, dc);
  return found;
}

std::wstring FirstInstalledFace(const wchar_t* const* faces) {
  for (std::size_t i = 0; faces[i]; ++i) {
    if (HasFontFace(faces[i])) return std::wstring(faces[i]);
  }
  return std::wstring();
}

const char* const kRtlScripts[] = {
    "Arab", "Hebr", "Syrc", "Nkoo", "Thaa", "Adlm", "Mand", "Mend",
    "Phnx", "Samr", "Nbat", "Palm", "Armi", "Prti", "Phli", "Elym",
    "Chor", "Yezi", "Ougr", "Rohg", "Sogd", "Khar", "Lydi", "Hatran",
    0};
const char* const kRtlLanguages[] = {
    "ar", "he", "iw", "fa", "ur", "ps", "sd", "ug", "yi", "dv", "syr",
    "nqo", "ckb", "qps", 0};

std::string LowerAscii(const std::string& s) {
  std::string out = s;
  for (std::size_t i = 0; i < out.size(); ++i) {
    if (out[i] >= 'A' && out[i] <= 'Z')
      out[i] = static_cast<char>(out[i] - 'A' + 'a');
  }
  return out;
}

bool EqualsNoCase(const std::string& a, const char* b) {
  std::size_t i = 0;
  for (; i < a.size() && b[i]; ++i) {
    char c = b[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    char d = a[i];
    if (d >= 'A' && d <= 'Z') d = static_cast<char>(d - 'A' + 'a');
    if (d != c) return false;
  }
  return i == a.size() && b[i] == 0;
}

bool InTable(const std::string& token, const char* const* table) {
  for (std::size_t i = 0; table[i]; ++i)
    if (EqualsNoCase(token, table[i])) return true;
  return false;
}

std::vector<std::string> Tokenize(const std::string& code) {
  std::vector<std::string> out;
  std::string cur;
  const std::string lower = LowerAscii(code);
  for (std::size_t i = 0; i < lower.size(); ++i) {
    if (lower[i] == '-' || lower[i] == '_') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
    } else {
      cur += lower[i];
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

bool TableRtl(const std::string& code) {
  const std::vector<std::string> tokens = Tokenize(code);
  if (tokens.empty()) return false;
  if (InTable(tokens[0], kRtlLanguages)) return true;
  for (std::size_t i = 1; i < tokens.size(); ++i)
    if (InTable(tokens[i], kRtlScripts)) return true;
  return false;
}

typedef int(WINAPI* GetLocaleInfoExFn)(const wchar_t*, unsigned long,
                                       wchar_t*, int);

GetLocaleInfoExFn NlsLocaleInfoEx() {
  HMODULE kernel = ::GetModuleHandleW(L"kernel32.dll");
  if (!kernel) return 0;
  return reinterpret_cast<GetLocaleInfoExFn>(
      ::GetProcAddress(kernel, "GetLocaleInfoEx"));
}

bool NlsRtl(GetLocaleInfoExFn fn, const wchar_t* name) {
  wchar_t buf[160] = {0};
  bool rtl = fn(name, 0x00000070, buf, 160) != 0 && buf[0] == L'1';
  buf[0] = 0;
  if (!rtl && fn(name, 0x0000006C, buf, 160) != 0) {
    std::string scripts = WideToUtf8(std::wstring(buf));
    std::size_t begin = 0;
    while (begin < scripts.size()) {
      const std::size_t end = scripts.find(';', begin);
      const std::string token =
          scripts.substr(begin, end == std::string::npos ? end : end - begin);
      if (!token.empty() && InTable(token, kRtlScripts)) return true;
      if (end == std::string::npos) break;
      begin = end + 1;
    }
  }
  return rtl;
}

}

bool IsRtlLanguage(const std::string& code) {
  const bool system = code.empty() || code == "auto";
  const std::wstring name = Utf8ToWide(code);
  const GetLocaleInfoExFn fn = NlsLocaleInfoEx();
  if (fn) {
    /*
     Auto follows the user's default UI language, not the thread locale.
     LOCALE_NAME_USER_DEFAULT is L"!"; the macro needs _WIN32_WINNT >= 0x600.
    */
    const wchar_t* locale = system ? L"!" : name.c_str();
    if (NlsRtl(fn, locale)) return true;
    if (!system && fn(locale, 0x0000005C /* LOCALE_SNAME */, 0, 0) != 0)
      return false;
  }
  if (system) {
    wchar_t iso[16] = {0};
    if (::GetLocaleInfoW(LOCALE_USER_DEFAULT, 0x00000059 /* LOCALE_SISO639LANGNAME */,
                         iso, 16) != 0)
      return TableRtl(WideToUtf8(std::wstring(iso)));
    return false;
  }
  return TableRtl(code);
}

std::string SystemLanguageCode() {
  const LANGID lang = ::GetUserDefaultUILanguage();
  const WORD primary = PRIMARYLANGID(lang);
  const WORD sub = SUBLANGID(lang);
  if (primary == LANG_CHINESE) {
    if (sub == SUBLANG_CHINESE_SIMPLIFIED ||
        sub == SUBLANG_CHINESE_SINGAPORE) return "zh-CN";
    return "zh-TW";
  }
  return "en-US";
}

std::wstring UiFontFace(const std::string& language,
                        const std::string& preferred) {
  if (!preferred.empty()) {
    const std::wstring wide = Utf8ToWide(preferred);
    if (HasFontFace(wide.c_str())) return wide;
  }
  const std::string code =
      language.empty() || language == "auto" ? SystemLanguageCode() : language;
  static const wchar_t* const kSimplified[] = {
      L"Microsoft YaHei UI", L"Microsoft YaHei", 0};
  static const wchar_t* const kTraditional[] = {
      L"Microsoft JhengHei UI", L"Microsoft JhengHei", 0};
  static const wchar_t* const kJapanese[] = {
      L"Yu Gothic UI", L"Yu Gothic", L"Meiryo UI", L"Meiryo", 0};
  static const wchar_t* const kKorean[] = {L"Malgun Gothic", 0};
  const wchar_t* const* chain = 0;
  if (code == "zh-CN" || code == "zh-SG" || code == "zh-Hans") {
    chain = kSimplified;
  } else if (code == "zh-TW" || code == "zh-HK" || code == "zh-MO" ||
             code == "zh-Hant") {
    chain = kTraditional;
  } else if (code == "ja-JP") {
    chain = kJapanese;
  } else if (code == "ko-KR") {
    chain = kKorean;
  }
  return chain ? FirstInstalledFace(chain) : std::wstring();
}

std::string UiFontFamilyList(const std::string& language,
                             const std::string& preferred,
                             const std::string& fallback) {
  const std::wstring primary = UiFontFace(language, preferred);
  const std::wstring western = Utf8ToWide(fallback);
  if (primary.empty()) return WideToUtf8(western);
  const std::string face = WideToUtf8(primary);
  if (fallback.empty() || western == primary ||
      (!preferred.empty() && fallback == preferred)) return face;
  return face + ", " + fallback;
}

}
