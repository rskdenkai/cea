#ifndef CEA_CORE_CAPTURE_NAMING_H
#define CEA_CORE_CAPTURE_NAMING_H

#include <string>
#include <vector>

namespace cea {

// Folder names and pattern tokens are deliberately not localized.
extern const char* const kCategoryDialogs;
extern const char* const kCategoryExplorer;
extern const char* const kCategoryNotifications;

extern const char* const kNameTokenApp;
extern const char* const kNameTokenProcess;
extern const char* const kNameTokenTime;
extern const char* const kNameTokenIndex;
extern const char* const kNameTokenPart;
extern const char* const kNameVarsDesktop;
extern const char* const kNameVarsWindow;
extern const char* const kNameRequiredDesktop;
extern const char* const kNameRequiredWindow;

struct OutputPolicy {
  bool classify;
  bool custom_name;
  std::string window_pattern;
  std::string desktop_pattern;
  std::string time_format;
  std::string focused_label;
  std::string unfocused_label;
  std::string language;

  OutputPolicy();
};

void SetOutputPolicy(const OutputPolicy& policy);
const OutputPolicy& CurrentOutputPolicy();

struct AppConfig;
void ApplyOutputPolicy(const AppConfig& config);

std::string CategoryForWindow(void* hwnd, int width = 0, int height = 0);

std::string CategorizedDir(const std::string& output_dir,
                           const std::string& category);

std::string SafeFileStem(const std::string& text);

std::string FormattedTimeToken(const std::string& format,
                               const std::string& language);

class LocaleTable;
struct AppConfig;
std::vector<std::string> NameHintDetailLines(const AppConfig& config,
                                            const LocaleTable& locale,
                                            bool desktop);

std::string CustomCaptureName(const std::string& pattern,
                              const std::string& app_name,
                              const std::string& process_name,
                              const std::string& index,
                              const std::string& part,
                              bool desktop);

std::string ScreenCaptureFileName(const std::string& base_name, bool taskbar,
                                  const std::string& tick);
std::string DesktopCaptureFileName(const std::string& base_name,
                                   const std::string& part);
std::string WindowCaptureFileName(const std::string& title,
                                  const char* suffix);

std::string IndexLabelForSuffix(const char* suffix);

std::string ProcessNameForWindow(void* hwnd);

void SetCurrentCaptureSource(void* hwnd);

}

#endif
