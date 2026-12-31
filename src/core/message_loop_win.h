#ifndef CEA_CORE_MESSAGE_LOOP_WIN_H
#define CEA_CORE_MESSAGE_LOOP_WIN_H

#include "hotkey.h"
#include "status.h"

#include <string>

namespace cea {

typedef bool (*HotkeyCallback)(void* context);

Status RunHotkeyLoop(const HotkeyCombo& combo, HotkeyCallback callback,
                     void* context, std::string* diagnostic);

}

#endif
