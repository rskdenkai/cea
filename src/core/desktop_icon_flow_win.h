#ifndef CEA_CORE_DESKTOP_ICON_FLOW_WIN_H
#define CEA_CORE_DESKTOP_ICON_FLOW_WIN_H

#include "status.h"

#include <string>

namespace cea {

// Desktop icon capture: create the tray icon, hide the main window, wait for the delay, capture, restore.
Status CaptureDesktopIconsWithTray(void* app_window, void* app_icon,
                                   const std::string& output_dir,
                                   const std::string& base_name,
                                   unsigned int delay_ms,
                                   std::string* produced,
                                   std::string* diagnostic,
                                   bool split_icons_and_taskbar = true,
                                   bool wallpaper_engine_compat = false,
                                   bool desktop_text_shadow = false);

}

#endif
