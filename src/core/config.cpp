#include "config.h"

#include "embedded_assets.h"
#include "special_dialog_win.h"
#include "system_language.h"
#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace cea {
namespace {

std::string Trim(const std::string& s) {
  std::string::size_type b = 0;
  std::string::size_type e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
  return s.substr(b, e - b);
}

std::string EscapeConfigText(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\') out += "\\\\";
    else if (text[i] == '\n') out += "\\n";
    else if (text[i] == '\r') continue;
    else out += text[i];
  }
  return out;
}

std::string UnescapeConfigText(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 1 < text.size()) {
      if (text[i + 1] == 'n') { out += '\n'; ++i; continue; }
      if (text[i + 1] == '\\') { out += '\\'; ++i; continue; }
    }
    out += text[i];
  }
  return out;
}

bool ParseBool(const std::string& value, bool fallback) {
  if (value == "1" || value == "true" || value == "yes" || value == "on") return true;
  if (value == "0" || value == "false" || value == "no" || value == "off") return false;
  return fallback;
}


int ParseInt(const std::string& value, int fallback) {
  char* end = 0;
  const long parsed = std::strtol(value.c_str(), &end, 10);
  if (end == value.c_str()) return fallback;
  return static_cast<int>(parsed);
}

std::string UnescapeNewlines(const std::string& s) {
  std::string out;
  for (std::string::size_type i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'n') {
      out.push_back('\n');
      ++i;
    } else out.push_back(s[i]);
  }
  return out;
}

std::string EscapeNewlines(const std::string& s) {
  std::string out;
  for (std::string::size_type i = 0; i < s.size(); ++i) {
    if (s[i] == '\r') {
      if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
      out += "\\n";
    } else if (s[i] == '\n') out += "\\n";
    else out.push_back(s[i]);
  }
  return out;
}

std::string DefaultOutputDir() {
  wchar_t desktop[MAX_PATH] = {0};
  if (FAILED(::SHGetFolderPathW(0, CSIDL_DESKTOPDIRECTORY, 0,
                                SHGFP_TYPE_CURRENT, desktop))) {
    return std::string();
  }
  const std::wstring folder = std::wstring(desktop) + L"\\CEA";
  ::SHCreateDirectoryExW(0, folder.c_str(), 0);
  return WideToUtf8(folder);
}

void ApplyShotLine(WindowShotOptions* o, const std::string& key,
                   const std::string& value) {
  if (key == "shot_save_clipboard") o->save_to_clipboard = ParseBool(value, o->save_to_clipboard);
  else if (key == "shot_resize") o->resize_window = ParseBool(value, o->resize_window);
  else if (key == "shot_window_w") o->window_width = ParseInt(value, o->window_width);
  else if (key == "shot_window_h") o->window_height = ParseInt(value, o->window_height);
  else if (key == "shot_glass") o->custom_glass_color = ParseBool(value, o->custom_glass_color);
  else if (key == "shot_glass_color") o->glass_color = static_cast<unsigned int>(ParseInt(value, 255));
  else if (key == "shot_cursor" || key == "shot_pointer")
    o->capture_cursor = ParseBool(value, o->capture_cursor);
  else if (key == "shot_delay") o->delay_capture = ParseBool(value, o->delay_capture);
  else if (key == "shot_delay_sec") o->delay_seconds = static_cast<unsigned int>(ParseInt(value, 3));
  else if (key == "shot_cleartype") o->disable_cleartype = ParseBool(value, o->disable_cleartype);
  else if (key == "shot_shadows") o->disable_window_shadows = ParseBool(value, o->disable_window_shadows);
  else if (key == "shot_canvas") o->custom_canvas = ParseBool(value, o->custom_canvas);
  else if (key == "shot_canvas_w") o->canvas_width = ParseInt(value, o->canvas_width);
  else if (key == "shot_canvas_h") o->canvas_height = ParseInt(value, o->canvas_height);
  else if (key == "shot_keep_centered") o->keep_window_centered = ParseBool(value, o->keep_window_centered);
  else if (key == "shot_active_dark") o->save_active_dark = ParseBool(value, o->save_active_dark);
  else if (key == "shot_inactive_dark") o->save_inactive_dark = ParseBool(value, o->save_inactive_dark);
  else if (key == "shot_active_light") o->save_active_light = ParseBool(value, o->save_active_light);
  else if (key == "shot_inactive_light") o->save_inactive_light = ParseBool(value, o->save_inactive_light);
  else if (key == "shot_active_transparent") o->save_active_transparent = ParseBool(value, o->save_active_transparent);
  else if (key == "shot_inactive_transparent") o->save_inactive_transparent = ParseBool(value, o->save_inactive_transparent);
  else if (key == "shot_mask") o->save_mask = ParseBool(value, o->save_mask);
}

