#include "message_box.h"

#include "../core/ui_keys.h"
#include "../core/win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace cea {
namespace reliveex {

Status ShowLegacyDialog(const DialogContent& content, const LocaleTable& table,
                        void* parent_hwnd, int* out_button) {
  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));

  MSGBOXPARAMSW params;
  ZeroMemory(&params, sizeof(params));
  params.cbSize = sizeof(params);
  params.hwndOwner = reinterpret_cast<HWND>(parent_hwnd);
  params.hInstance = 0;
  params.lpszText = body.c_str();
  params.lpszCaption = title.c_str();
  params.dwStyle = MB_OK | MB_ICONINFORMATION;
  params.lpszIcon = 0;
  params.dwContextHelpId = 0;
  params.lpfnMsgBoxCallback = 0;
  params.dwLanguageId = 0;

  const int result = ::MessageBoxIndirectW(&params);
  if (out_button) *out_button = result;
  return result == 0 ? Status::Error(keys::kLogErrorGeneric) : Status::Ok();
}

}
}
