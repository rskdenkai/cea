#include "capture_naming.h"

#include "config.h"
#include "dynamic_library.h"
#include "locale.h"
#include "system_language.h"
#include "text_io.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>

namespace cea {
namespace {

const char* const kAllowedSeparators = ".-_ ()[]+~,'";

OutputPolicy g_policy;
std::string g_context_app;
std::string g_context_process;

bool IsSeparator(char c) {
  for (const char* p = kAllowedSeparators; *p; ++p) {
    if (c == *p) return true;
  }
  return false;
}

std::string Two(int value) {
  char buffer[8] = {0};
  std::snprintf(buffer, sizeof(buffer), "%02d", value);
  return std::string(buffer);
}

std::string Four(int value) {
  char buffer[16] = {0};
  std::snprintf(buffer, sizeof(buffer), "%04d", value);
  return std::string(buffer);
}

// The OS short-date pattern (Region > Formats > Short date) decides whether
// YYYY carries an era. GetDateFormatW then applies the user's calendar, so
// wareki, Buddhist, ROC and Gregorian years all work without per-locale code.
std::wstring ShortDateYearPicture() {
  wchar_t picture[128] = {0};
  const int length = ::GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE,
                                      picture, 128);
  if (length <= 1) return L"yyyy";
  bool era = false;
  bool year = false;
  for (int i = 0; i + 1 < length; ++i) {
    const wchar_t c = picture[i];
    if (c == L'g' || c == L'G') era = true;
    else if (c == L'y' || c == L'Y') year = true;
  }
  if (!year) return L"yyyy";
  return era ? L"ggyyyy" : L"yyyy";
}

std::string LocalizedYear(const SYSTEMTIME& now) {
  const std::wstring picture = ShortDateYearPicture();
  wchar_t buffer[64] = {0};
  const int length = ::GetDateFormatW(LOCALE_USER_DEFAULT, 0, &now,
                                      picture.c_str(), buffer, 64);
  if (length <= 1) return Four(now.wYear);
  return WideToUtf8(std::wstring(buffer, length - 1));
}

std::string WeekdayToken(int weekday, const std::string& language) {
  // SYSTEMTIME::wDayOfWeek: 0 = Sunday.
  static const char* const kEnglish[] = {"Sun", "Mon", "Tue", "Wed",
                                         "Thu", "Fri", "Sat"};
  static const char* const kChinese[] = {"\xE6\x97\xA5", "\xE4\xB8\x80",
      "\xE4\xBA\x8C", "\xE4\xB8\x89", "\xE5\x9B\x9B", "\xE4\xBA\x94",
      "\xE5\x85\xAD"};
  static const char* const kJapanese[] = {"\xE6\x97\xA5", "\xE6\x9C\x88",
      "\xE7\x81\xAB", "\xE6\xB0\xB4", "\xE6\x9C\xA8", "\xE9\x87\x91",
      "\xE5\x9C\x9F"};
  if (weekday < 0 || weekday > 6) weekday = 0;
  const char* const* table = kEnglish;
  if (language.compare(0, 2, "zh") == 0) table = kChinese;
  else if (language.compare(0, 2, "ja") == 0) table = kJapanese;
  return std::string(table[weekday]);
}

std::string WindowTitleUtf8(HWND hwnd) {
  if (!hwnd) return std::string();
  wchar_t buffer[512] = {0};
  ::GetWindowTextW(hwnd, buffer, 512);
  return SafeFileStem(WideToUtf8(std::wstring(buffer)));
}

std::string LeafNameLower(const std::wstring& path) {
  std::wstring::size_type slash = path.find_last_of(L"\\/");
  std::wstring leaf = slash == std::wstring::npos ? path : path.substr(slash + 1);
  for (std::size_t i = 0; i < leaf.size(); ++i) {
    if (leaf[i] >= L'A' && leaf[i] <= L'Z') leaf[i] += 32;
  }
  return WideToUtf8(leaf);
}

bool StartsWithToken(const std::string& text, std::size_t at,
                     const char* token) {
  for (std::size_t i = 0; token[i]; ++i) {
    if (at + i >= text.size() || text[at + i] != token[i]) return false;
  }
  return true;
}

std::string ReplaceToken(std::string text, const char* token,
                         const std::string& value) {
  const std::string key = std::string("%") + token + "%";
  std::string out;
  std::size_t cursor = 0;
  for (;;) {
    const std::size_t hit = text.find(key, cursor);
    if (hit == std::string::npos) {
      out.append(text, cursor, std::string::npos);
      return out;
    }
    out.append(text, cursor, hit - cursor);
    out += value;
    cursor = hit + key.size();
  }
}

bool HasToken(const std::string& pattern, const char* token) {
  return pattern.find(std::string("%") + token + "%") != std::string::npos;
}

std::wstring WideDir(const std::string& path) {
  std::wstring wide = Utf8ToWide(path);
  for (std::size_t i = 0; i < wide.size(); ++i) {
    if (wide[i] == L'/') wide[i] = L'\\';
  }
  return wide;
}

}  // namespace