void WriteShotLines(std::ostream& out, const WindowShotOptions& o) {
  out << "shot_save_clipboard=" << (o.save_to_clipboard ? "true" : "false") << "\n"
      << "shot_resize=" << (o.resize_window ? "true" : "false") << "\n"
      << "shot_window_w=" << o.window_width << "\n"
      << "shot_window_h=" << o.window_height << "\n"
      << "shot_glass=" << (o.custom_glass_color ? "true" : "false") << "\n"
      << "shot_glass_color=" << o.glass_color << "\n"
      << "shot_cursor=" << (o.capture_cursor ? "true" : "false") << "\n"
      << "shot_delay=" << (o.delay_capture ? "true" : "false") << "\n"
      << "shot_delay_sec=" << o.delay_seconds << "\n"
      << "shot_cleartype=" << (o.disable_cleartype ? "true" : "false") << "\n"
      << "shot_shadows=" << (o.disable_window_shadows ? "true" : "false") << "\n"
      << "shot_canvas=" << (o.custom_canvas ? "true" : "false") << "\n"
      << "shot_canvas_w=" << o.canvas_width << "\n"
      << "shot_canvas_h=" << o.canvas_height << "\n"
      << "shot_keep_centered=" << (o.keep_window_centered ? "true" : "false") << "\n"
      << "shot_active_dark=" << (o.save_active_dark ? "true" : "false") << "\n"
      << "shot_inactive_dark=" << (o.save_inactive_dark ? "true" : "false") << "\n"
      << "shot_active_light=" << (o.save_active_light ? "true" : "false") << "\n"
      << "shot_inactive_light=" << (o.save_inactive_light ? "true" : "false") << "\n"
      << "shot_active_transparent=" << (o.save_active_transparent ? "true" : "false") << "\n"
      << "shot_inactive_transparent=" << (o.save_inactive_transparent ? "true" : "false") << "\n"
      << "shot_mask=" << (o.save_mask ? "true" : "false") << "\n";
}

/*
 UAC keys live in their own chain: MSVC caps the nesting depth of a single
 else-if block (C1061), and the main chain is already at that limit.
*/
void ApplyUacLine(AppConfig* config, const std::string& key,
                  const std::string& value) {
  if (key == "uac_display_name") config->uac_display_name = value;
  else if (key == "uac_publisher")    config->uac_publisher = value;
  else if (key == "uac_icon")         config->uac_icon = value;
  else if (key == "uac_icon_index")
      config->uac_icon_index = ParseInt(value, config->uac_icon_index);
  else if (key == "uac_file_name")    config->uac_file_name = value;
  else if (key == "uac_output_dir")   config->uac_output_dir = value;
  else if (key == "uac_parameters")   config->uac_parameters = value;
  else if (key == "uac_signed")
      config->uac_signed = ParseBool(value, config->uac_signed);
  else if (key == "uac_blocked_prompt")
      config->uac_blocked_prompt = ParseBool(value, config->uac_blocked_prompt);
}

