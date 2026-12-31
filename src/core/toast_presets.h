#ifndef CEA_CORE_TOAST_PRESETS_H
#define CEA_CORE_TOAST_PRESETS_H

namespace cea {

// Editable Toast++ style sample payloads offered by the custom XML page.
unsigned int ToastPresetCount();
const char* ToastPresetName(unsigned int index);
const char* ToastPresetXml(unsigned int index);

}  // namespace cea

#endif
