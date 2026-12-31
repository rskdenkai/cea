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

std::wstring UiFontFace(const std::string& language,
                        const std::string& preferred = std::string());

std::string UiFontFamilyList(const std::string& language,
                             const std::string& preferred,
                             const std::string& fallback);

}

#endif
