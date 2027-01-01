#include "special_dialog_win.h"

#include "dynamic_library.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>


namespace cea {
namespace {

const char* const kBsodColorIds[] = {"blue", "black", "gray", "green", "red"};
const char* const kBsodColorHex[] = {"000060", "000000", "545454",
                                    "006000", "800000"};

const char kDefaultBsodText[] =
    "A problem has been detected and Windows has been shut down to prevent damage to your computer.\n\n"
    "A process or thread crucial to system operation has unexpectedly exited or been terminated.\n\n"
    "If this is the first time you've seen this Stop error screen, restart your computer. If this screen appears again, follow these steps:\n\n"
    "Check to make sure any new hardware or software is properly installed. If this is a new installation, ask your hardware or software manufacturer for any windows updates you might need.\n\n"
    "If problems continue, disable or remove any newly installed hardware or software. Disable BIOS memory options such as caching or shadowing. If you need to use Safe Mode to remove or disable components, restart your computer, press F8 to select Advanced Startup Options, and then select Safe Mode.\n\n"
    "Technical information:\n\n"
    "*** STOP: 0x000000F4 (0x00000003, 0x84A467A0, 0x8CFB8CD4, 0x00000000)\n"
    "*** win32k.sys - Address 8CFB8CD4 base at 8CE00000, Datestamp 4549aea2\n\n"
    "Collecting data for crash dump ...\n"
    "Initializing disk for crash dump ...\n"
    "Beginning dump of physical memory.\n"
    "Dumping physical memory to disk: 100";

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

std::vector<std::string> SplitLabels(const std::string& text, int limit) {
  std::vector<std::string> out;
  std::string::size_type start = 0;
  while (static_cast<int>(out.size()) < limit) {
    const std::string::size_type bar = text.find('|', start);
    out.push_back(text.substr(start, bar == std::string::npos
                                        ? std::string::npos : bar - start));
    if (bar == std::string::npos) break;
    start = bar + 1;
  }
  while (static_cast<int>(out.size()) < limit) out.push_back(std::string());
  return out;
}

unsigned int HexColor(const std::string& text) {
  std::string s = text;
  if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
  if (!s.empty() && s[0] == '#') s = s.substr(1);
  if (s.size() != 6) return 0;
  unsigned int value = 0;
  for (std::size_t i = 0; i < 6; ++i) {
    const char c = s[i];
    unsigned int digit = 0;
    if (c >= '0' && c <= '9') digit = static_cast<unsigned int>(c - '0');
    else if (c >= 'a' && c <= 'f') digit = static_cast<unsigned int>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') digit = static_cast<unsigned int>(c - 'A' + 10);
    else return 0;
    value = (value << 4) | digit;
  }
  const unsigned int r = (value >> 16) & 0xFF;
  const unsigned int g = (value >> 8) & 0xFF;
  const unsigned int b = value & 0xFF;
  return r | (g << 8) | (b << 16);
}

HICON LoadIconResource(const std::string& path, int index, bool large) {
  if (path.empty()) return 0;
  const std::wstring wide = Utf8ToWide(path);
  HICON icon = 0;
  if (::ExtractIconExW(wide.c_str(), index, large ? &icon : 0,
                       large ? 0 : &icon, 1) == 0) return 0;
  return icon;
}

Status ShowWinverDialog(const AppConfig& config, const LocaleTable& table,
                        HWND parent, std::string* diagnostic) {
  typedef int(WINAPI* FnShellAboutW)(HWND, const wchar_t*, const wchar_t*, HICON);
  DynamicLibrary shell;
  if (!shell.Open("shell32.dll")) {
    Note(diagnostic, "shell32.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("shell32.dll"));
  }
  FnShellAboutW fn = shell.ProcAs<FnShellAboutW>("ShellAboutW");
  if (!fn) {
    Note(diagnostic, "ShellAboutW missing");
    return Status::Error(keys::kLogErrorGetProcAddress, std::string("ShellAboutW"));
  }
  const std::string app = config.special_winver_app.empty()
      ? (config.special_program.empty() ? table.Get(keys::kSpecialProgramDefault)
                                        : config.special_program)
      : config.special_winver_app;
  const std::string text = config.special_winver_text.empty()
      ? table.Get(keys::kDialogContent) : config.special_winver_text;
  const std::wstring w_app = Utf8ToWide(app);
  const std::wstring w_text = Utf8ToWide(text);
  HICON icon = LoadIconResource(config.special_stop_icon,
                                config.special_stop_icon_index, true);
  fn(parent, w_app.c_str(), w_text.c_str(), icon);
  if (icon) ::DestroyIcon(icon);
  return Status::Ok();
}

struct BsodState {
  std::wstring text;
  unsigned int color;
  HFONT font;
  HBRUSH brush;
  bool done;
  BsodState() : color(0), font(0), brush(0), done(false) {}
};

BsodState* g_bsod = 0;

LRESULT CALLBACK BsodWindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                LPARAM lparam) {
  BsodState* state = g_bsod;
  if (message == WM_PAINT && state) {
    PAINTSTRUCT ps;
    HDC dc = ::BeginPaint(hwnd, &ps);
    RECT r;
    ::GetClientRect(hwnd, &r);
    ::FillRect(dc, &r, state->brush);
    r.left += 24;
    r.right -= 24;
    r.top += 24;
    r.bottom -= 24;
    HFONT old = reinterpret_cast<HFONT>(::SelectObject(dc, state->font));
    ::SetTextColor(dc, RGB(255, 255, 255));
    ::SetBkMode(dc, TRANSPARENT);
    ::DrawTextW(dc, state->text.c_str(), -1, &r,
                DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    ::SelectObject(dc, old);
    ::EndPaint(hwnd, &ps);
    return 0;
  }
  if (message == WM_DESTROY) {
    if (state) state->done = true;
    return 0;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

Status ShowBsodDialog(const AppConfig& config, const LocaleTable& table,
                      HWND parent, std::string* diagnostic) {
  (void)table;
  const std::string title = config.special_bsod_title.empty()
      ? table.Get(keys::kDialogTitle) : config.special_bsod_title;
  const std::string body = config.special_bsod_text.empty()
      ? std::string(DefaultBsodText()) : config.special_bsod_text;
  std::wstring lines = Utf8ToWide(body);
  std::wstring normalized;
  normalized.reserve(lines.size());
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i] == L'\r') {
      normalized.push_back(L'\n');
      if (i + 1 < lines.size() && lines[i + 1] == L'\n') ++i;
    } else normalized.push_back(lines[i]);
  }
  BsodState state;
  state.text = normalized;
  state.color = SpecialBsodColorRef(config.special_bsod_color,
                                    config.special_bsod_custom_color);
  state.brush = ::CreateSolidBrush(state.color);
  int points = config.dialog_custom.font_size;
  if (points <= 0 || points > 72) points = 11;
  const std::wstring face = config.dialog_custom.font_face.empty()
      ? std::wstring(L"Lucida Console")
      : Utf8ToWide(config.dialog_custom.font_face);
  HDC screen = ::GetDC(0);
  const int dpi = screen ? ::GetDeviceCaps(screen, LOGPIXELSY) : 96;
  if (screen) ::ReleaseDC(0, screen);
  state.font = ::CreateFontW(-::MulDiv(points, dpi > 0 ? dpi : 96, 72),
                             0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, face.c_str());
  if (!state.brush || !state.font) {
    Note(diagnostic, "GDI resources unavailable");
    if (state.brush) ::DeleteObject(state.brush);
    if (state.font) ::DeleteObject(state.font);
    return Status::Error(keys::kLogErrorGeneric);
  }

  WNDCLASSEXW wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = &BsodWindowProc;
  wc.hInstance = ::GetModuleHandleW(0);
  wc.hIcon = ::LoadIconW(0, IDI_APPLICATION);
  wc.hCursor = ::LoadCursorW(0, IDC_ARROW);
  wc.hbrBackground = state.brush;
  wc.lpszClassName = L"CEA_BsodWindow_W";
  if (!::RegisterClassExW(&wc)) {
    const unsigned long err = ::GetLastError();
    if (err != ERROR_CLASS_ALREADY_EXISTS) {
      Note(diagnostic, "RegisterClassExW failed");
      ::DeleteObject(state.brush);
      ::DeleteObject(state.font);
      return Status::Error(keys::kLogErrorGeneric);
    }
  }

  int w = 860, h = 620;
  const int sw = ::GetSystemMetrics(SM_CXSCREEN);
  const int sh = ::GetSystemMetrics(SM_CYSCREEN);
  if (sw > 0 && w > sw - 40) w = sw - 40;
  if (sh > 0 && h > sh - 60) h = sh - 60;
  const int x = sw > 0 ? (sw - w) / 2 : 0;
  const int y = sh > 0 ? (sh - h) / 2 : 0;
  const std::wstring w_title = Utf8ToWide(title);
  g_bsod = &state;
  HWND hwnd = ::CreateWindowExW(0, L"CEA_BsodWindow_W", w_title.c_str(),
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                                    WS_VISIBLE | WS_CLIPCHILDREN,
                                x, y, w, h, parent, 0,
                                ::GetModuleHandleW(0), 0);
  if (!hwnd) {
    g_bsod = 0;
    Note(diagnostic, "CreateWindowExW failed");
    ::DeleteObject(state.brush);
    ::DeleteObject(state.font);
    return Status::Error(keys::kLogErrorGeneric);
  }
  if (parent) ::EnableWindow(parent, FALSE);
  ::SetForegroundWindow(hwnd);

  MSG msg;
  ZeroMemory(&msg, sizeof(msg));
  while (!state.done && ::IsWindow(hwnd)) {
    const BOOL result = ::GetMessageW(&msg, 0, 0, 0);
    if (result == -1) break;
    if (result == 0) {
      ::PostQuitMessage(static_cast<int>(msg.wParam));
      break;
    }
    ::TranslateMessage(&msg);
    ::DispatchMessageW(&msg);
  }
  if (parent && ::IsWindow(parent)) {
    ::EnableWindow(parent, TRUE);
    ::SetForegroundWindow(parent);
  }
  if (::IsWindow(hwnd)) ::DestroyWindow(hwnd);
  g_bsod = 0;
  ::DeleteObject(state.brush);
  ::DeleteObject(state.font);
  return Status::Ok();
}

// TASKDIALOGCONFIG is declared only for _WIN32_WINNT >= 0x0600; declare the same packed layout locally so core stays Win2000-level.
#pragma pack(push, 1)
struct PackedTaskDialogButton {
  int nButtonID;
  const wchar_t* pszButtonText;
};
typedef HRESULT(CALLBACK* PackedTaskDialogCallback)(HWND, UINT, WPARAM, LPARAM,
                                                    LONG_PTR);
struct PackedTaskDialogConfig {
  UINT cbSize;
  HWND hwndParent;
  HINSTANCE hInstance;
  int dwFlags;
  int dwCommonButtons;
  const wchar_t* pszWindowTitle;
  const void* main_icon;
  const wchar_t* pszMainInstruction;
  const wchar_t* pszContent;
  UINT cButtons;
  const PackedTaskDialogButton* pButtons;
  int nDefaultButton;
  UINT cRadioButtons;
  const PackedTaskDialogButton* pRadioButtons;
  int nDefaultRadioButton;
  const wchar_t* pszVerificationText;
  const wchar_t* pszExpandedInformation;
  const wchar_t* pszExpandedControlText;
  const wchar_t* pszCollapsedControlText;
  const void* footer_icon;
  const wchar_t* pszFooter;
  PackedTaskDialogCallback pfCallback;
  LONG_PTR lpCallbackData;
  UINT cxWidth;
};
#pragma pack(pop)

static_assert(sizeof(PackedTaskDialogConfig) ==
                  (sizeof(void*) == 8 ? 160u : 96u),
              "TASKDIALOGCONFIG layout mismatch");

HRESULT CALLBACK StoppedCallback(HWND hwnd, UINT msg, WPARAM, LPARAM,
                                 LONG_PTR ref) {
  if (msg == 0 && ref != 0) {
    HICON icon = *reinterpret_cast<HICON*>(ref);
    if (icon) {
      ::SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(icon));
      ::SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(icon));
    }
  }
  return 0;
}

