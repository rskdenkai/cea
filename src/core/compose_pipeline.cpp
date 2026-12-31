#include "compose_pipeline.h"

#include "composite.h"
#include "image_buffer.h"
#include "png_writer.h"
#include "text_io.h"
#include "ui_keys.h"

namespace cea {

Status RunComposePipeline(const ComposeOptions& options, std::string* out_path,
                          std::string* diagnostic) {
  if (out_path) out_path->clear();
  if (diagnostic) diagnostic->clear();

  std::string err;
  RgbaImage white;
  if (!LoadImageFileRgba(options.white_image, &white, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageLoad, options.white_image);
  }
  RgbaImage black;
  if (!LoadImageFileRgba(options.black_image, &black, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageLoad, options.black_image);
  }

  RgbaImage composed;
  const Status composed_status = DifferentiateAlpha(white, black, &composed);
  if (!composed_status.ok) return composed_status;

  if (options.crop_transparent) composed = CropToOpaqueBounds(composed);
  if (options.pad_even) composed = PadToEven(composed);
  if (composed.Empty()) {
    if (diagnostic) *diagnostic = "result is fully transparent";
    return Status::Error(keys::kLogErrorCaptureFailed);
  }

  const std::string path = options.output_path.empty()
      ? JoinPath(options.output_dir, options.output_name + ".png")
      : options.output_path;
  if (!WritePngRgba(path, composed, &err)) {
    if (diagnostic) *diagnostic = err;
    return Status::Error(keys::kLogErrorImageWrite, path);
  }
  if (out_path) *out_path = path;
  return Status::Ok();
}

ComposeOptions MakeComposeOptions(const AppConfig& config) {
  ComposeOptions options;
  options.white_image = config.white_image;
  options.black_image = config.black_image;
  options.output_dir = config.output_dir;
  options.output_name = config.output_name.empty() ? "CEA" : config.output_name;
  options.output_path = config.compose_output_path;
  options.crop_transparent = config.crop_transparent;
  options.pad_even = config.pad_even;
  return options;
}

bool ComposeConfigured(const AppConfig& config) {
  return !config.white_image.empty() && !config.black_image.empty();
}

}
