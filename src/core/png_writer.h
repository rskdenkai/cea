#ifndef CEA_CORE_PNG_WRITER_H
#define CEA_CORE_PNG_WRITER_H

#include "image_buffer.h"

#include <string>

namespace cea {

// Pure C++11, no zlib / libpng / Win32 dependency.
bool WritePngRgba(const std::string& path, const RgbaImage& image,
                  std::string* error);

}

#endif
