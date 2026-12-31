#include "toast_xml.h"

namespace cea {
namespace {

const char* const kKinds[] = {"none", "inline", "hero", "logo_circle", "logo_square"};

std::string EscapeXml(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    switch (text[i]) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out += text[i]; break;
    }
  }
  return out;
}

std::string FileUri(const std::string& path) {
  std::string uri = "file:///";
  for (std::size_t i = 0; i < path.size(); ++i) {
    uri += (path[i] == '\\') ? '/' : path[i];
  }
  return uri;
}

bool ValidKind(const ToastImageSlot& slot) {
  const std::string& k = slot.kind;
  return k.empty() || k == "none" || k == "inline" || k == "hero" ||
         k == "logo_circle" || k == "logo_square";
}

bool AppendImage(const ToastImageSlot& slot, std::string* out) {
  if (slot.kind.empty() || slot.kind == "none" || slot.path.empty()) return true;
  std::string placement;
  std::string crop;
  if (slot.kind == "inline") placement = "inline";
  else if (slot.kind == "hero") placement = "hero";
  else if (slot.kind == "logo_circle") { placement = "appLogoOverride"; crop = "circle"; }
  else if (slot.kind == "logo_square") placement = "appLogoOverride";
  else return false;

  *out += "      <image src=\"" + EscapeXml(FileUri(slot.path)) + "\"";
  if (!placement.empty()) *out += " placement=\"" + placement + "\"";
  if (!crop.empty()) *out += " hint-crop=\"" + crop + "\"";
  *out += "/>\n";
  return true;
}

std::vector<std::string> SplitOptions(const std::string& text) {
  std::vector<std::string> options;
  std::string::size_type start = 0;
  while (start <= text.size()) {
    // One item per line, or separated by "|" / "," for compact input.
    const std::string::size_type bar = text.find_first_of("|,\r\n", start);
    std::string item = text.substr(start, bar == std::string::npos
        ? std::string::npos : bar - start);
    while (!item.empty() && (item[0] == ' ' || item[0] == '\t'))
      item.erase(0, 1);
    while (!item.empty() && (item[item.size() - 1] == ' ' ||
                            item[item.size() - 1] == '\t'))
      item.erase(item.size() - 1);
    if (!item.empty()) options.push_back(item);
    if (bar == std::string::npos) break;
    start = bar + 1;
  }
  return options;
}

// Win8.x accepts only legacy templates and one <image id="1">; the 2012 schema has <commands> but no <actions>.
// Custom labels travel in launch and body; the second image slot is kept only for configs shared with WinUI.
std::string BuildLegacyXml(const ToastRegions& regions) {
  const ToastImageSlot* image = 0;
  // Win8.x exposes exactly one image slot on the left.
  if (regions.show_image && !regions.image1.path.empty())
    image = &regions.image1;
  const bool has_commands =
      !regions.button1.empty() || !regions.button2.empty();
  std::string xml;
  xml += "<toast";
  if (has_commands) {
    const std::string launch = "button1=" + regions.button1 +
                               "&button2=" + regions.button2;
    xml += " launch=\"" + EscapeXml(launch) + "\"";
  }
  xml += ">\n";
  xml += "  <visual>\n";
  if (image) {
    xml += "    <binding template=\"ToastImageAndText02\">\n";
    xml += "      <image id=\"1\" src=\"" +
           EscapeXml(FileUri(image->path)) + "\" alt=\"\"/>\n";
  } else {
    xml += "    <binding template=\"ToastText02\">\n";
  }
  xml += "      <text id=\"1\">" + EscapeXml(regions.title) + "</text>\n";
  std::string body = regions.body;
  if (has_commands) {
    std::string labels;
    if (!regions.button1.empty()) labels = regions.button1;
    if (!regions.button2.empty()) {
      if (!labels.empty()) labels += "  |  ";
      labels += regions.button2;
    }
    if (!labels.empty()) body += "\n" + labels;
  }
  xml += "      <text id=\"2\">" + EscapeXml(body) + "</text>\n";
  xml += "    </binding>\n";
  xml += "  </visual>\n";
  if (has_commands) {
    xml += "  <commands scenario=\"alarm\">\n";
    if (!regions.button1.empty()) xml += "    <command id=\"snooze\"/>\n";
    if (!regions.button2.empty()) xml += "    <command id=\"dismiss\"/>\n";
    xml += "  </commands>\n";
  }
  xml += "</toast>\n";
  return xml;
}

}