const char* const kCategoryDialogs = "Dialogs";
const char* const kCategoryExplorer = "Explorer";
const char* const kCategoryNotifications = "Notifications";

OutputPolicy::OutputPolicy()
    : classify(false), custom_name(false),
      window_pattern("%AppName%_%index%"),
      desktop_pattern("desktop_%part%.png"),
      time_format("YYYYMMDD_HHMMSS"),
      focused_label("A"), unfocused_label("B") {}

void SetOutputPolicy(const OutputPolicy& policy) { g_policy = policy; }
const OutputPolicy& CurrentOutputPolicy() { return g_policy; }

void ApplyOutputPolicy(const AppConfig& config) {
  OutputPolicy policy;
  policy.classify = config.experimental_file_sort;
  policy.custom_name = config.custom_file_name;
  if (!config.file_name_pattern.empty())
    policy.window_pattern = config.file_name_pattern;
  if (!config.desktop_name_pattern.empty())
    policy.desktop_pattern = config.desktop_name_pattern;
  if (!config.file_name_time_format.empty())
    policy.time_format = config.file_name_time_format;
  policy.focused_label = config.file_name_focused;
  policy.unfocused_label = config.file_name_unfocused;
  policy.language = config.language.empty() || config.language == "auto"
      ? SystemLanguageCode() : config.language;
  SetOutputPolicy(policy);
}

void SetCurrentCaptureSource(void* hwnd) {
  g_context_app = WindowTitleUtf8(static_cast<HWND>(hwnd));
  g_context_process = ProcessNameForWindow(hwnd);
}

std::string SafeFileStem(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size() && out.size() < 120; ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 32) continue;
    if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' ||
        c == '"' || c == '<' || c == '>' || c == '|' || c == '%') continue;
    out.push_back(static_cast<char>(c));
  }
  while (!out.empty() &&
         (out[out.size() - 1] == ' ' || out[out.size() - 1] == '.')) {
    out.erase(out.size() - 1);
  }
  return out;
}

std::string FormattedTimeToken(const std::string& format,
                               const std::string& language) {
  SYSTEMTIME now;
  ::GetLocalTime(&now);
  std::string out;
  bool time_started = false;
  for (std::size_t i = 0; i < format.size() && out.size() < 64;) {
    if (StartsWithToken(format, i, "YYYY")) {
      out += LocalizedYear(now);
      i += 4;
      continue;
    }
    if (StartsWithToken(format, i, "MM")) {
      out += Two(time_started ? now.wMinute : now.wMonth);
      i += 2;
      continue;
    }
    if (StartsWithToken(format, i, "DD")) {
      out += Two(now.wDay); i += 2; continue;
    }
    if (StartsWithToken(format, i, "HH")) {
      out += Two(now.wHour); time_started = true; i += 2; continue;
    }
    if (StartsWithToken(format, i, "SS")) {
      out += Two(now.wSecond); i += 2; continue;
    }
    if (StartsWithToken(format, i, "dd")) {
      out += WeekdayToken(now.wDayOfWeek, language); i += 2; continue;
    }
    // Only legal, filename-safe separators pass; stray letters/digits are
    // ignored so the format can never inject an arbitrary name fragment.
    if (IsSeparator(format[i])) out.push_back(format[i]);
    ++i;
  }
  return SafeFileStem(out);
}