void ApplyLine(AppConfig* config, const std::string& line) {
  const std::string text = Trim(line);
  if (text.empty() || text[0] == '#') return;
  const std::string::size_type eq = text.find('=');
  if (eq == std::string::npos) return;
  const std::string key = Trim(text.substr(0, eq));
  const std::string value = Trim(text.substr(eq + 1));
  if (key == "language")          config->language = value;
  else if (key == "output_dir")   config->output_dir = value;
  else if (key == "hotkey")       config->hotkey = value;
  else if (key == "hotkey_custom") config->hotkey_custom = value;
  else if (key == "dpi_mode")     config->dpi_mode = value;
  else if (key == "aumid")        config->aumid = value;
  else if (key == "white_image")  config->white_image = value;
  else if (key == "black_image")  config->black_image = value;
  else if (key == "compose_output_path") config->compose_output_path = value;
  else if (key == "output_name")  config->output_name = value;
  else if (key == "crop_transparent") config->crop_transparent = ParseBool(value, config->crop_transparent);
  else if (key == "pad_even")         config->pad_even = ParseBool(value, config->pad_even);
  else if (key == "ui_backend")       config->ui_backend = value;
  else if (key == "dark_mode")        config->dark_mode = value;
  else if (key == "show_log")
      config->show_log = ParseBool(value, config->show_log);
  else if (key == "sort_by_source" || key == "experimental_file_sort")
      config->sort_by_source = ParseBool(value, config->sort_by_source);
  else if (key == "custom_file_name")
      config->custom_file_name = ParseBool(value, config->custom_file_name);
  else if (key == "file_name_pattern") config->file_name_pattern = value;
  else if (key == "desktop_name_pattern") config->desktop_name_pattern = value;
  else if (key == "file_name_time_format") config->file_name_time_format = value;
  else if (key == "file_name_focused") config->file_name_focused = value;
  else if (key == "file_name_unfocused") config->file_name_unfocused = value;
  else if (key == "system_font")
      config->system_font = ParseBool(value, config->system_font);
  else if (key == "confirm_exit")
      config->confirm_exit = ParseBool(value, config->confirm_exit);
  else if (key == "close_action")
      config->close_action = value == "exit" ? "exit" : "tray";
  else if (key == "enable_animations")
      config->enable_animations = ParseBool(value, true);
  else if (key == "notify_on_capture")
      config->notify_on_capture = ParseBool(value, config->notify_on_capture);
  else if (key == "capture_mode")     config->capture_mode = value;
  else if (key == "capture_target")   config->capture_target = value;
  else if (key == "capture_method")   config->capture_method = value;
  else if (key == "keep_cea_visible")
      config->keep_cea_visible = ParseBool(value, config->keep_cea_visible);
  else if (key == "toast_more_options")
      config->toast_more_options = ParseBool(value, config->toast_more_options);
  else if (key == "window_scale") {
    const int v = ParseInt(value, config->window_scale);
    config->window_scale = v < 70 ? 70 : (v > 150 ? 150 : v);
  }
  else if (key == "window_height") {
    const int v = ParseInt(value, config->window_height);
    config->window_height = v < 0 ? 0 : (v > 20000 ? 20000 : v);
  }
  else if (key == "nav_width_percent") {
    const int v = ParseInt(value, config->nav_width_percent);
    config->nav_width_percent = v < 16 ? 16 : (v > 30 ? 30 : v);
  }
  else if (key == "desktop_icons_delay") {
    char* end = 0;
    const long parsed = std::strtol(value.c_str(), &end, 10);
    if (end != value.c_str() && parsed >= 0 && parsed <= 60000) {
      config->desktop_icons_delay_ms = static_cast<unsigned int>(parsed);
    }
  }
  else if (key == "elevation")        config->elevation = value;
  else if (key == "auto_elevate")     config->auto_elevate = ParseBool(value, config->auto_elevate);
  else if (key == "dialog_type")      config->dialog_type = value;
  else if (key == "dialog_mode")      config->dialog_mode = value;
  else if (key == "special_type")     config->special_type = value;
  else if (key == "special_program")  config->special_program = value;
  else if (key == "special_winver_app") config->special_winver_app = value;
  else if (key == "special_winver_text") config->special_winver_text = value;
  else if (key == "special_bsod_title") config->special_bsod_title = value;
  else if (key == "special_bsod_text")
      config->special_bsod_text = UnescapeNewlines(value);
  else if (key == "special_bsod_color") config->special_bsod_color = value;
  else if (key == "special_bsod_custom_color")
      config->special_bsod_custom_color = value;
  else if (key == "special_stop_icon") config->special_stop_icon = value;
  else if (key == "special_stop_icon_index")
      config->special_stop_icon_index = ParseInt(value, 0);
  else if (key == "special_stop_title_icon") config->special_stop_title_icon = value;
  else if (key == "special_stop_title_icon_index")
      config->special_stop_title_icon_index = ParseInt(value, 0);
  else if (key == "special_stop_option_count")
      config->special_stop_option_count = ParseInt(value, 3);
  else if (key == "special_stop_options") config->special_stop_options = value;
  else if (key == "special_stop_detail") config->special_stop_detail = value;
  else if (key == "special_show_details")
      config->special_show_details = ParseBool(value, config->special_show_details);
  else if (key == "dialog_title")     config->dialog_title = value;
  else if (key == "dialog_instruction") config->dialog_instruction = value;
  else if (key == "dialog_content")   config->dialog_content = value;
  else if (key == "dialog_icon")      config->dialog_icon = value;
  else if (key == "dialog_title_icon_kind") config->dialog_title_icon_kind = value;
  else if (key == "dialog_body_icon_kind")  config->dialog_body_icon_kind = value;
  else if (key == "dialog_buttons")   config->dialog_buttons = value;
  else if (key == "dialog_button_set") config->dialog_button_set = value;
  else if (key == "dialog_button_labels") config->dialog_button_labels = value;
  else if (key == "dialog_buttons_custom")
      config->dialog_buttons_custom = ParseBool(value, config->dialog_buttons_custom);
  else if (key == "dialog_show_external" || key == "dialog_window_draggable")
      config->dialog_show_external = ParseBool(value, config->dialog_show_external);
  else if (key == "dialog_show_title")
      config->dialog_show_title = ParseBool(value, config->dialog_show_title);
  else if (key == "dialog_show_instruction")
      config->dialog_show_instruction = ParseBool(value, config->dialog_show_instruction);
  else if (key == "dialog_show_content")
      config->dialog_show_content = ParseBool(value, config->dialog_show_content);
  else if (key == "dialog_show_titlebar")
      config->dialog_show_titlebar = ParseBool(value, config->dialog_show_titlebar);
  else if (key == "desktop_taskbar_separate")
      config->desktop_taskbar_separate = ParseBool(value, config->desktop_taskbar_separate);
  else if (key == "desktop_text_shadow")
      config->desktop_text_shadow = ParseBool(value, config->desktop_text_shadow);
  else if (key == "force_rtl")
      config->force_rtl = ParseBool(value, config->force_rtl);
  else if (key == "force_ltr")
      config->force_ltr = ParseBool(value, config->force_ltr);
  else if (key == "toast_source")     config->toast.source = value;
  else if (key == "toast_aumid")      config->toast.aumid = value;
  else if (key == "toast_title")      config->toast.title = value;
  else if (key == "toast_body")       config->toast.body = value;
  else if (key == "toast_button1")    config->toast.button1 = value;
  else if (key == "toast_button2")    config->toast.button2 = value;
  else if (key == "toast_icon")       config->toast.app_icon = value;
  else if (key == "toast_app_path")   config->toast.app_path = value;
  else if (key == "toast_background_color")
      config->toast.background_color = value;
  else if (key == "toast_attribution")
      config->toast.attribution = value;
  else if (key == "toast_show_attribution")
      config->toast.show_attribution = ParseBool(value, false);
  else if (key == "toast_show_image")
      config->toast.show_image = ParseBool(value, true);
  else if (key == "toast_scenario")   config->toast.scenario = value;
  else if (key == "toast_duration")   config->toast.duration = value;
  else if (key == "toast_launch")     config->toast.launch = value;
  else if (key == "toast_dropdown")   config->toast.dropdown = value;
  else if (key == "toast_progress_value")
      config->toast.progress_value = value;
  else if (key == "toast_progress_status")
      config->toast.progress_status = value;
  else if (key == "toast_progress_title")
      config->toast.progress_title = value;
  else if (key == "toast_silent")
      config->toast.silent = ParseBool(value, false);
  else if (key == "toast_custom_xml") config->toast_xml = UnescapeConfigText(value);
  else if (key == "toast_image1")     config->toast.image1.path = value;
  else if (key == "toast_image1_kind") config->toast.image1.kind = value;
  else if (key == "toast_image2")     config->toast.image2.path = value;
  else if (key == "toast_image2_kind") config->toast.image2.kind = value;
  else if (key == "dialog_title_icon") config->dialog_custom.title_icon_path = value;
  else if (key == "dialog_title_icon_index") config->dialog_custom.title_icon_index = ParseInt(value, 0);
  else if (key == "dialog_body_icon") config->dialog_custom.body_icon_path = value;
  else if (key == "dialog_body_icon_index") config->dialog_custom.body_icon_index = ParseInt(value, 0);
  else if (key == "dialog_font_face") config->dialog_custom.font_face = value;
  else if (key == "dialog_font_size") config->dialog_custom.font_size = ParseInt(value, 0);
  else if (key == "dialog_titlebar_width") config->dialog_titlebar_width = value;
  else if (key == "balloon_title") config->balloon_title = value;
  else if (key == "balloon_text") config->balloon_text = value;
  else if (key == "balloon_source") config->balloon_source = value;
  else if (key == "balloon_source_index")
      config->balloon_source_index = ParseInt(value, config->balloon_source_index);
  else if (key == "balloon_icon_kind") config->balloon_icon_kind = value;
  else if (key == "balloon_icon") config->balloon_icon = value;
  else if (key == "balloon_icon_index")
      config->balloon_icon_index = ParseInt(value, config->balloon_icon_index);
  else if (key == "balloon_duration")
      config->balloon_duration = ParseInt(value, config->balloon_duration);
  ApplyUacLine(config, key, value);
  ApplyShotLine(&config->window_shot, key, value);
}

