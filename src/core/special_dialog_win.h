#ifndef CEA_CORE_SPECIAL_DIALOG_WIN_H
#define CEA_CORE_SPECIAL_DIALOG_WIN_H

#include "config.h"
#include "locale.h"
#include "os_version.h"
#include "status.h"

#include <string>
#include <vector>

namespace cea {

std::vector<std::string> AvailableSpecialTypes(const OsVersion& version);
const char* SpecialTypeLabelKey(const std::string& type);

const char* const* SpecialBsodColorIds();
int SpecialBsodColorCount();
const char* SpecialBsodColorLabelKey(const std::string& id);
unsigned int SpecialBsodColorRef(const std::string& id,
                                 const std::string& custom_hex);

std::string SpecialOptionDefault(const LocaleTable& table, int index,
                                 const std::string& type = std::string());

const char* DefaultBsodText();

// WerFault.exe owns both the "stopped working" and "not responding" dialogs.
std::string DefaultSpecialTitleIcon();

Status ShowSpecialDialog(const AppConfig& config, const LocaleTable& table,
                         void* parent_hwnd, const OsVersion& version,
                         std::string* diagnostic);

}

#endif
