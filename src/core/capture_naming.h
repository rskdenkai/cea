#ifndef CEA_CORE_CAPTURE_NAMING_H
#define CEA_CORE_CAPTURE_NAMING_H

#include <string>
#include <vector>

namespace cea {

// Folder names are deliberately not localized: translators must never be able
// to change where captures are written.
extern const char* const kCategoryDialogs;       // "Dialogs"
extern const char* const kCategoryExplorer;      // "Explorer"
extern const char* const kCategoryNotifications; // "Notifications"

struct OutputPolicy {
  bool classify;
  bool custom_name;
  std::string window_pattern;   // default "%AppName%_%index%"
  std::string desktop_pattern;  // default "desktop_%part%.png"
  std::string time_format;      // YYYY MM DD HH MM SS dd + separators
  std::string focused_label;    // "A"
  std::string unfocused_label;  // "B"
  std::string language;         // drives the weekday abbreviation in dd

  OutputPolicy();
};

void SetOutputPolicy(const OutputPolicy& policy);
const OutputPolicy& CurrentOutputPolicy();

struct AppConfig;
// One-line bridge for every front end: called after loading/refreshing config.
void ApplyOutputPolicy(const AppConfig& config);

// Classification by source program (Microsoft-documented toast/balloon window
// classes and process names), window size and explorer.exe.
// Returns an empty string for "Others" (the root folder).
std::string CategoryForWindow(void* hwnd, int width = 0, int height = 0);

// Appends the category directory and creates it when needed.
std::string CategorizedDir(const std::string& output_dir,
                           const std::string& category);

// Windows file-name sanitizer shared by every generated name.
std::string SafeFileStem(const std::string& text);

// Renders the user's time format. YYYY follows the OS short-date pattern and
// calendar; only YYYY/MM/DD/HH/SS/dd tokens and filename-safe separators survive.
std::string FormattedTimeToken(const std::string& format,
                               const std::string& language);

class LocaleTable;
struct AppConfig;
// Detailed parameter explanations for the custom-name hint panel. Values that
// depend on the current config (time, index labels) are resolved on each call.
std::vector<std::string> NameHintDetailLines(const AppConfig& config,
                                            const LocaleTable& locale,
                                            bool desktop);

// pattern: %AppName% %AppProcessName% %time% %index% %part%
// Desktop patterns never receive AppName/AppProcessName and always require
// %part%. Window patterns always require %index%.
std::string CustomCaptureName(const std::string& pattern,
                              const std::string& app_name,
                              const std::string& process_name,
                              const std::string& index,
                              const std::string& part,
                              bool desktop);

// Legacy names keep their old shape when custom naming is off.
std::string ScreenCaptureFileName(const std::string& base_name, bool taskbar,
                                  const std::string& tick);
std::string DesktopCaptureFileName(const std::string& base_name,
                                   const std::string& part);
std::string WindowCaptureFileName(const std::string& title,
                                  const char* suffix);

// Current window variant labels for the given legacy suffix (A/B/mask).
std::string IndexLabelForSuffix(const char* suffix);

// Process name (leaf) of the window's owner, empty when unavailable.
std::string ProcessNameForWindow(void* hwnd);

// Capture functions record the window they are working on so the naming
// helpers can resolve %AppName% / %AppProcessName% without extra arguments.
void SetCurrentCaptureSource(void* hwnd);

}  // namespace cea

#endif