void AssignOverride(AppConfig* config, const std::string& flag, const std::string& value) {
  if (flag == "output-dir") config->output_dir = value;
  else if (flag == "output-name") config->output_name = value;
  else if (flag == "hotkey") config->hotkey = value;
  else if (flag == "language") config->language = value;
  else if (flag == "dark-mode") config->dark_mode = value;
  else if (flag == "capture-mode") config->capture_mode = value;
  else if (flag == "capture-target") config->capture_target = value;
  else if (flag == "capture-method") config->capture_method = value;
  else if (flag == "ui-backend") config->ui_backend = value;
  else if (flag == "elevation") config->elevation = value;
  else if (flag == "dialog-type") config->dialog_type = value;
  else if (flag == "toast-title") config->toast.title = value;
  else if (flag == "toast-body") config->toast.body = value;
}

}

AppConfig::AppConfig()
    : language("auto"), output_dir(DefaultOutputDir()), hotkey("ALT+PRINTSCREEN"),
      hotkey_custom("ALT+PRINTSCREEN|CTRL+ALT+PRINTSCREEN|CTRL+SHIFT+S"),
      dpi_mode("auto"), aumid(""),
      white_image(""), black_image(""), output_name("CEA"),
      crop_transparent(true), pad_even(true),
      ui_backend("win32"), dark_mode("auto"), show_log(true),
      sort_by_source(false), custom_file_name(false),
      file_name_pattern("%AppName%_%index%"),
      desktop_name_pattern("desktop_%part%.png"),
      file_name_time_format("YYYYMMDD_HHMMSS"),
      file_name_focused("A"), file_name_unfocused("B"),
      system_font(false), confirm_exit(true), close_action("tray"),
      enable_animations(true),
      notify_on_capture(true), capture_mode("hotkey"),
      capture_target("window"), capture_method("overlay"),
      desktop_icons_delay_ms(0), desktop_taskbar_separate(false),
      desktop_text_shadow(true),
      keep_cea_visible(false), toast_more_options(false),
      window_scale(100), window_height(0), nav_width_percent(20),
      force_rtl(false),
      force_ltr(false),
      elevation("asInvoker"), auto_elevate(false),
      dialog_type("MessageBoxW"), dialog_mode("classic"),
      special_type("winver"), special_bsod_text(DefaultBsodText()),
      special_bsod_color("blue"),
      special_bsod_custom_color("000060"), special_stop_icon_index(0),
      special_stop_title_icon_index(0), special_stop_option_count(3),
      special_show_details(true),
      dialog_icon("info"),
      dialog_title_icon_kind("none"), dialog_body_icon_kind("info"),
      dialog_buttons("ok"), dialog_button_set("ok"),
      dialog_button_labels(""), dialog_buttons_custom(false),
      dialog_show_external(false), dialog_show_titlebar(false),
      dialog_show_title(true), dialog_show_instruction(true),
      dialog_show_content(true),
      dialog_titlebar_width("wide"), balloon_source_index(0),
      balloon_icon_kind("custom"), balloon_icon_index(0),
      balloon_duration(0), uac_display_name("Crazy Error Asseter"),
      uac_publisher("rskdenkai"), uac_icon_index(0), uac_signed(true),
      uac_blocked_prompt(false) {
  toast.image1.kind = "none";
  toast.image2.kind = "none";
}

