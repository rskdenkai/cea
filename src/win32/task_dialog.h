#ifndef CEA_WIN32_TASK_DIALOG_H
#define CEA_WIN32_TASK_DIALOG_H

#include "../core/locale.h"
#include "../core/os_version.h"
#include "../core/status.h"
#include "../core/ui_models.h"

#include <string>

namespace cea {
namespace win32 {

// TaskDialogIndirect needs Vista (6.0)+ and comctl32 v6 loaded dynamically; Win2000/XP or v5 fall back to MessageBoxW.
Status ShowTaskDialog(const DialogContent& content, const LocaleTable& table,
                      const OsVersion& version, void* parent_hwnd,
                      int* out_button, std::string* diagnostic);

Status ShowSimpleTaskDialog(const DialogContent& content, const LocaleTable& table,
                            const OsVersion& version, void* parent_hwnd,
                            int* out_button, std::string* diagnostic);

Status ShowFallbackMessageBox(const DialogContent& content,
                              const LocaleTable& table, void* parent_hwnd);

}
}

#endif
