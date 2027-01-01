#ifndef CEA_RELIVEEX_MESSAGE_BOX_H
#define CEA_RELIVEEX_MESSAGE_BOX_H

#include "../core/locale.h"
#include "../core/status.h"
#include "../core/ui_models.h"

namespace cea {
namespace reliveex {

Status ShowLegacyDialog(const DialogContent& content, const LocaleTable& table,
                        void* parent_hwnd, int* out_button);

}
}

#endif
