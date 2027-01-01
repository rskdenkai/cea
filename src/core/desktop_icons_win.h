#ifndef CEA_CORE_DESKTOP_ICONS_WIN_H
#define CEA_CORE_DESKTOP_ICONS_WIN_H

#include "status.h"

#include <string>

namespace cea {

struct DesktopIconCaptureResult {
  std::string full_path;
  std::string icons_path;
  std::string taskbar_path;
  bool used_overlay_backdrop;
  unsigned int minimized_count;

  DesktopIconCaptureResult()
      : used_overlay_backdrop(false), minimized_count(0) {}
};

/*
 Transparent desktop icon capture: minimize top-level windows, mount a white/black backdrop (or fall back to a solid wallpaper),
 then recover alpha by difference matting and split the taskbar into separate RGBA PNGs.
 Only Win2000-level APIs are imported statically; dwmapi.dll (Vista+) is loaded dynamically.
*/
Status CaptureDesktopIconsTransparent(const std::string& output_dir,
                                      const std::string& base_name,
                                      bool all_screens,
                                      int delay_ms,
                                      DesktopIconCaptureResult* out_result,
                                      std::string* diagnostic,
                                      bool split_icons_and_taskbar = true,
                                      bool wallpaper_engine_compat = false,
                                      bool desktop_text_shadow = false);

}

#endif
