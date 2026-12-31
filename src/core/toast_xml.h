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
  // Win10+ shows source in the header and attribution in the lower-left corner.
  std::string attribution;
  // Win8.x reads the toast background from <exe>.VisualElementsManifest.xml.
  std::string background_color;
  // Win10+ ToastGeneric extras (see upper/toastpp sample XML).
  std::string scenario;
  std::string duration;
  std::string launch;
  std::string dropdown;         // "|" separated <selection> labels.
  std::string progress_value;   // 0..1 or "indeterminate".
  std::string progress_status;
  std::string progress_title;
  bool silent;
  bool show_attribution;
  // Win8.x has one left-side image slot; this toggles it without hiding the path.
  bool show_image;
  ToastImageSlot image1;
  ToastImageSlot image2;

  ToastRegions() : silent(false), show_attribution(true), show_image(true) {}
};

const std::vector<std::string>& ToastImageKinds();

// Win10+ uses ToastGeneric; Win8/8.1 only accept ToastText02 / ToastImageAndText02 and ignore ToastGeneric.
enum class ToastXmlFlavor {
  kGeneric,
  kLegacy
};

bool BuildToastXml(const ToastRegions& regions, std::string* out_xml,
                   std::string* error,
                   ToastXmlFlavor flavor = ToastXmlFlavor::kGeneric);

}

#endif
