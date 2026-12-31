#include "system_language.h"

#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {
namespace {

// EnumFontFamiliesExW with a face name filters to that family; the callback
// fires once per style. Must be CALLBACK (stdcall) on the x86 toolchain.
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

}  // namespace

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
  // en-US and unknown codes keep the OS default (Segoe UI / DEFAULT_GUI_FONT).
  return chain ? FirstInstalledFace(chain) : std::wstring();
}

std::string UiFontFamilyList(const std::string& language,
                             const std::string& preferred,
                             const std::string& fallback) {
  const std::wstring primary = UiFontFace(language, preferred);
  const std::wstring western = Utf8ToWide(fallback);
  if (primary.empty()) return WideToUtf8(western);
  const std::string face = WideToUtf8(primary);
  // Never repeat the same face; XAML would just try it twice.
  if (fallback.empty() || western == primary ||
      (!preferred.empty() && fallback == preferred)) return face;
  // Microsoft.UI.Xaml.Media.FontFamily: comma-separated fallback chain. The
  // locale UI font already covers Latin glyphs; Segoe UI (or another Western
  // face from the language file) supplies symbols and rare characters.
  return face + ", " + fallback;
}

}
