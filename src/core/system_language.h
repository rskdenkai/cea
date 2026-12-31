#ifndef CEA_CORE_SYSTEM_LANGUAGE_H
#define CEA_CORE_SYSTEM_LANGUAGE_H

#include <string>

namespace cea {

std::string SystemLanguageCode();

// Right-to-left locales are queried from NLS (LOCALE_IREADINGLAYOUT and
// LOCALE_SSCRIPTS) so script-tagged names such as ku-Arab or ff-Adlm work.
// A static language/script table is only used when GetLocaleInfoEx is missing
// (Windows 2000/XP) or the name is unknown to NLS.
// "auto" or an empty code checks the user's default UI language.
bool IsRtlLanguage(const std::string& code);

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
