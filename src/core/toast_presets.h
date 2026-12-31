#ifndef CEA_CORE_TOAST_PRESETS_H
#define CEA_CORE_TOAST_PRESETS_H

namespace cea {

unsigned int ToastPresetCount();
const char* ToastPresetName(unsigned int index);
const char* ToastPresetXml(unsigned int index);

}

#endif