void ResetDialogCustomization(AppConfig* config) {
  if (!config) return;
  const AppConfig defaults;
  config->dialog_custom = defaults.dialog_custom;
  config->dialog_icon = defaults.dialog_icon;
  config->dialog_title_icon_kind = defaults.dialog_title_icon_kind;
  config->dialog_body_icon_kind = defaults.dialog_body_icon_kind;
  config->dialog_buttons = defaults.dialog_buttons;
  config->dialog_button_set = defaults.dialog_button_set;
  config->dialog_button_labels = defaults.dialog_button_labels;
  config->dialog_buttons_custom = defaults.dialog_buttons_custom;
  config->dialog_show_external = defaults.dialog_show_external;
  config->dialog_show_titlebar = defaults.dialog_show_titlebar;
  config->dialog_show_title = defaults.dialog_show_title;
  config->dialog_show_instruction = defaults.dialog_show_instruction;
  config->dialog_show_content = defaults.dialog_show_content;
  config->dialog_titlebar_width = defaults.dialog_titlebar_width;
  config->special_program = defaults.special_program;
  config->special_winver_app = defaults.special_winver_app;
  config->special_winver_text = defaults.special_winver_text;
  config->special_bsod_title = defaults.special_bsod_title;
  config->special_bsod_text = defaults.special_bsod_text;
  config->special_bsod_color = defaults.special_bsod_color;
  config->special_bsod_custom_color = defaults.special_bsod_custom_color;
  config->special_stop_icon = defaults.special_stop_icon;
  config->special_stop_icon_index = defaults.special_stop_icon_index;
  config->special_stop_title_icon = defaults.special_stop_title_icon;
  config->special_stop_title_icon_index = defaults.special_stop_title_icon_index;
  config->special_stop_option_count = defaults.special_stop_option_count;
  config->special_stop_options = defaults.special_stop_options;
  config->special_stop_detail = defaults.special_stop_detail;
  config->special_show_details = defaults.special_show_details;
}

bool LoadConfig(const std::string& path, AppConfig* out, std::string* error) {
  if (out == 0) return false;
  std::string content;
  if (!ReadTextFile(path, &content, error)) return false;
  AppConfig parsed = *out;
  std::istringstream in(content);
  std::string line;
  while (std::getline(in, line)) ApplyLine(&parsed, line);
  if (parsed.output_dir.empty()) parsed.output_dir = DefaultOutputDir();
  *out = parsed;
  return true;
}

