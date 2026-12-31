#ifndef CEA_CORE_CAPTURE_WIN_H
#define CEA_CORE_CAPTURE_WIN_H

#include "status.h"

#include <string>

namespace cea {

Status CaptureTaskbarToPng(const std::string& output_dir,
                           const std::string& base_name,
                           std::string* out_path, std::string* diagnostic);

Status CaptureToPng(const std::string& output_dir, const std::string& base_name,
                    bool foreground_window, std::string* out_path,
                    std::string* diagnostic, void* target_hwnd = 0);

}

#endif
