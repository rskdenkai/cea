#ifndef CEA_CORE_APP_USER_MODEL_ID_H
#define CEA_CORE_APP_USER_MODEL_ID_H

#include "status.h"

#include <string>

namespace cea {

Status SetExplicitAppUserModelId(const std::string& aumid, std::string* diagnostic);

}

#endif
