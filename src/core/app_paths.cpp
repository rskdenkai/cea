#include "app_paths.h"

#include "embedded_assets.h"
#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vector>

namespace cea {
namespace {

void Note(std::string* diagnostic, const std::string& text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

bool FileExists(const std::string& path) {
  const std::wstring wide = Utf8ToWide(path);
  if (wide.empty()) return false;
  return ::GetFileAttributesW(wide.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string ParentDir(const std::string& path) {
  const std::string::size_type slash = path.find_last_of("/\\");
  if (slash == std::string::npos) return std::string();
  if (slash == 0) return path.substr(0, 1);
  std::string result = path.substr(0, slash);
  while (result.size() > 3 && (result[result.size() - 1] == '/' ||
                               result[result.size() - 1] == '\\')) {
    result.erase(result.size() - 1);
  }
  return result;
}

}

AppPaths ResolveAppPaths(std::string* diagnostic) {
  AppPaths paths;
  if (diagnostic) diagnostic->clear();

  wchar_t buffer[MAX_PATH];
  const DWORD length = ::GetModuleFileNameW(0, buffer, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    Note(diagnostic, "GetModuleFileNameW failed");
    return paths;
  }
  buffer[length] = L'\0';
  paths.exe_path = WideToUtf8(std::wstring(buffer, length));
  paths.exe_dir = ParentDir(paths.exe_path);

  std::vector<std::string> roots;
  std::string cursor = paths.exe_dir;
  for (int depth = 0; depth < 7 && !cursor.empty(); ++depth) {
    roots.push_back(cursor);
    const std::string up = ParentDir(cursor);
    if (up.empty() || up == cursor) break;
    cursor = up;
  }

  // config.ini always lives in the program root (next to CEA.exe), so walk up from exe_dir instead of assuming one level up.
  std::string program_root = paths.exe_dir;
  for (std::size_t i = 0; i < roots.size(); ++i) {
    if (FileExists(JoinPath(roots[i], "CEA.exe"))) {
      program_root = roots[i];
      break;
    }
  }
  paths.config_path = JoinPath(program_root, "config.ini");

  // Loose locales override the embedded RCDATA tables when lang\ exists.
  if (ExternalLocaleEnabled()) {
    paths.external_locale_root = JoinPath(program_root, "lang");
    Note(diagnostic, "external locale root: " + paths.external_locale_root);
  }

  wchar_t cwd[MAX_PATH];
  const DWORD cwd_length = ::GetCurrentDirectoryW(MAX_PATH, cwd);
  if (cwd_length > 0 && cwd_length < MAX_PATH) {
    roots.push_back(WideToUtf8(std::wstring(cwd, cwd_length)));
  }

  for (std::size_t i = 0; i < roots.size(); ++i) {
    if (roots[i].empty()) continue;
    const std::string res_root = JoinPath(roots[i], "resources");
    const std::string locale_root = JoinPath(res_root, "lang");
    if (FileExists(JoinPath(locale_root, "en-US.json"))) {
      paths.base_dir = roots[i];
      paths.res_root = res_root;
      paths.locale_root = locale_root;
      Note(diagnostic, "resource root: " + roots[i]);
      break;
    }
  }

  if (paths.base_dir.empty()) {
    paths.base_dir = paths.exe_dir;
    paths.res_root = JoinPath(paths.exe_dir, "resources");
    paths.locale_root = JoinPath(paths.res_root, "lang");
    Note(diagnostic, "resources/lang/ not found near executable");
  }
  if (ExternalLocaleEnabled()) paths.locale_root = paths.external_locale_root;
  return paths;
}

}