std::string SerializeConfig(const AppConfig& config) {
  std::ostringstream out;
  out << "# Crazy Error Asseter configuration (UTF-8)\n"
      << "language="   << config.language   << "\n"
      << "output_dir=" << config.output_dir << "\n"
      << "hotkey="     << config.hotkey     << "\n"
      << "hotkey_custom=" << config.hotkey_custom << "\n"
      << "dpi_mode="   << config.dpi_mode   << "\n"
      << "aumid="      << config.aumid      << "\n"
      << "white_image=" << config.white_image << "\n"
      << "black_image=" << config.black_image << "\n"
      << "compose_output_path=" << config.compose_output_path << "\n"
      << "output_name=" << config.output_name << "\n"
      << "crop_transparent=" << (config.crop_transparent ? "true" : "false") << "\n"
      << "pad_even="         << (config.pad_even ? "true" : "false") << "\n"
      << "ui_backend="       << config.ui_backend << "\n"
      << "dark_mode="        << config.dark_mode << "\n"
      << "show_log="         << (config.show_log ? "true" : "false") << "\n"
      << "sort_by_source=" << (config.sort_by_source ? "true" : "false") << "\n"
      << "custom_file_name=" << (config.custom_file_name ? "true" : "false") << "\n"
      << "file_name_pattern=" << config.file_name_pattern << "\n"
      << "desktop_name_pattern=" << config.desktop_name_pattern << "\n"
      << "file_name_time_format=" << config.file_name_time_format << "\n"
      << "file_name_focused=" << config.file_name_focused << "\n"
      << "file_name_unfocused=" << config.file_name_unfocused << "\n"
      << "system_font=" << (config.system_font ? "true" : "false") << "\n"
      << "confirm_exit=" << (config.confirm_exit ? "true" : "false") << "\n"
      << "close_action=" << config.close_action << "\n"
      << "enable_animations=" << (config.enable_animations ? "true" : "false") << "\n"
      << "notify_on_capture=" << (config.notify_on_capture ? "true" : "false") << "\n"
      << "capture_mode="     << config.capture_mode << "\n"
      << "capture_target="   << config.capture_target << "\n"
      << "capture_method="   << config.capture_method << "\n"
      << "desktop_icons_delay=" << config.desktop_icons_delay_ms << "\n"
      << "elevation="        << config.elevation << "\n"
      << "auto_elevate="     << (config.auto_elevate ? "true" : "false") << "\n"
      << "dialog_type="      << config.dialog_type << "\n"
      << "dialog_mode="      << config.dialog_mode << "\n"
      << "special_type="     << config.special_type << "\n"
      << "special_program="  << config.special_program << "\n"
      << "special_winver_app=" << config.special_winver_app << "\n"
      << "special_winver_text=" << config.special_winver_text << "\n"
      << "special_bsod_title=" << config.special_bsod_title << "\n"
      << "special_bsod_text=" << EscapeNewlines(config.special_bsod_text) << "\n"
      << "special_bsod_color=" << config.special_bsod_color << "\n"
      << "special_bsod_custom_color=" << config.special_bsod_custom_color << "\n"
      << "special_stop_icon=" << config.special_stop_icon << "\n"
      << "special_stop_icon_index=" << config.special_stop_icon_index << "\n"
      << "special_stop_title_icon=" << config.special_stop_title_icon << "\n"
      << "special_stop_title_icon_index=" << config.special_stop_title_icon_index << "\n"
      << "special_stop_option_count=" << config.special_stop_option_count << "\n"
      << "special_stop_options=" << config.special_stop_options << "\n"
      << "special_stop_detail=" << config.special_stop_detail << "\n"
      << "special_show_details="
      << (config.special_show_details ? "true" : "false") << "\n"
      << "dialog_title="     << config.dialog_title << "\n"
      << "dialog_instruction=" << config.dialog_instruction << "\n"
      << "dialog_content="   << config.dialog_content << "\n"
      << "dialog_icon="      << config.dialog_icon << "\n"
      << "dialog_title_icon_kind=" << config.dialog_title_icon_kind << "\n"
      << "dialog_body_icon_kind="  << config.dialog_body_icon_kind << "\n"
      << "dialog_buttons="   << config.dialog_buttons << "\n"
      << "dialog_button_set=" << config.dialog_button_set << "\n"
      << "dialog_button_labels=" << config.dialog_button_labels << "\n"
      << "dialog_buttons_custom=" << (config.dialog_buttons_custom ? "true" : "false") << "\n"
      << "dialog_show_title=" << (config.dialog_show_title ? "true" : "false") << "\n"
      << "dialog_show_instruction=" << (config.dialog_show_instruction ? "true" : "false") << "\n"
      << "dialog_show_content=" << (config.dialog_show_content ? "true" : "false") << "\n"
      << "dialog_show_external=" << (config.dialog_show_external ? "true" : "false") << "\n"
      << "dialog_show_titlebar=" << (config.dialog_show_titlebar ? "true" : "false") << "\n"
      << "desktop_taskbar_separate=" << (config.desktop_taskbar_separate ? "true" : "false") << "\n"
      << "desktop_text_shadow=" << (config.desktop_text_shadow ? "true" : "false") << "\n"
      << "force_rtl=" << (config.force_rtl ? "true" : "false") << "\n"
      << "force_ltr=" << (config.force_ltr ? "true" : "false") << "\n"
      << "keep_cea_visible=" << (config.keep_cea_visible ? "true" : "false") << "\n"
      << "toast_more_options=" << (config.toast_more_options ? "true" : "false") << "\n"
      << "window_scale=" << config.window_scale << "\n"
      << "window_height=" << config.window_height << "\n"
      << "nav_width_percent=" << config.nav_width_percent << "\n"
      << "toast_source="     << config.toast.source << "\n"
      << "toast_aumid="      << config.toast.aumid << "\n"
      << "toast_title="      << config.toast.title << "\n"
      << "toast_body="       << config.toast.body << "\n"
      << "toast_button1="    << config.toast.button1 << "\n"
      << "toast_button2="    << config.toast.button2 << "\n"
      << "toast_icon="       << config.toast.app_icon << "\n"
      << "toast_app_path="   << config.toast.app_path << "\n"
      << "toast_background_color=" << config.toast.background_color << "\n"
      << "toast_attribution=" << config.toast.attribution << "\n"
      << "toast_show_attribution=" << (config.toast.show_attribution ? "true" : "false") << "\n"
      << "toast_show_image=" << (config.toast.show_image ? "true" : "false") << "\n"
      << "toast_scenario=" << config.toast.scenario << "\n"
      << "toast_duration=" << config.toast.duration << "\n"
      << "toast_launch=" << config.toast.launch << "\n"
      << "toast_dropdown=" << config.toast.dropdown << "\n"
      << "toast_progress_value=" << config.toast.progress_value << "\n"
      << "toast_progress_title=" << config.toast.progress_title << "\n"
      << "toast_progress_status=" << config.toast.progress_status << "\n"
      << "toast_silent=" << (config.toast.silent ? "true" : "false") << "\n"
      << "toast_custom_xml=" << EscapeConfigText(config.toast_xml) << "\n"
      << "toast_image1="     << config.toast.image1.path << "\n"
      << "toast_image1_kind=" << config.toast.image1.kind << "\n"
      << "toast_image2="     << config.toast.image2.path << "\n"
      << "toast_image2_kind=" << config.toast.image2.kind << "\n";
  out << "dialog_title_icon=" << config.dialog_custom.title_icon_path << "\n"
      << "dialog_title_icon_index=" << config.dialog_custom.title_icon_index << "\n"
      << "dialog_body_icon=" << config.dialog_custom.body_icon_path << "\n"
      << "dialog_body_icon_index=" << config.dialog_custom.body_icon_index << "\n"
      << "dialog_font_face=" << config.dialog_custom.font_face << "\n"
      << "dialog_font_size=" << config.dialog_custom.font_size << "\n"
      << "dialog_titlebar_width=" << config.dialog_titlebar_width << "\n"
      << "balloon_title=" << config.balloon_title << "\n"
      << "balloon_text=" << config.balloon_text << "\n"
      << "balloon_source=" << config.balloon_source << "\n"
      << "balloon_source_index=" << config.balloon_source_index << "\n"
      << "balloon_icon_kind=" << config.balloon_icon_kind << "\n"
      << "balloon_icon=" << config.balloon_icon << "\n"
      << "balloon_icon_index=" << config.balloon_icon_index << "\n"
      << "balloon_duration=" << config.balloon_duration << "\n"
      << "uac_display_name=" << config.uac_display_name << "\n"
      << "uac_publisher=" << config.uac_publisher << "\n"
      << "uac_icon=" << config.uac_icon << "\n"
      << "uac_icon_index=" << config.uac_icon_index << "\n"
      << "uac_file_name=" << config.uac_file_name << "\n"
      << "uac_output_dir=" << config.uac_output_dir << "\n"
      << "uac_parameters=" << config.uac_parameters << "\n"
      << "uac_signed=" << (config.uac_signed ? "true" : "false") << "\n"
      << "uac_blocked_prompt="
      << (config.uac_blocked_prompt ? "true" : "false") << "\n";
  WriteShotLines(out, config.window_shot);
  return out.str();
}

