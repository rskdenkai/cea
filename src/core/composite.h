#ifndef CEA_CORE_COMPOSITE_H
#define CEA_CORE_COMPOSITE_H

#include "image_buffer.h"
#include "status.h"

namespace cea {

Status DifferentiateAlpha(const RgbaImage& white, const RgbaImage& black,
                          RgbaImage* out);

RgbaImage CropToOpaqueBounds(const RgbaImage& image);

RgbaImage PadToEven(const RgbaImage& image);

}

#endif
