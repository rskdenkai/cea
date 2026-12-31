#ifndef CEA_CORE_CONFIG_H
#define CEA_CORE_CONFIG_H

#include "dialog_custom_win.h"
#include "toast_xml.h"
#include "window_capture_win.h"

#include <string>

namespace cea {

// UTF-8 key=value config; '#' starts a comment.
struct AppConfig {
  std::string language;
  std::string output_dir;
  std::string hotkey;
  std::string hotkey_custom;
  std::string dpi_mode;
  std::string aumid;

  std::string white_image;
  std::string black_image;
  std::string compose_output_path;
  std::string output_name;
  bool crop_transparent;
  bool pad_even;

  std::string ui_backend;
  std::string dark_mode;
  bool show_log;
  // Experimental: sort captures into Dialogs / Explorer / Notifications.
  bool experimental_file_sort;
  // Custom output names (window pattern, desktop pattern, time format, labels).
  bool custom_file_name;
  std::string file_name_pattern;
  std::string desktop_name_pattern;
  std::string file_name_time_format;
  std::string file_name_focused;
  std::string file_name_unfocused;
  // Ignore the locale font and let the OS pick the UI font.
  bool system_font;
  bool confirm_exit;
  // Title bar X: "exit" quits, "tray" hides the window.
  std::string close_action;
  // WinUI: use system reposition transitions and opacity fades.
  bool enable_animations;
  bool notify_on_capture;
  std::string capture_mode;
  std::string capture_target;
  std::string capture_method;
  bool desktop_taskbar_separate;
  // XP only: hijack the wallpaper with pure white/black PNGs so the shell keeps
  // drawing drop shadows behind desktop icon labels.
  bool desktop_text_shadow;
  // Mirrors the UI even when the active language is LTR.
  bool force_rtl;
  // Keeps the UI LTR even when the active language is RTL.
  bool force_ltr;
  unsigned int desktop_icons_delay_ms;
  std::string elevation;
  bool auto_elevate;

  std::string dialog_type;
  std::string dialog_mode;
  std::string special_type;
  std::string special_program;
  std::string special_winver_app;
  std::string special_winver_text;
  std::string special_bsod_title;
  std::string special_bsod_text;
  std::string special_bsod_color;
  std::string special_bsod_custom_color;
  std::string special_stop_icon;
  int special_stop_icon_index;
  std::string special_stop_title_icon;
  int special_stop_title_icon_index;
  int special_stop_option_count;
  std::string special_stop_options;
  std::string special_stop_detail;
  std::string dialog_title;
  std::string dialog_instruction;
  std::string dialog_content;
  std::string dialog_icon;
  std::string dialog_title_icon_kind;
  std::string dialog_body_icon_kind;
  std::string dialog_buttons;
  std::string dialog_button_set;
  std::string dialog_button_labels;
  bool dialog_buttons_custom;
  bool dialog_show_external;
  bool dialog_show_titlebar;
  // WinUI dialog fields can be omitted individually.
  bool dialog_show_title;
  bool dialog_show_instruction;
  bool dialog_show_content;
  std::string dialog_titlebar_width;
  ToastRegions toast;
  // Win10/11 Toast payload used verbatim when non-empty (replaces templates).
  std::string toast_xml;
  std::string balloon_title;
  std::string balloon_text;
  std::string balloon_source;
  int balloon_source_index;
  std::string balloon_icon_kind;
  std::string balloon_icon;
  int balloon_icon_index;
  int balloon_duration;
  std::string uac_display_name;
  std::string uac_publisher;
  std::string uac_icon;
  int uac_icon_index;
  std::string uac_file_name;
  bool uac_signed;
  WindowShotOptions window_shot;
  DialogCustomization dialog_custom;

  AppConfig();
};

// ResetDialogCustomization restores customization only; mode, type and main text are kept.
void ResetDialogCustomization(AppConfig* config);

bool LoadConfig(const std::string& path, AppConfig* out, std::string* error);
bool SaveConfig(const std::string& path, const AppConfig& config, std::string* error);

// Shareable templates are config.ini subsets: toast / balloon / dialog keys only.
std::string ExportTemplate(const AppConfig& config, const std::string& kind);
bool ImportTemplate(const std::string& text, const std::string& kind,
                    AppConfig* config, std::string* error);

// ini, ahk or vbs. Script formats embed the ini subset as comments and add a
// runnable MsgBox sample; importing reads those comments back.
std::string ExportTemplateAs(const AppConfig& config, const std::string& kind,
                             const std::string& format);
bool ImportTemplateAs(const std::string& text, const std::string& kind,
                      const std::string& format, AppConfig* config,
                      std::string* error);

void ApplyCommandLine(int argc, char** argv, AppConfig* out);

enum LayoutDirection {
  kLayoutByLanguage = 0,
  kLayoutForceLtr = 1,
  kLayoutForceRtl = 2
};
LayoutDirection ConfigLayoutDirection(const AppConfig& config);

std::string LocaleFileName(const std::string& language);

bool IsSupportedLanguage(const std::string& language);

}

#endif
