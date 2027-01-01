#ifndef CEA_CORE_WINDOW_CAPTURE_WIN_H
#define CEA_CORE_WINDOW_CAPTURE_WIN_H

#include "status.h"

#include <string>
#include <vector>

namespace cea {

struct WindowShotOptions {
  bool save_to_clipboard;
  bool resize_window;
  int window_width;
  int window_height;
  bool custom_glass_color;
  unsigned int glass_color;
  bool capture_cursor;
  bool delay_capture;
  unsigned int delay_seconds;
  bool disable_cleartype;
  bool disable_window_shadows;
  bool custom_canvas;
  int canvas_width;
  int canvas_height;
  bool keep_window_centered;

  bool save_active_dark;
  bool save_inactive_dark;
  bool save_active_light;
  bool save_inactive_light;
  bool save_active_transparent;
  bool save_inactive_transparent;
  bool save_mask;
  bool include_cea_window;

  WindowShotOptions();
};

struct WindowShotResult {
  std::vector<std::string> paths;
  std::string primary_path;
};

// Screen-space capture behind a white/black backdrop, then DifferentiateAlpha() recovers alpha; falls back to PrintWindow (XP+).

void* PickCaptureTarget(bool allow_cea_window = false);

/* Shell balloons / toast notifications are transient layered windows; they
   must not be activated, restacked or faded while being captured. */
bool IsTransientWindow(void* hwnd);
Status CaptureWindowVariants(const std::string& output_dir,
                             const std::string& base_name,
                             void* target_hwnd,
                             const WindowShotOptions& options,
                             WindowShotResult* result,
                             std::string* diagnostic);

}

#endif
