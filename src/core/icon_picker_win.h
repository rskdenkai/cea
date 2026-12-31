#ifndef CEA_CORE_ICON_PICKER_WIN_H
#define CEA_CORE_ICON_PICKER_WIN_H

#include <string>
#include <vector>

namespace cea {

enum IconPickResult {
  kIconPickCancelled = 0,
  kIconPickOk = 1,
  kIconPickUnsupported = 2
};

// shell32!PickIconDlg (ordinal 62); XP+, Unicode only.
IconPickResult PickSystemIcon(void* owner, const std::string& initial_path,
                              int initial_index, std::string* path, int* index);

std::string MakeIconSpec(const std::string& path, int index);
void ParseIconSpec(const std::string& spec, std::string* path, int* index);

// Reads a .ico file, or extracts the index-th RT_GROUP_ICON from a module and
// assembles an equivalent .ico blob for the UAC resource patcher.
bool ReadIconSpecAsIco(const std::string& spec,
                       std::vector<unsigned char>* ico);

}
#endif