const std::vector<std::string>& ToastImageKinds() {
  static const std::vector<std::string> kinds(kKinds, kKinds + 5);
  return kinds;
}

bool BuildToastXml(const ToastRegions& regions, std::string* out_xml,
                   std::string* error, ToastXmlFlavor flavor) {
  if (!ValidKind(regions.image1) || !ValidKind(regions.image2)) {
    if (error) *error = "unsupported image kind";
    return false;
  }
  if (flavor == ToastXmlFlavor::kLegacy) {
    if (out_xml) *out_xml = BuildLegacyXml(regions);
    return true;
  }

  const std::vector<std::string> options = SplitOptions(regions.dropdown);
  std::string xml = "<toast";
  if (!regions.launch.empty())
    xml += " launch=\"" + EscapeXml(regions.launch) + "\"";
  if (regions.scenario == "alarm" || regions.scenario == "reminder" ||
      regions.scenario == "incomingCall")
    xml += " scenario=\"" + regions.scenario + "\"";
  if (regions.duration == "short" || regions.duration == "long")
    xml += " duration=\"" + regions.duration + "\"";
  xml += ">\n";
  xml += "  <visual>\n";
  xml += "    <binding template=\"ToastGeneric\">\n";
  xml += "      <text>" + EscapeXml(regions.title) + "</text>\n";
  xml += "      <text>" + EscapeXml(regions.body) + "</text>\n";
  if (!regions.progress_value.empty()) {
    xml += "      <progress value=\"" + EscapeXml(regions.progress_value) + "\"";
    if (!regions.progress_title.empty())
      xml += " title=\"" + EscapeXml(regions.progress_title) + "\"";
    if (!regions.progress_status.empty())
      xml += " status=\"" + EscapeXml(regions.progress_status) + "\"";
    xml += "/>\n";
  }
  const std::string attribution = regions.attribution.empty()
      ? regions.source : regions.attribution;
  if (regions.show_attribution && !attribution.empty()) {
    xml += "      <text placement=\"attribution\">" +
           EscapeXml(attribution) + "</text>\n";
  }
  if (!AppendImage(regions.image1, &xml) || !AppendImage(regions.image2, &xml)) {
    if (error) *error = "unsupported image kind";
    return false;
  }
  xml += "    </binding>\n";
  xml += "  </visual>\n";
  if (regions.silent) xml += "  <audio silent=\"true\"/>\n";
  if (!options.empty() || !regions.button1.empty() ||
      !regions.button2.empty()) {
    xml += "  <actions>\n";
    if (!options.empty()) {
      xml += "    <input id=\"cea-select\" type=\"selection\" "
             "defaultInput=\"0\">\n";
      for (std::size_t i = 0; i < options.size(); ++i) {
        xml += "      <selection id=\"" + std::to_string(i) +
               "\" content=\"" + EscapeXml(options[i]) + "\"/>\n";
      }
      xml += "    </input>\n";
    }
    if (!regions.button1.empty()) {
      xml += "    <action content=\"" + EscapeXml(regions.button1) +
             "\" arguments=\"action=1\"";
      if (!options.empty()) xml += " hint-inputId=\"cea-select\"";
      xml += "/>\n";
    }
    if (!regions.button2.empty()) {
      xml += "    <action content=\"" + EscapeXml(regions.button2) +
             "\" arguments=\"action=2\"/>\n";
    }
    if (regions.button1.empty() && regions.button2.empty())
      xml += "    <action content=\"OK\" arguments=\"dismiss\"/>\n";
    xml += "  </actions>\n";
  }
  xml += "</toast>\n";
  if (out_xml) *out_xml = xml;
  return true;
}

}
