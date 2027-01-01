#ifndef CEA_CORE_TOAST_XML_H
#define CEA_CORE_TOAST_XML_H

#include <string>
#include <vector>

namespace cea {

struct ToastImageSlot {
  std::string path;
  std::string kind;
};

struct ToastRegions {
  std::string source;
  std::string aumid;
  std::string title;
  std::string body;
  std::string button1;
  std::string button2;
  std::string app_icon;
  std::string app_path;
  std::string attribution;
  std::string background_color;
  std::string scenario;
  std::string duration;
  std::string launch;
  std::string dropdown;
  std::string progress_value;
  std::string progress_status;
  std::string progress_title;
  bool silent;
  bool show_attribution;
  bool show_image;
  ToastImageSlot image1;
  ToastImageSlot image2;

  ToastRegions() : silent(false), show_attribution(false), show_image(true) {}
};

const std::vector<std::string>& ToastImageKinds();

enum class ToastXmlFlavor {
  kGeneric,
  kLegacy
};

bool BuildToastXml(const ToastRegions& regions, std::string* out_xml,
                   std::string* error,
                   ToastXmlFlavor flavor = ToastXmlFlavor::kGeneric);

}

#endif
