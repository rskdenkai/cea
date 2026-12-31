#include "dialog_custom_win.h"

#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace cea {
namespace {

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

struct CbtContext {
  HICON title_icon;
  HICON body_icon;
  HFONT font;
  bool owns_title_icon;
};

CbtContext* g_context = 0;
HHOOK g_hook = 0;

BOOL CALLBACK SetFontOnChild(HWND child, LPARAM data) {
  ::SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(data), TRUE);
  return TRUE;
}

BOOL CALLBACK ReplaceBodyIcon(HWND child, LPARAM data) {
  wchar_t name[64] = {0};
  ::GetClassNameW(child, name, 64);
  if (::lstrcmpW(name, L"Static") != 0) return TRUE;
  const LONG style = ::GetWindowLongW(child, GWL_STYLE);
  if ((style & SS_ICON) != SS_ICON) return TRUE;
  ::SendMessageW(child, STM_SETICON, static_cast<WPARAM>(data), 0);
  return FALSE;
}

LRESULT CALLBACK CbtProc(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HCBT_ACTIVATE && g_context) {
    HWND hwnd = reinterpret_cast<HWND>(wparam);
    wchar_t name[64] = {0};
    ::GetClassNameW(hwnd, name, 64);
    if (::lstrcmpW(name, L"#32770") == 0) {
      if (g_context->title_icon) {
        ::SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                       reinterpret_cast<LPARAM>(g_context->title_icon));
        ::SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                       reinterpret_cast<LPARAM>(g_context->title_icon));
      }
      if (g_context->body_icon) {
        ::EnumChildWindows(hwnd, &ReplaceBodyIcon,
                           reinterpret_cast<LPARAM>(g_context->body_icon));
      }
      if (g_context->font) {
        ::SendMessageW(hwnd, WM_SETFONT,
                       reinterpret_cast<WPARAM>(g_context->font), TRUE);
        ::EnumChildWindows(hwnd, &SetFontOnChild,
                           reinterpret_cast<LPARAM>(g_context->font));
      }
    }
  }
  return ::CallNextHookEx(g_hook, code, wparam, lparam);
}

// LoadIconW with a predefined IDI_* returns a shared icon that must not be destroyed.
HICON LoadSystemTitleIcon(const std::string& kind) {
  const wchar_t* id = 0;
  if (kind == "info") id = IDI_INFORMATION;
  else if (kind == "warning") id = IDI_WARNING;
  else if (kind == "error") id = IDI_ERROR;
  else if (kind == "question") id = IDI_QUESTION;
  if (!id) return 0;
  return ::LoadIconW(0, id);
}

HICON LoadIconResource(const std::string& path, int index, bool large) {
  if (path.empty()) return 0;
  const std::wstring wide = Utf8ToWide(path);
  HICON icon = 0;
  HICON* out = large ? &icon : 0;
  HICON* small_out = large ? 0 : &icon;
  if (::ExtractIconExW(wide.c_str(), index, out, small_out, 1) == 0) return 0;
  return icon;
}

HFONT CreateDialogFont(const DialogCustomization& custom) {
  if (custom.font_face.empty() && custom.font_size <= 0) return 0;
  const std::wstring face = Utf8ToWide(custom.font_face);
  return ::CreateFontW(
      custom.font_size > 0 ? -::MulDiv(custom.font_size, 96, 72) : 0,
      0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE,
      face.empty() ? 0 : face.c_str());
}

}

DialogCustomization::DialogCustomization()
    : title_icon_index(0), body_icon_index(0), font_size(0) {}

unsigned int CountIconsInFile(const std::string& path) {
  if (path.empty()) return 0;
  const std::wstring wide = Utf8ToWide(path);
  const unsigned int count = ::ExtractIconExW(wide.c_str(), -1, 0, 0, 0);
  return count > 4096 ? 4096 : count;
}

std::vector<std::string> IconIndexChoices(const std::string& path) {
  std::vector<std::string> choices;
  const unsigned int count = CountIconsInFile(path);
  for (unsigned int i = 0; i < count; ++i) {
    choices.push_back(std::to_string(static_cast<unsigned long>(i)));
  }
  return choices;
}

Status ShowCustomDialog(const DialogCustomization& custom,
                        const DialogContent& content,
                        const LocaleTable& table, void* parent_hwnd,
                        std::string* diagnostic) {
  if (diagnostic) diagnostic->clear();

  const std::wstring title = Utf8ToWide(content.title.Resolve(table));
  const std::wstring body = Utf8ToWide(content.content.Resolve(table));
  const unsigned int style = content.icon_flags | content.button_flags;

  MSGBOXPARAMSW params;
  ZeroMemory(&params, sizeof(params));
  params.cbSize = sizeof(params);
  params.hwndOwner = static_cast<HWND>(parent_hwnd);
  params.hInstance = 0;
  params.lpszText = body.c_str();
  params.lpszCaption = title.c_str();
  const bool use_body_icon = !custom.body_icon_path.empty();
  params.dwStyle = style | (use_body_icon ? MB_USERICON : 0);
  // MB_USERICON needs lpszIcon; a placeholder lets the system create the SS_ICON control the WH_CBT hook replaces.
  params.lpszIcon = use_body_icon ? MAKEINTRESOURCEW(32512) : 0;
  params.dwContextHelpId = 0;
  params.lpfnMsgBoxCallback = 0;
  params.dwLanguageId = 0;

  CbtContext context;
  ZeroMemory(&context, sizeof(context));
  context.title_icon = LoadIconResource(custom.title_icon_path,
                                        custom.title_icon_index, false);
  context.owns_title_icon = context.title_icon != 0;
  if (!context.title_icon && custom.title_icon_kind != "custom" &&
      custom.title_icon_kind != "none") {
    context.title_icon = LoadSystemTitleIcon(custom.title_icon_kind);
    context.owns_title_icon = false;
  }
  context.body_icon = LoadIconResource(custom.body_icon_path,
                                       custom.body_icon_index, true);
  context.font = CreateDialogFont(custom);
  g_context = &context;
  g_hook = ::SetWindowsHookExW(WH_CBT, &CbtProc, 0, ::GetCurrentThreadId());

  ::MessageBoxIndirectW(&params);

  const bool had_hook = g_hook != 0;
  if (g_hook) ::UnhookWindowsHookEx(g_hook);
  g_hook = 0;
  g_context = 0;
  if (context.title_icon && context.owns_title_icon) ::DestroyIcon(context.title_icon);
  if (context.body_icon) ::DestroyIcon(context.body_icon);
  if (context.font) ::DeleteObject(context.font);
  if (!had_hook) Note(diagnostic, "WH_CBT hook unavailable");
  return Status::Ok();
}

}