/*
 "Not responding" is the same TaskDialog as "Stopped working" with no
 in-window icon and the classic WerFault icon in the title bar.
*/
Status ShowStoppedDialog(const AppConfig& config, const LocaleTable& table,
                         HWND parent, bool no_response,
                         std::string* diagnostic) {
  typedef HRESULT(WINAPI* FnTaskDialogIndirect)(
      const PackedTaskDialogConfig*, int*, int*, BOOL*);
  DynamicLibrary comctl;
  if (!comctl.Open("comctl32.dll")) {
    Note(diagnostic, "comctl32.dll unavailable");
    return Status::Error(keys::kLogErrorLoadLibrary, std::string("comctl32.dll"));
  }
  FnTaskDialogIndirect fn =
      comctl.ProcAs<FnTaskDialogIndirect>("TaskDialogIndirect");
  if (!fn) {
    Note(diagnostic, "TaskDialogIndirect missing");
    return Status::Error(keys::kLogErrorGetProcAddress,
                         std::string("TaskDialogIndirect"));
  }

  const std::string program = config.special_program.empty()
      ? table.Get(keys::kSpecialProgramDefault) : config.special_program;
  const std::wstring title = Utf8ToWide(program);
  const std::wstring instruction = Utf8ToWide(
      config.dialog_instruction.empty()
          ? (no_response
                 ? table.Format(keys::kSpecialNoResponseInstruction, program)
                 : table.Format(keys::kSpecialStopInstruction, program))
          : config.dialog_instruction);
  const std::wstring content = Utf8ToWide(
      config.dialog_content.empty()
          ? table.Get(no_response ? keys::kSpecialNoResponseContent
                                  : keys::kSpecialStopContent)
          : config.dialog_content);
  const std::wstring detail = Utf8ToWide(
      config.special_stop_detail.empty() ? table.Get(keys::kDialogContent)
                                        : config.special_stop_detail);
  const std::wstring collapsed =
      Utf8ToWide(table.Get(keys::kSpecialStopCollapsed));
  const std::wstring expanded =
      Utf8ToWide(table.Get(keys::kSpecialStopExpanded));

  int count = config.special_stop_option_count;
  if (count < 1 || count > 5) count = 3;
  const std::vector<std::string> custom = SplitLabels(config.special_stop_options, 5);
  std::vector<std::wstring> labels;
  std::vector<PackedTaskDialogButton> buttons;
  labels.reserve(5);
  buttons.reserve(5);
  for (int i = 1; i <= count; ++i) {
    const std::string label = custom[i - 1].empty()
        ? SpecialOptionDefault(table, i,
                               no_response ? "not_responding" : "stopped")
        : custom[i - 1];
    labels.push_back(Utf8ToWide(label));
    PackedTaskDialogButton button;
    button.nButtonID = 100 + i;
    button.pszButtonText = labels.back().c_str();
    buttons.push_back(button);
  }

  std::string title_path = config.special_stop_title_icon;
  int title_index = config.special_stop_title_icon_index;
  /* The in-window program icon is greyed out for "not responding" and must
     not leak into the title bar. Both templates fall back to WerFault when no
     title icon is chosen; "stopped working" first tries its program icon. */
  if (title_path.empty() && !no_response &&
      !config.special_stop_icon.empty()) {
    title_path = config.special_stop_icon;
    title_index = config.special_stop_icon_index;
  }
  if (title_path.empty()) {
    title_path = DefaultSpecialTitleIcon();
    title_index = 0;
  }
  HICON main_icon = no_response
      ? 0
      : LoadIconResource(config.special_stop_icon,
                         config.special_stop_icon_index, true);
  HICON title_icon = LoadIconResource(title_path, title_index, false);

  PackedTaskDialogConfig cfg;
  ZeroMemory(&cfg, sizeof(cfg));
  cfg.cbSize = sizeof(cfg);
  cfg.hwndParent = parent;
  cfg.dwFlags = 0x8 | 0x10 | 0x40 | (main_icon ? 0x2 : 0);
  cfg.pszWindowTitle = title.c_str();
  if (main_icon)
    cfg.main_icon = reinterpret_cast<const void*>(main_icon);
  else if (!no_response)
    cfg.main_icon = MAKEINTRESOURCEW(-2);
  cfg.pszMainInstruction = instruction.c_str();
  cfg.pszContent = content.c_str();
  cfg.cButtons = static_cast<UINT>(buttons.size());
  cfg.pButtons = buttons.empty() ? 0 : &buttons[0];
  cfg.nDefaultButton = buttons.empty() ? 0 : buttons[0].nButtonID;
  if (config.special_show_details) {
    cfg.pszExpandedInformation = detail.c_str();
    cfg.pszExpandedControlText = expanded.c_str();
    cfg.pszCollapsedControlText = collapsed.c_str();
  }
  cfg.pfCallback = title_icon ? &StoppedCallback : 0;
  cfg.lpCallbackData = reinterpret_cast<LONG_PTR>(&title_icon);
  cfg.cxWidth = 240;

  int button = 0, radio = 0;
  BOOL verified = FALSE;
  const HRESULT hr = fn(&cfg, &button, &radio, &verified);
  if (main_icon) ::DestroyIcon(main_icon);
  if (title_icon) ::DestroyIcon(title_icon);
  if (FAILED(hr)) {
    Note(diagnostic, "TaskDialogIndirect failed");
    return Status::Error(keys::kLogErrorDialogUnsupported);
  }
  return Status::Ok();
}

}

