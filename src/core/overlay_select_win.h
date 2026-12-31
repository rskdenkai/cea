#ifndef CEA_CORE_OVERLAY_SELECT_WIN_H
#define CEA_CORE_OVERLAY_SELECT_WIN_H

#include <string>

namespace cea {

void* SelectWindowWithOverlay(void* app_window_to_hide,
                              std::string* diagnostic);

}

#endif