bool IsTemplateKey(const std::string& key, const std::string& kind) {
  if (kind == "toast") return key.compare(0, 6, "toast_") == 0;
  if (kind == "balloon") return key.compare(0, 8, "balloon_") == 0;
  if (kind == "dialog")
    return key.compare(0, 7, "dialog_") == 0 ||
           key.compare(0, 8, "special_") == 0;
  return false;
}

bool SaveConfig(const std::string& path, const AppConfig& config,
                std::string* error) {
  return WriteTextFile(path, SerializeConfig(config), error);
}

std::string ExportTemplate(const AppConfig& config, const std::string& kind) {
  std::ostringstream out;
  out << "# CEA " << kind << " template\n";
  std::istringstream current(SerializeConfig(config));
  std::istringstream defaults(SerializeConfig(AppConfig()));
  std::string line, default_line;
  while (std::getline(current, line)) {
    if (!std::getline(defaults, default_line)) default_line.clear();
    const std::string text = Trim(line);
    if (text.empty() || text[0] == '#') continue;
    const std::string::size_type eq = text.find('=');
    if (eq == std::string::npos) continue;
    if (!IsTemplateKey(Trim(text.substr(0, eq)), kind)) continue;
    if (line == default_line) continue;
    out << line << "\n";
  }
  return out.str();
}

void ResetTemplateKeys(AppConfig* config, const std::string& kind) {
  std::istringstream defaults(SerializeConfig(AppConfig()));
  std::string line;
  while (std::getline(defaults, line)) {
    const std::string text = Trim(line);
    if (text.empty() || text[0] == '#') continue;
    const std::string::size_type eq = text.find('=');
    if (eq == std::string::npos) continue;
    if (!IsTemplateKey(Trim(text.substr(0, eq)), kind)) continue;
    ApplyLine(config, line);
  }
}

