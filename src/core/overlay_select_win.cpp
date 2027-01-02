#include "overlay_select_win.h"
#include "diag_log.h"
#include "screen_grab.h"
#include "window_capture_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <string>

namespace cea {
namespace {

struct OverlayState {
  HWND overlay;
  HWND hovered;
  HWND selected;
  int origin_x;
  int origin_y;
  bool cancelled;
};

OverlayState* g_state = 0;

const BYTE kOverlayAlpha = 150;

const UINT kOverlayDone = WM_APP + 11;

BOOL CALLBACK FindWindowUnderCursor(HWND hwnd, LPARAM data) {
  OverlayState* state = reinterpret_cast<OverlayState*>(data);
  if (hwnd == state->overlay) return TRUE;
  if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return TRUE;
  const bool balloon = cea::IsTransientWindow(reinterpret_cast<void*>(hwnd));
  const LONG ex_style = ::GetWindowLongW(hwnd, GWL_EXSTYLE);
  if (!balloon && (ex_style & WS_EX_TOOLWINDOW)) return TRUE;
  if (!balloon && ::GetWindow(hwnd, GW_OWNER) != 0) return TRUE;

  POINT cursor = {0, 0};
  ::GetCursorPos(&cursor);
  RECT bounds = {0, 0, 0, 0};
  if (!::GetWindowRect(hwnd, &bounds)) return TRUE;
  if (cursor.x < bounds.left || cursor.x >= bounds.right ||
      cursor.y < bounds.top || cursor.y >= bounds.bottom) return TRUE;

  state->hovered = hwnd;
  return FALSE;
}

void RedrawOverlay(HWND hwnd) { ::InvalidateRect(hwnd, 0, FALSE); }

LRESULT CALLBACK OverlayProc(HWND hwnd, UINT message, WPARAM wparam,
                             LPARAM lparam) {
  OverlayState* state = g_state;
  switch (message) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(hwnd, &ps);
      RECT client = {0, 0, 0, 0};
      ::GetClientRect(hwnd, &client);
      HBRUSH black = ::CreateSolidBrush(RGB(0, 0, 0));
      ::FillRect(dc, &client, black);
      ::DeleteObject(black);

      if (state && state->hovered && ::IsWindow(state->hovered)) {
        RECT bounds = {0, 0, 0, 0};
        ::GetWindowRect(state->hovered, &bounds);
        const int left = bounds.left - state->origin_x;
        const int top = bounds.top - state->origin_y;
        const int right = bounds.right - state->origin_x;
        const int bottom = bounds.bottom - state->origin_y;
        HPEN pen = ::CreatePen(PS_SOLID, 3, RGB(0, 200, 255));
        HPEN old_pen = reinterpret_cast<HPEN>(::SelectObject(dc, pen));
        HBRUSH old_brush = reinterpret_cast<HBRUSH>(
            ::SelectObject(dc, ::GetStockObject(HOLLOW_BRUSH)));
        ::Rectangle(dc, left, top, right, bottom);
        ::SelectObject(dc, old_brush);
        ::SelectObject(dc, old_pen);
        ::DeleteObject(pen);

        wchar_t label[96];
        ::wsprintfW(label, L"%d x %d px", right - left, bottom - top);
        ::SetTextColor(dc, RGB(0, 220, 255));
        ::SetBkMode(dc, TRANSPARENT);
        RECT text_rect = {left + 6, top + 6, right - 6, top + 28};
        ::DrawTextW(dc, label, -1, &text_rect, DT_LEFT | DT_TOP);
      }
      ::EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!state) return 0;
      // WS_EX_NOACTIVATE keeps the overlay from stealing focus; Esc is polled.
      if (::GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
        state->cancelled = true;
        state->selected = 0;
        ::PostMessageW(hwnd, kOverlayDone, 0, 0);
        return 0;
      }
      const HWND before = state->hovered;
      state->hovered = 0;
      ::EnumWindows(&FindWindowUnderCursor, reinterpret_cast<LPARAM>(state));
      if (state->hovered != before) RedrawOverlay(hwnd);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      if (!state) return 0;
      state->selected = state->hovered;
      ::PostMessageW(hwnd, kOverlayDone, 0, 0);
      return 0;
    }
    case WM_RBUTTONDOWN:
    case WM_KEYDOWN: {
      if (message == WM_KEYDOWN && wparam != VK_ESCAPE) break;
      if (state) {
        state->cancelled = true;
        state->selected = 0;
      }
      ::PostMessageW(hwnd, kOverlayDone, 0, 0);
      return 0;
    }
    case WM_SETCURSOR: {
      ::SetCursor(::LoadCursorW(0, IDC_CROSS));
      return TRUE;
    }
    default:
      break;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

}

