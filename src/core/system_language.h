#ifndef CEA_CORE_SYSTEM_LANGUAGE_H
#define CEA_CORE_SYSTEM_LANGUAGE_H

#include <string>

namespace cea {

std::string SystemLanguageCode();

// Font resolution follows Microsoft's "International fonts" guidance: the
// locale UI font is the primary face, and the Western face is the fallback.
// `preferred` comes from the language file's "font" key; when it is absent or
// not installed we fall back to the documented per-language family chain.
// An empty result means "keep the OS default" (XamlAutoFontFamily on WinUI,
// DEFAULT_GUI_FONT on classic systems).
std::wstring UiFontFace(const std::string& language,
                        const std::string& preferred = std::string());

// XAML FontFamily accepts a comma-separated fallback list
// ("fontFamilyName[,fallbackFontFamilyName]*", per WinUI 3 docs). GDI has no
// equivalent: missing glyphs are covered by system font linking
// (HKLM\...\FontLink\SystemLink), so only the primary face is used there.
std::string UiFontFamilyList(const std::string& language,
                             const std::string& preferred,
                             const std::string& fallback);

}

#endif
