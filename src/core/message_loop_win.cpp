#include "message_loop_win.h"

#include "ui_keys.h"

#include <windows.h>

namespace cea {
namespace {

const int kHotkeyId = 1;

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

HHOOK g_keyboard_hook = 0;
HotkeyCallback g_hook_callback = 0;
void* g_hook_context = 0;
HotkeyCombo g_hook_combo;

// RegisterHotKey cannot reliably deliver VK_SNAPSHOT; use a low-level keyboard hook.
bool ModifiersMatch(const HotkeyCombo& combo) {
  const bool alt = (::GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
  const bool ctrl = (::GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool shift = (::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
  const bool win = (::GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 ||
                  (::GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
  return alt == ((combo.modifiers & kModAlt) != 0) &&
         ctrl == ((combo.modifiers & kModControl) != 0) &&
         shift == ((combo.modifiers & kModShift) != 0) &&
         win == ((combo.modifiers & kModWin) != 0);
}

LRESULT CALLBACK KeyboardHook(int code, WPARAM wparam, LPARAM lparam) {
  if (code == HC_ACTION && (wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN)) {
    const KBDLLHOOKSTRUCT* key =
        reinterpret_cast<const KBDLLHOOKSTRUCT*>(lparam);
    if (key->vkCode == g_hook_combo.vk && ModifiersMatch(g_hook_combo)) {
      if (g_hook_callback && !g_hook_callback(g_hook_context)) {
        ::PostQuitMessage(0);
      }
      return 1;
    }
  }
  return ::CallNextHookEx(g_keyboard_hook, code, wparam, lparam);
}

void MessagePump(HotkeyCallback callback, void* context,
                 std::string* diagnostic, bool hotkey_registered) {
  MSG msg;
  ZeroMemory(&msg, sizeof(msg));
  BOOL result;
  while ((result = ::GetMessageW(&msg, 0, 0, 0)) != 0) {
    if (result == -1) {
      Note(diagnostic, "GetMessageW failed");
      break;
    }
    if (hotkey_registered && msg.message == WM_HOTKEY &&
        msg.wParam == static_cast<WPARAM>(kHotkeyId)) {
      if (!callback(context)) ::PostQuitMessage(0);
    }
    ::TranslateMessage(&msg);
    ::DispatchMessageW(&msg);
  }
}

}

Status RunHotkeyLoop(const HotkeyCombo& combo, HotkeyCallback callback,
                     void* context, std::string* diagnostic) {
  if (!combo.Valid() || callback == 0) {
    Note(diagnostic, "invalid hotkey or callback");
    return Status::Error(keys::kLogErrorGeneric);
  }

  if (combo.vk == VK_SNAPSHOT) {
    g_hook_combo = combo;
    g_hook_callback = callback;
    g_hook_context = context;
    g_keyboard_hook = ::SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook,
                                          ::GetModuleHandleW(0), 0);
    if (!g_keyboard_hook) {
      Note(diagnostic, "SetWindowsHookExW failed");
      return Status::Error(keys::kLogErrorGeneric);
    }
    MessagePump(callback, context, diagnostic, false);
    ::UnhookWindowsHookEx(g_keyboard_hook);
    g_keyboard_hook = 0;
    g_hook_callback = 0;
    g_hook_context = 0;
    return Status::Ok();
  }

  if (!::RegisterHotKey(0, kHotkeyId, combo.modifiers, combo.vk)) {
    Note(diagnostic, "RegisterHotKey failed (hotkey already taken)");
    return Status::Error(keys::kLogErrorGeneric);
  }
  MessagePump(callback, context, diagnostic, true);
  ::UnregisterHotKey(0, kHotkeyId);
  return Status::Ok();
}

}