void* SelectWindowWithOverlay(void* app_window_to_hide,
                              std::string* diagnostic) {
  if (diagnostic) diagnostic->clear();
  const int origin_x = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int origin_y = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int width = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int height = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (width <= 0 || height <= 0) {
    if (diagnostic) *diagnostic = "virtual screen metrics unavailable";
    return 0;
  }

  HWND app_window = static_cast<HWND>(app_window_to_hide);
  if (app_window) ::ShowWindow(app_window, SW_HIDE);

  WNDCLASSEXW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &OverlayProc;
  wc.hInstance = ::GetModuleHandleW(0);
  wc.lpszClassName = L"CEA_OverlaySelect_W";
  wc.hCursor = ::LoadCursorW(0, IDC_CROSS);
  const ATOM registered = ::RegisterClassExW(&wc);

  HWND overlay = ::CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
      wc.lpszClassName,
      L"", WS_POPUP | WS_VISIBLE, origin_x, origin_y, width, height,
      0, 0, wc.hInstance, 0);
  if (!overlay) {
    if (diagnostic) *diagnostic = "CreateWindowExW(overlay) failed";
    if (registered) ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (app_window) ::ShowWindow(app_window, SW_SHOW);
    return 0;
  }
  ::SetLayeredWindowAttributes(overlay, 0, kOverlayAlpha, LWA_ALPHA);
  // Do not activate the overlay: activating a shell toast dismisses it.
  ::SetCapture(overlay);

  OverlayState state;
  ZeroMemory(&state, sizeof(state));
  state.overlay = overlay;
  state.origin_x = origin_x;
  state.origin_y = origin_y;
  g_state = &state;
  ::EnumWindows(&FindWindowUnderCursor, reinterpret_cast<LPARAM>(&state));
  RedrawOverlay(overlay);

  MSG msg;
  ZeroMemory(&msg, sizeof(msg));
  while (::GetMessageW(&msg, 0, 0, 0) > 0) {
    if (msg.message == kOverlayDone && msg.hwnd == overlay) break;
    ::TranslateMessage(&msg);
    ::DispatchMessageW(&msg);
  }

  g_state = 0;
  ::ReleaseCapture();
  ::DestroyWindow(overlay);
  if (registered) ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
  if (app_window) {
    ::ShowWindow(app_window, SW_SHOW);
    // Restoring focus would close a toast/balloon the user just picked.
    if (!cea::IsTransientWindow(reinterpret_cast<void*>(state.selected)))
      ::SetForegroundWindow(app_window);
  }
  // On Vista/7 Aero the full-screen layered overlay is removed by the DWM on
  // its next composition frame. Wait for it here so the caller's first matte
  // grab does not read a stale composite that still contains the wallpaper.
  if (cea::SyncComposition()) {
    ::Sleep(30);
    cea::SyncComposition();
    cea::DiagLogf("CAPTURE", "overlay selection: DWM composition synced");
  }
  if (diagnostic && state.cancelled) *diagnostic = "overlay selection cancelled";
  return reinterpret_cast<void*>(state.selected);
}

}
