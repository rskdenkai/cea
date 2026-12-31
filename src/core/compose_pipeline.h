#ifndef CEA_CORE_COMPOSE_PIPELINE_H
#define CEA_CORE_COMPOSE_PIPELINE_H

#include "config.h"
#include "status.h"

#include <string>

namespace cea {

struct ComposeOptions {
  std::string white_image;
  std::string black_image;
  std::string output_dir;
  std::string output_name;
  std::string output_path;
  bool crop_transparent;
  bool pad_even;

  ComposeOptions()
      : output_name("CEA"), crop_transparent(true), pad_even(true) {}
};

Status RunComposePipeline(const ComposeOptions& options, std::string* out_path,
                          std::string* diagnostic);

ComposeOptions MakeComposeOptions(const AppConfig& config);
bool ComposeConfigured(const AppConfig& config);

}

#endif
