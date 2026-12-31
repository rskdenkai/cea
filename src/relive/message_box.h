#ifndef CEA_RELIVE_MESSAGE_BOX_H
#define CEA_RELIVE_MESSAGE_BOX_H

#include "../core/locale.h"
#include "../core/status.h"
#include "../core/ui_models.h"

namespace cea {
namespace relive {

Status ShowLegacyDialog(const DialogContent& content, const LocaleTable& table,
                        void* parent_hwnd, int* out_button);

}
}

#endif
