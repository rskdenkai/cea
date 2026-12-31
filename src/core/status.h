#ifndef CEA_CORE_STATUS_H
#define CEA_CORE_STATUS_H

#include <string>

namespace cea {

// C++11 result type; std::optional (C++17) is unavailable on the legacy chain.
struct Status {
  bool ok;
  const char* error_key;
  std::string detail;

  static Status Ok() { return Status{true, 0, std::string()}; }

  static Status Error(const char* key, const std::string& detail = std::string()) {
    return Status{false, key, detail};
  }

  bool Is(const char* key) const {
    return error_key != 0 && key != 0 && std::string(error_key) == key;
  }
};

}

#endif