bool ImportTemplate(const std::string& text, const std::string& kind,
                    AppConfig* config, std::string* error) {
  if (!config) return false;
  if (text.find("# CEA " + kind + " template") == std::string::npos) {
    if (error) *error = "not a CEA " + kind + " template";
    return false;
  }
  ResetTemplateKeys(config, kind);
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    const std::string trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == '#') continue;
    const std::string::size_type eq = trimmed.find('=');
    if (eq == std::string::npos) continue;
    if (!IsTemplateKey(Trim(trimmed.substr(0, eq)), kind)) continue;
    ApplyLine(config, line);
  }
  return true;
}

namespace {
std::string ScriptString(const std::string& text, const std::string& format) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '"') out += format == "vbs" ? "\"\"" : "`\"";
    else if (text[i] == '\r') continue;
    else if (text[i] == '\n') out += format == "vbs" ? "\" & vbCrLf & \"" : "`n";
    else if (text[i] == '%' && format == "ahk") out += "`%";
    else out += text[i];
  }
  return out;
}

unsigned int MessageBoxFlags(const AppConfig& config) {
  unsigned int flags = 0;
  if (config.dialog_buttons == "okcancel") flags |= 1;
  else if (config.dialog_buttons == "yesno") flags |= 4;
  else if (config.dialog_buttons == "retrycancel") flags |= 5;
  if (config.dialog_icon == "info") flags |= 0x40;
  else if (config.dialog_icon == "warning") flags |= 0x30;
  else if (config.dialog_icon == "error") flags |= 0x10;
  else if (config.dialog_icon == "question") flags |= 0x20;
  return flags;
}
}

std::string ExportTemplateAs(const AppConfig& config, const std::string& kind,
                             const std::string& format) {
  const std::string ini = ExportTemplate(config, kind);
  if (format != "ahk" && format != "vbs") return ini;
  const char marker = format == "vbs" ? '\'' : ';';
  std::ostringstream out;
  out << marker << " CEA " << kind << " template (" << format << ")\n";
  std::istringstream lines(ini);
  std::string line;
  while (std::getline(lines, line)) {
    if (!line.empty() && line[0] != '#') out << marker << ' ' << line << '\n';
  }
  out << '\n';
  const std::string title = config.dialog_title.empty()
      ? config.uac_display_name : config.dialog_title;
  const std::string body = config.dialog_content;
  const unsigned int flags = MessageBoxFlags(config);
  if (format == "ahk") {
    out << "#NoEnv\n"
        << "title := \"" << ScriptString(title, format) << "\"\n"
        << "text := \"" << ScriptString(body, format) << "\"\n"
        << "MsgBox, " << flags << ", %title%, %text%\n";
  } else {
    std::ostringstream hex;
    hex << flags;
    out << "Dim title, text\n"
        << "title = \"" << ScriptString(title, format) << "\"\n"
        << "text = \"" << ScriptString(body, format) << "\"\n"
        << "MsgBox text, " << hex.str() << ", title\n";
  }
  return out.str();
}

bool ImportTemplateAs(const std::string& text, const std::string& kind,
                      const std::string& format, AppConfig* config,
                      std::string* error) {
  if (format != "ahk" && format != "vbs")
    return ImportTemplate(text, kind, config, error);
  const std::string wanted = "# CEA " + kind + " template";
  std::ostringstream ini;
  ini << wanted << '\n';
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    const std::string trimmed = Trim(line);
    if (trimmed.empty()) continue;
    if (trimmed[0] != ';' && trimmed[0] != '\'') continue;
    std::string body = Trim(trimmed.substr(1));
    if (!body.empty() && body[0] == '#') continue;
    if (body.find('=') == std::string::npos) continue;
    ini << body << '\n';
  }
  return ImportTemplate(ini.str(), kind, config, error);
}

void ApplyCommandLine(int argc, char** argv, AppConfig* out) {
  if (out == 0) return;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] == 0) continue;
    const std::string arg(argv[i]);
    if (arg.compare(0, 2, "--") != 0) continue;
    const std::string body = arg.substr(2);
    const std::string::size_type eq = body.find('=');
    if (eq == std::string::npos) continue;
    AssignOverride(out, body.substr(0, eq), body.substr(eq + 1));
  }
}

std::string LocaleFileName(const std::string& language) {
  if (language == "auto") return SystemLanguageCode() + ".json";
  return language + ".json";
}

LayoutDirection ConfigLayoutDirection(const AppConfig& config) {
  if (config.force_rtl) return kLayoutForceRtl;
  if (config.force_ltr) return kLayoutForceLtr;
  return kLayoutByLanguage;
}

bool IsSupportedLanguage(const std::string& language) {
  if (language == "auto" || EmbeddedAssetId(language + ".json") != 0) {
    return true;
  }
  if (!ExternalLocaleEnabled()) return false;
  const std::string::size_type dash = language.find('-');
  if (dash == std::string::npos || dash < 2 || dash > 3 ||
      dash + 2 > language.size()) return false;
  for (std::size_t i = 0; i < language.size(); ++i) {
    const char c = language[i];
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (!letter && !(c >= '0' && c <= '9') && c != '-') return false;
  }
  return true;
}

}