std::vector<std::string> AvailableSpecialTypes(const OsVersion& version) {
  std::vector<std::string> types;
  // ShellAboutW customization needs the Win2000 shell; Win95-ME/NT4 cannot show it.
  if (version.major >= 5) types.push_back("winver");
  types.push_back("bsod");
  if (caps::HasTaskDialog(version)) {
    types.push_back("stopped");
    types.push_back("not_responding");
  }
  return types;
}

const char* SpecialTypeLabelKey(const std::string& type) {
  if (type == "bsod") return keys::kSpecialTypeBsod;
  if (type == "stopped") return keys::kSpecialTypeStopped;
  if (type == "not_responding") return keys::kSpecialTypeNoResponse;
  return keys::kSpecialTypeWinver;
}

const char* const* SpecialBsodColorIds() { return kBsodColorIds; }

int SpecialBsodColorCount() {
  return static_cast<int>(sizeof(kBsodColorIds) / sizeof(kBsodColorIds[0]));
}

const char* SpecialBsodColorLabelKey(const std::string& id) {
  if (id == "black") return keys::kSpecialBsodColorBlack;
  if (id == "gray") return keys::kSpecialBsodColorGray;
  if (id == "green") return keys::kSpecialBsodColorGreen;
  if (id == "red") return keys::kSpecialBsodColorRed;
  return keys::kSpecialBsodColorBlue;
}

