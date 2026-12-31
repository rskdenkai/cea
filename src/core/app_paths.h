#ifndef CEA_CORE_APP_PATHS_H
#define CEA_CORE_APP_PATHS_H

#include <string>

namespace cea {

struct AppPaths {
  std::string exe_path;
  std::string exe_dir;
  std::string base_dir;
  std::string locale_root;
  // <program root>\lang, next to CEA.exe and config.ini.
  std::string external_locale_root;
  std::string res_root;
  std::string config_path;
};

AppPaths ResolveAppPaths(std::string* diagnostic);

}

#endif