std::vector<std::string> NameHintDetailLines(const AppConfig& config,
                                            const LocaleTable& locale,
                                            bool desktop) {
  std::vector<std::string> lines;
  if (!desktop) {
    lines.push_back(locale.Format(keys::kSettingsNameHintApp,
                                  "Crazy Error Asseter"));
    lines.push_back(locale.Format(keys::kSettingsNameHintProcess, "CEA.exe"));
  }
  const std::string format = config.file_name_time_format.empty()
      ? std::string("YYYYMMDD_HHMMSS") : config.file_name_time_format;
  const std::string language = config.language.empty() ||
      config.language == "auto" ? SystemLanguageCode() : config.language;
  lines.push_back(locale.Format(keys::kSettingsNameHintTime,
                                FormattedTimeToken(format, language)));
  const std::string focused = config.file_name_focused.empty()
      ? std::string("A") : config.file_name_focused;
  const std::string unfocused = config.file_name_unfocused.empty()
      ? std::string("B") : config.file_name_unfocused;
  lines.push_back(locale.Format(keys::kSettingsNameHintIndex,
      "\"" + focused + "\", \"" + unfocused + "\""));
  if (desktop) lines.push_back(locale.Get(keys::kSettingsNameHintPart));
  return lines;
}

std::string CustomCaptureName(const std::string& pattern,
                              const std::string& app_name,
                              const std::string& process_name,
                              const std::string& index,
                              const std::string& part,
                              bool desktop) {
  std::string text = pattern.empty()
      ? (desktop ? "desktop_%part%.png" : "%AppName%_%index%") : pattern;
  const std::string app = desktop ? std::string()
                                  : SafeFileStem(
                                        app_name.empty() ? g_context_app : app_name);
  const std::string process = desktop ? std::string()
                                      : SafeFileStem(
                                            process_name.empty() ? g_context_process
                                                                 : process_name);
  const std::string time_value = FormattedTimeToken(g_policy.time_format,
                                                    g_policy.language);
  text = ReplaceToken(text, "AppName", app);
  text = ReplaceToken(text, "AppProcessName", process);
  text = ReplaceToken(text, "time", time_value);
  text = ReplaceToken(text, "index", SafeFileStem(index));
  text = ReplaceToken(text, "part", SafeFileStem(part));
  // index is mandatory for window shots, part for desktop shots.
  if (desktop && !HasToken(pattern, "part")) text += "_" + SafeFileStem(part);
  if (!desktop && !HasToken(pattern, "index")) text += "_" + SafeFileStem(index);
  std::string stem = SafeFileStem(text);
  const std::size_t dot = stem.rfind('.');
  const std::string suffix = dot == std::string::npos
      ? std::string() : stem.substr(dot);
  const bool png = suffix == ".png" || suffix == ".PNG";
  // Captures are always PNG. Only a known image extension is stripped; a dot
  // inside a time format (2026.12.30) must stay part of the name.
  if (!png && (suffix == ".jpg" || suffix == ".jpeg" || suffix == ".bmp" ||
               suffix == ".gif" || suffix == ".tif" || suffix == ".xml")) {
    stem.erase(dot);
  }
  if (!png) stem += ".png";
  return stem.empty() ? std::string("CEA.png") : stem;
}

std::string IndexLabelForSuffix(const char* suffix) {
  if (!suffix) return std::string();
  const std::string value(suffix);
  if (value == "A") return g_policy.focused_label.empty()
      ? std::string("A") : g_policy.focused_label;
  if (value == "B") return g_policy.unfocused_label.empty()
      ? std::string("B") : g_policy.unfocused_label;
  return value;  // "mask" and any other variant keep their legacy label.
}

std::string ScreenCaptureFileName(const std::string& base_name, bool taskbar,
                                  const std::string& tick) {
  if (!g_policy.custom_name) {
    return base_name + (taskbar ? "_taskbar_" : "_") + tick + ".png";
  }
  static unsigned int sequence = 0;
  ++sequence;
  const std::string index = std::to_string(
      static_cast<unsigned long>(sequence));
  SetCurrentCaptureSource(::GetForegroundWindow());
  return CustomCaptureName(g_policy.window_pattern, g_context_app,
                           g_context_process, index,
                           taskbar ? "taskbar" : "full", false);
}

std::string DesktopCaptureFileName(const std::string& base_name,
                                   const std::string& part) {
  if (!g_policy.custom_name) {
    return base_name + "_desktop_" + part + ".png";
  }
  g_context_app.clear();
  g_context_process.clear();
  return CustomCaptureName(g_policy.desktop_pattern, std::string(),
                           std::string(), std::string(), part, true);
}