unsigned int SpecialBsodColorRef(const std::string& id,
                                 const std::string& custom_hex) {
  for (int i = 0; i < SpecialBsodColorCount(); ++i) {
    if (id == kBsodColorIds[i]) {
      const unsigned int color = HexColor(kBsodColorHex[i]);
      return color ? color : HexColor("000060");
    }
  }
  const unsigned int color = HexColor(custom_hex);
  return color ? color : HexColor("000060");
}

const char* DefaultBsodText() { return kDefaultBsodText; }

std::string DefaultSpecialTitleIcon() {
  wchar_t system_dir[MAX_PATH] = {0};
  const UINT length = ::GetSystemDirectoryW(system_dir, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return std::string();
  return WideToUtf8(std::wstring(system_dir, length) + L"\\WerFault.exe");
}

std::string SpecialOptionDefault(const LocaleTable& table, int index,
                                 const std::string& type) {
  const bool no_response = type == "not_responding";
  if (index == 1)
    return table.Get(no_response ? keys::kSpecialNoResponseOption1
                                 : keys::kSpecialStopOption1);
  if (index == 2)
    return table.Get(no_response ? keys::kSpecialNoResponseOption2
                                 : keys::kSpecialStopOption2);
  if (index == 3)
    return table.Get(no_response ? keys::kSpecialNoResponseOption3
                                 : keys::kSpecialStopOption3);
  return table.Format(keys::kSpecialStopOption, std::to_string(index));
}

Status ShowSpecialDialog(const AppConfig& config, const LocaleTable& table,
                         void* parent_hwnd, const OsVersion& version,
                         std::string* diagnostic) {
  const std::vector<std::string> types = AvailableSpecialTypes(version);
  std::string type = config.special_type;
  if (std::find(types.begin(), types.end(), type) == types.end()) {
    type = types.empty() ? std::string() : types[0];
  }
  if (type.empty()) {
    Note(diagnostic, "no special dialog available");
    return Status::Error(keys::kLogUnsupportedOs);
  }
  HWND parent = reinterpret_cast<HWND>(parent_hwnd);
  if (type == "bsod") return ShowBsodDialog(config, table, parent, diagnostic);
  if (type == "stopped" || type == "not_responding")
      return ShowStoppedDialog(config, table, parent,
                               type == "not_responding", diagnostic);
  return ShowWinverDialog(config, table, parent, diagnostic);
}

}
