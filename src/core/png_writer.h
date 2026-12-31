#ifndef CEA_CORE_PNG_WRITER_H
#define CEA_CORE_PNG_WRITER_H

#include "image_buffer.h"

#include <string>

namespace cea {

bool WritePngRgba(const std::string& path, const RgbaImage& image,
                  std::string* error);

}

#endif
