#ifndef CEA_CORE_DIALOG_API_WIN_H
#define CEA_CORE_DIALOG_API_WIN_H

#include "locale.h"
#include "os_version.h"
#include "status.h"
#include "ui_models.h"

#include <string>
#include <vector>

namespace cea {

const std::vector<std::string>& DialogApiNames();

std::vector<std::string> AvailableDialogApis(const OsVersion& version);
std::vector<std::string> AvailableDialogApis();

Status ShowDialogApi(const std::string& name, const DialogContent& content,
                     const LocaleTable& table, void* parent_hwnd,
                     const OsVersion& version, std::string* diagnostic);

}

#endif