std::string WindowCaptureFileName(const std::string& title,
                                  const char* suffix) {
  if (!g_policy.custom_name) return title + "_" + suffix + ".png";
  return CustomCaptureName(g_policy.window_pattern, title, std::string(),
                           IndexLabelForSuffix(suffix), std::string(), false);
}

std::string ProcessNameForWindow(void* hwnd) {
  if (!hwnd) return std::string();
  DWORD pid = 0;
  ::GetWindowThreadProcessId(static_cast<HWND>(hwnd), &pid);
  if (!pid) return std::string();
  HANDLE process = ::OpenProcess(0x0400 /* PROCESS_QUERY_INFORMATION */,
                                 FALSE, pid);
  if (!process) return std::string();
  DynamicLibrary kernel;
  typedef BOOL(WINAPI* FnQueryFullProcessImageNameW)(HANDLE, DWORD, LPWSTR,
                                                      PDWORD);
  FnQueryFullProcessImageNameW query =
      kernel.Open("kernel32.dll")
          ? kernel.ProcAs<FnQueryFullProcessImageNameW>(
                "QueryFullProcessImageNameW") : 0;
  std::wstring path;
  if (query) {
    wchar_t buffer[MAX_PATH] = {0};
    DWORD size = MAX_PATH;
    if (query(process, 0, buffer, &size))
      path = std::wstring(buffer, size);
  }
  if (path.empty()) {
    DynamicLibrary psapi;
    typedef DWORD(WINAPI* FnGetModuleFileNameExW)(HANDLE, HMODULE, LPWSTR,
                                                   DWORD);
    FnGetModuleFileNameExW get_name =
        psapi.Open("psapi.dll")
            ? psapi.ProcAs<FnGetModuleFileNameExW>("GetModuleFileNameExW") : 0;
    if (get_name) {
      wchar_t buffer[MAX_PATH] = {0};
      const DWORD length = get_name(process, 0, buffer, MAX_PATH);
      if (length) path = std::wstring(buffer, length);
    }
  }
  ::CloseHandle(process);
  return path.empty() ? std::string() : LeafNameLower(path);
}

std::string CategoryForWindow(void* hwnd, int width, int height) {
  if (!g_policy.classify) return std::string();
  HWND target = static_cast<HWND>(hwnd);
  if (!target) return std::string();
  wchar_t cls[128] = {0};
  ::GetClassNameW(target, cls, 128);
  const std::string process = ProcessNameForWindow(hwnd);
  // Windows 8+ toast hosts are CoreWindows owned by the shell experience;
  // classic balloon tips are tooltips_class32. Both are notification sources.
  const bool core_window = ::lstrcmpW(cls, L"Windows.UI.Core.CoreWindow") == 0;
  const bool shell_host =
      process == "shellexperiencehost.exe" ||
      process == "actioncenterserver.exe" ||
      process == "notificationcontroller.exe" ||
      process == "explorer.exe";
  if ((core_window && shell_host) ||
      ::lstrcmpW(cls, L"tooltips_class32") == 0 ||
      ::lstrcmpW(cls, L"Windows.UI.Composition.DesktopWindowContentBridge") == 0) {
    return kCategoryNotifications;
  }
  if (::lstrcmpW(cls, L"Shell_TrayWnd") == 0 || process == "explorer.exe") {
    return kCategoryExplorer;
  }
  if (width <= 0 || height <= 0) {
    RECT rect = {0, 0, 0, 0};
    if (::GetWindowRect(target, &rect)) {
      width = rect.right - rect.left;
      height = rect.bottom - rect.top;
    }
  }
  // Compact windows are dialogs; larger ones stay in the root ("Others").
  if (width > 0 && height > 0 && width <= 800 && height <= 600) {
    return kCategoryDialogs;
  }
  return std::string();
}

std::string CategorizedDir(const std::string& output_dir,
                           const std::string& category) {
  if (!g_policy.classify || category.empty() || output_dir.empty())
    return output_dir;
  const std::wstring wide = WideDir(JoinPath(output_dir, category));
  if (::GetFileAttributesW(wide.c_str()) == INVALID_FILE_ATTRIBUTES) {
    ::CreateDirectoryW(wide.c_str(), 0);
  }
  return JoinPath(output_dir, category);
}

}  // namespace cea
