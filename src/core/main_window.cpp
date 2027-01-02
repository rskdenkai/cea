#include "main_window.h"

#include "../../resources/asset_ids.h"
#include "app_paths.h"
#include "aumid_registry.h"
#include "capture_naming.h"
#include "credit_list.h"
#include "diag_log.h"
#include "dialog_api_win.h"
#include "dialog_custom_win.h"
#include "special_dialog_win.h"
#include "dynamic_library.h"
#include "embedded_assets.h"
#include "hotkey.h"
#include "icon_picker_win.h"
#include "system_language.h"
#include "text_io.h"
#include "toast_xml.h"
#include "uac_sign.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <map>
#include <string>
#include <vector>

// Win32/Relive front end: only Win2000-era GDI/USER32/SHELL32/COMDLG32 APIs, with native controls.

namespace cea {
namespace {

enum {
  kIdEditOutputName = 1001, kIdComboTarget, kIdComboMethod, kIdEditDelay,
  kIdToggleSeparate, kIdToggleNotifyCapture, kIdBtnCapture, kIdBtnShowNotify,
  kIdEditWhite, kIdBtnBrowseWhite, kIdEditBlack, kIdBtnBrowseBlack,
  kIdEditComposeOut, kIdBtnBrowseComposeOut, kIdBtnComposeExport,
  kIdComboDialogApi = 1020, kIdEditDialogTitle, kIdEditDialogInstruction,
  kIdEditDialogContent, kIdComboDialogButtons,
  kIdComboTitleIconKind, kIdComboBodyIconKind, kIdEditTitleIcon,
  kIdBtnBrowseTitleIcon, kIdComboTitleIconIndex, kIdEditBodyIcon,
  kIdBtnBrowseBodyIcon, kIdComboBodyIconIndex, kIdComboWidth,
  kIdBtnPickFont, kIdBtnResetFont, kIdToggleButtonsCustom,
  kIdBtnPreviewDialog,
  kIdEditToastSource = 1040, kIdBtnPickApp, kIdEditToastAumid,
  kIdEditToastTitle, kIdEditToastBody, kIdEditToastButton1,
  kIdEditToastButton2, kIdEditToastImage1, kIdComboKind1,
  kIdEditToastImage2, kIdComboKind2, kIdEditToastIcon, kIdBtnBrowseIcon,
  kIdBtnUseAppIcon, kIdBtnToastXml, kIdBtnPreviewToast, kIdBtnPreviewBalloon,
  kIdEditToastBgColor, kIdBtnToastBgPick, kIdBtnToastBgDefault,
  kIdEditToastAttribution = 1180, kIdToggleToastShowImage,
  kIdComboToastAppList = 1190,
  kIdComboLanguage = 1060, kIdToggleShowLog,
  kIdEditOutputDir, kIdBtnBrowseOutputDir,
  kIdBtnOpenFolder, kIdBtnSave, kIdBtnElevate,
  kIdToggleHotkey, kIdToggleCtrl, kIdToggleAlt, kIdToggleShift,
  kIdToggleWin, kIdComboHotkeyKey,   kIdToggleShotActive,
  kIdToggleShotInactive, kIdToggleShotMask,
  kIdToggleShotCursor, kIdToggleShotClipboard, kIdEditLog, kIdBtnClearLog,
  kIdBtnExportLog,
  kIdBtnHomeCapture = 1090, kIdBtnHomeDialog, kIdBtnHomeToast,
  kIdBtnHomeIcons, kIdBtnHomeCompose, kIdBtnHomeSettings,
  kIdEditBalloonIcon = 1100, kIdBtnBrowseBalloonIcon,
  kIdComboBalloonIconIndex, kIdComboBalloonDuration, kIdEditBalloonTitle,
  kIdEditBalloonText, kIdBtnBrowseToastImage1, kIdBtnBrowseToastImage2,
  kIdBtnClearRegistrations,
  kIdEditBalloonSource = 1110, kIdBtnBrowseBalloonSource,
  kIdComboBalloonSourceIndex, kIdComboBalloonIconKind,
  kIdComboDialogMode = 1120, kIdEditSpecialProgram,
  kIdEditSpecialWinverApp, kIdEditSpecialWinverText,
  kIdEditSpecialBsodTitle, kIdEditSpecialBsodText,
  kIdComboSpecialBsodColor, kIdEditSpecialBsodColorValue,
  kIdEditSpecialStopIcon, kIdBtnBrowseSpecialStopIcon,
  kIdComboSpecialStopIconIndex, kIdEditSpecialStopTitleIcon,
  kIdBtnBrowseSpecialStopTitleIcon, kIdComboSpecialStopTitleIconIndex,
  kIdComboSpecialStopCount, kIdBtnSpecialAddOption,
  kIdEditSpecialStopOption1, kIdEditSpecialStopOption2,
  kIdEditSpecialStopOption3, kIdEditSpecialStopOption4,
  kIdEditSpecialStopOption5, kIdEditSpecialStopDetail,
  kIdToggleSpecialShowDetails,
  kIdBtnResetDialogCustom,
  kIdEditUacName = 1200, kIdEditUacPublisher, kIdComboUacSign,
  kIdBtnGenerateUac, kIdEditUacIcon, kIdBtnBrowseUacIcon,
  kIdBtnUacRestartAdmin, kIdEditUacFileName,
  kIdEditUacOutputDir, kIdBtnBrowseUacOutputDir,
  kIdBtnToastExportTpl = 1210, kIdBtnToastImportTpl,
  kIdBtnBalloonExportTpl, kIdBtnBalloonImportTpl,
  kIdBtnDialogExportTpl, kIdBtnDialogImportTpl,
  kIdComboTemplateFormat = 1229, kIdToggleSort = 1230,
  kIdToggleCustomFileName,
  kIdEditFileNamePattern, kIdEditDesktopNamePattern,
  kIdEditFileNameTimeFormat, kIdEditFileNameFocused,
  kIdEditFileNameUnfocused,
  kIdBtnPrepareLocale = 1240, kIdBtnResetSettings,
  kIdToggleConfirmExit = 1243, kIdComboCloseAction = 1244,
  kIdToggleDesktopTextShadow = 1250, kIdComboLayoutDirection,
  kIdToggleKeepCeaVisible, kIdToggleShowAttribution,
  // The UAC block (1200..1209) is full; use a free slot instead of shifting
  // the toast/balloon/dialog template ids that start at 1210.
  kIdEditUacParameters = 1216
};

enum { kPageHome = 0, kPageDialog, kPageToast, kPageBalloon,
       kPageCapture, kPageUac, kPageSettings, kPageAbout, kPageCount,
       kPageHidden = 99 };
enum Kind { kEdit, kCombo, kButton, kToggle, kLog };
enum Icon { kIconHome, kIconDialog, kIconToast, kIconBalloon, kIconCapture,
            kIconSettings, kIconAbout, kIconMerge, kIconDesktop,
            kIconShield, kIconExit };

const int kHotkeyId = 1;
const unsigned int kTrayUidWin32 = 2, kTrayUidRelive = 4;
const unsigned int kTrayCallbackWin32 = WM_APP + 2;
const unsigned int kTrayCallbackRelive = WM_APP + 4;
const int kTrayMenuOpen = 0x9001, kTrayMenuExit = 0x9002;
const wchar_t kClassWin32[] = L"CEA_MainWindow_W";
const wchar_t kClassRelive[] = L"CEA_MainWindow_R";
const wchar_t kClassReliveEx[] = L"CEA_MainWindow_E";
const int kNavBase = 208, kPad = 28, kStatusH = 30;

int g_scale = 100;
MainWindow* g_self = 0;
HWND g_hwnd = 0;
HWND g_frame_overlay = 0;
int g_page = kPageHome, g_scroll = 0, g_hover_nav = -1;
bool g_classic = false;
bool g_reliveex_line = false;
bool g_native_controls = true;
bool g_delay_placeholder = false, g_icon_placeholder = false;
bool g_toast_capable = false, g_hotkey_registered = false;
bool g_tray_added = false;
bool g_rtl = false;
const unsigned int kMsgLayoutRestart = WM_APP + 7;
const unsigned int kMsgComboRows = WM_APP + 8;
std::string g_layout_restart_focus;
int g_layout_restart_seconds = 0;
bool g_layout_restart_pending = false;
bool g_layout_restart_origin_rtl = false;
std::string g_startup_focus;
std::wstring g_status;
std::map<int, bool> g_toggles;
std::map<int, HWND> g_controls;
std::map<HWND, WNDPROC> g_child_procs;
std::map<HWND, int> g_control_clip;
std::vector<std::string> g_language_codes, g_hotkey_keys;
std::string g_locale_root;
int g_template_format=0;
int g_name_hint_target=0;
bool g_name_hint_rebuilding=false;
const UINT kNameHintTimer=0x0CEA;
const UINT kMarqueeTimer=0x0CEB;
const UINT kLayoutRestartTimer=0x0CEC;
int g_marquee_phase=0;
bool g_marquee_running=false;
bool g_nav_hot=false, g_nav_dragging=false;
std::vector<std::wstring> g_app_list_names, g_app_list_icons, g_app_list_aumids;
std::vector<CreditEntry> g_authors, g_trailblazers, g_thanks, g_contributors;

struct LinkRect { RECT r; std::string url; };
std::vector<LinkRect> g_links;

int S(int v) { return g_classic ? v * g_scale * 72 / 10000 : v * g_scale / 100; }
int StatusHeight() {
  return (g_self && g_self->config() && g_self->config()->show_log)
      ? S(kStatusH) : 0;
}
int StatusArea() { return StatusHeight(); }
int F(int v) { return g_classic ? v * g_scale * 92 / 10000 : S(v); }
unsigned int TrayUid() { return g_classic ? kTrayUidRelive : kTrayUidWin32; }
unsigned int TrayCallback() {
  return g_classic ? kTrayCallbackRelive : kTrayCallbackWin32;
}
const wchar_t* WindowClass() {
  return g_reliveex_line ? kClassReliveEx : (g_classic ? kClassRelive : kClassWin32);
}
const int kClassicW = 600, kClassicH = 500;
void WindowSize(int* w, int* h) {
  *w = g_classic ? kClassicW * g_scale / 100 : S(1120);
  *h = g_classic ? kClassicH * g_scale / 100 : S(760);
}
int NavWidth(int cw){
  const AppConfig* c=g_self?g_self->config():0;
  int pct=c?c->nav_width_percent:20;
  if(pct<16)pct=16;
  if(pct>30)pct=30;
  int w=cw*pct/100;
  const int minimum=S(g_classic?160:kNavBase)*80/100;
  const int maximum=cw*30/100;
  if(w<minimum)w=minimum;
  if(w>maximum)w=maximum;
  return w;
}
void PersistWindowGeometry(){
  if(!g_self||!g_self->config())return;
  std::string error;
  SaveConfig(g_self->config_path(),*g_self->config(),&error);
}
void ApplyWindowGeometry(){
  if(!g_hwnd||!g_self||!g_self->config())return;
  int base_w=0,base_h=0; WindowSize(&base_w,&base_h);
  if(base_w<=0||base_h<=0)return;
  const AppConfig* c=g_self->config();
  int w=base_w*c->window_scale/100;
  if(w<base_w*70/100)w=base_w*70/100;
  if(w>base_w*150/100)w=base_w*150/100;
  int h=c->window_height>0?c->window_height:base_h;
  if(h<base_h*80/100)h=base_h*80/100;
  RECT work={0,0,0,0};
  if(::SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0)){
    const int limit=work.bottom-work.top;
    if(limit>0&&h>limit)h=limit;
  }
  RECT frame={0,0,w,h};
  const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|
                    WS_MAXIMIZEBOX|WS_THICKFRAME|WS_CLIPCHILDREN|
                    (g_native_controls?WS_VSCROLL:0);
  if(::AdjustWindowRectEx(&frame,style,FALSE,0))
    ::SetWindowPos(g_hwnd,0,0,0,frame.right-frame.left,frame.bottom-frame.top,
                   SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}
int Win32ScreenFitPercent(){
  int w=0,h=0; WindowSize(&w,&h);
  RECT frame={0,0,w,h};
  const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|
                    WS_VSCROLL;
  if(!::AdjustWindowRectEx(&frame,style,FALSE,0))return 100;
  RECT area={0,0,0,0};
  if(!::SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0))return 100;
  const int avail_w=area.right-area.left-S(16);
  const int avail_h=area.bottom-area.top-S(16);
  const int need_w=frame.right-frame.left, need_h=frame.bottom-frame.top;
  if(avail_w<=0||avail_h<=0||need_w<=0||need_h<=0)return 100;
  if(need_w<=avail_w&&need_h<=avail_h)return 100;
  int fit=avail_w*100/need_w;
  const int fit_h=avail_h*100/need_h;
  if(fit_h<fit)fit=fit_h;
  if(fit<75)fit=75;
  return fit;
}
std::wstring T(const char* key) {
  return Utf8ToWide(g_self ? g_self->locale()->Get(key) : std::string());
}
const wchar_t* W(const std::wstring& s) { return s.c_str(); }

void NotifyStyleChange(HWND h,int index,DWORD before,DWORD after);
void Rebuild(int w, int h);
void RebuildCurrent();
void SyncControls();
void LayoutControls();
UINT TextFlags(UINT f,bool rtl){
  if(!rtl)return f;
  UINT out=f|DT_RTLREADING;
  if(out&DT_LEFT){out&=~DT_LEFT;out|=DT_RIGHT;}
  return out;
}
UINT RtlFlags(UINT f){return TextFlags(f,g_rtl);}
/*
 WS_EX_RIGHT cancels RTL reading on BUTTON/EDIT classes; the mirrored layout
 plus WS_EX_RTLREADING is what makes native captions right-aligned.
 LAYOUTRTL mirrors the control's DC; combined with owner-drawn entries it
 flips glyphs twice and leaves ClearType fringes. Alignment styles and
 RTLREADING are enough for the whole UI.
*/
DWORD RtlControlExStyle(const wchar_t* cls){
  (void)cls;
  return g_rtl?WS_EX_RTLREADING:0;
}
/*
 Push-button captions stay centred in both directions; check boxes use
 BS_LEFT, which WS_EX_LAYOUTRTL mirrors to the physical right edge.
 Edit keeps ES_LEFT and is mirrored by the ex style.
*/
DWORD RtlControlStyle(DWORD st,const wchar_t* cls){
  if(::lstrcmpW(cls,L"Button")==0){
    const DWORD low=st&0xF;
    const bool toggle=low==BS_AUTOCHECKBOX||low==BS_AUTO3STATE||
                      low==BS_AUTORADIOBUTTON||low==BS_OWNERDRAW;
    st&=~0x300;
    st&=~BS_LEFTTEXT;
    if(!toggle)return st;
    if(!g_rtl){st|=BS_LEFT;return st;}
    st|=BS_RIGHT;
    if(low!=BS_OWNERDRAW)st|=BS_LEFTTEXT;
  } else if(::lstrcmpW(cls,L"Edit")==0){
    st&=~(ES_CENTER|ES_RIGHT);
    if(g_rtl)st|=ES_RIGHT;
  }
  return st;
}
bool IsCombo(HWND h){
  wchar_t cls[32]={0};
  return h&&::GetClassNameW(h,cls,32)>0&&::lstrcmpW(cls,L"ComboBox")==0;
}
bool ComboOwnerDrawn(HWND h){
  return h&&(static_cast<DWORD>(::GetWindowLongW(h,GWL_STYLE))&
             CBS_OWNERDRAWFIXED)!=0;
}
void UpdateComboDrawStyles(){
  for(std::map<int,HWND>::const_iterator it=g_controls.begin();
      it!=g_controls.end();++it){
    HWND h=it->second;
    if(!IsCombo(h)||!ComboOwnerDrawn(h))continue;
    ::SendMessageW(h,CB_SETITEMHEIGHT,static_cast<WPARAM>(-1),S(26));
  }
}
void CompactComboRows(HWND list){
  if(!list)return;
  wchar_t cls[32]={0};
  if(::GetClassNameW(list,cls,32)<=0||::lstrcmpW(cls,L"ComboLBox")!=0)return;
  const int want=S(20);
  if(static_cast<int>(::SendMessageW(list,LB_GETITEMHEIGHT,0,0))<=want)return;
  ::SendMessageW(list,LB_SETITEMHEIGHT,0,want);
  ::RedrawWindow(list,0,0,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
}
void NotifyStyleChange(HWND h,int index,DWORD before,DWORD after){
  if(before==after)return;
  STYLESTRUCT ss={before,after};
  ::SendMessageW(h,WM_STYLECHANGED,static_cast<WPARAM>(index),
                 reinterpret_cast<LPARAM>(&ss));
  ::RedrawWindow(h,0,0,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
}
void ApplyNativeRtlStyles(){
  const DWORD clear=WS_EX_LAYOUTRTL|WS_EX_RIGHT|WS_EX_RTLREADING|
                    0x4000;
  for(std::map<int,HWND>::const_iterator it=g_controls.begin();
      it!=g_controls.end();++it){
    HWND h=it->second; if(!h)continue;
    wchar_t cls[32]={0};
    if(::GetClassNameW(h,cls,32)<=0)continue;
    DWORD ex=static_cast<DWORD>(::GetWindowLongW(h,GWL_EXSTYLE));
    const DWORD want=(ex&~clear)|RtlControlExStyle(cls);
    if(want!=ex){
      ::SetWindowLongW(h,GWL_EXSTYLE,static_cast<LONG>(want));
      NotifyStyleChange(h,GWL_EXSTYLE,ex,want);
    }
    DWORD st=static_cast<DWORD>(::GetWindowLongW(h,GWL_STYLE));
    const DWORD want_st=RtlControlStyle(st,cls);
    if(want_st!=st){
      ::SetWindowLongW(h,GWL_STYLE,static_cast<LONG>(want_st));
      NotifyStyleChange(h,GWL_STYLE,st,want_st);
    }
  }
  UpdateComboDrawStyles();
}
void UpdateRtlState(){
  const AppConfig* c=g_self&&g_self->config()?g_self->config():0;
  const LayoutDirection dir=c?ConfigLayoutDirection(*c):kLayoutByLanguage;
  const bool rtl=c&&(dir==kLayoutForceRtl||
      (dir==kLayoutByLanguage&&IsRtlLanguage(c->language)));
  if(rtl==g_rtl)return;
  const bool runtime=g_hwnd!=0;
  const bool origin_rtl=g_rtl;
  g_rtl=rtl;
  ApplyNativeRtlStyles();
  if(runtime){
    /* Switching back to the original direction before the countdown
       expires restores the process it was started with, so no restart is
       needed: stop the timer and report the cancellation. */
    if(g_layout_restart_pending&&rtl==g_layout_restart_origin_rtl){
      ::KillTimer(g_hwnd,kLayoutRestartTimer);
      g_layout_restart_pending=false;
      g_layout_restart_seconds=0;
      g_layout_restart_focus.clear();
      if(g_self&&g_self->locale())
        g_self->SetStatus(g_self->locale()->Get(keys::kLogLayoutRestartCanceled));
      return;
    }
    /* Give the user three seconds to see the new log line before the
       native-control restart; the status counts down once per second. */
    g_layout_restart_pending=true;
    g_layout_restart_origin_rtl=origin_rtl;
    g_layout_restart_seconds=3;
    if(g_self&&g_self->locale())
      g_self->SetStatus(g_self->locale()->Format(keys::kLogLayoutRestart,
          std::to_string(g_layout_restart_seconds)));
    ::SetTimer(g_hwnd,kLayoutRestartTimer,1000,0);
  }
}
int TextWidth(HDC dc,const std::wstring& text,HFONT font);
int NameHintBoxHeight(int id);
void InvalidateNameHint();
void RemoveTrayIcon();
void AddTrayIcon();
void RequestAppExit(bool confirm);
void HideMainWindowToTray();
void DrawNativeCheckBox(HDC dc,const RECT& box,bool checked,bool disabled);
int IndexOf(const std::vector<std::string>& v, const std::string& s);
HWND Ctl(int id);
std::string TextOf(int id);
void AddItem(int id, const std::wstring& s);

struct Theme {
  COLORREF bg, nav, nav_text, nav_sel, nav_hover, card, card_line, text,
      muted, accent, accent_text, edit, edit_line, button, button_line,
      status_bg, line;
};
COLORREF ThemeAccent(bool reset=false){
  static COLORREF cached=0;
  static bool probed=false;
  if(reset){probed=false;cached=0;}
  if(probed)return cached;
  probed=true;
  HKEY key=0;
  if(::RegOpenKeyExW(HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
      0,KEY_READ,&key)==ERROR_SUCCESS){
    DWORD abgr=0,size=sizeof(abgr),type=0;
    if(::RegQueryValueExW(key,L"AccentColorMenu",0,&type,
                          reinterpret_cast<LPBYTE>(&abgr),&size)==ERROR_SUCCESS&&
       type==REG_DWORD){
      const int r=abgr&255,g=(abgr>>8)&255,b=(abgr>>16)&255;
      if(r+g+b>60&&r+g+b<720)cached=RGB(r,g,b);
    }
    ::RegCloseKey(key);
  }
  if(!cached){
    HKEY dwm=0;
    if(::RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\DWM",
                       0,KEY_READ,&dwm)==ERROR_SUCCESS){
      DWORD argb=0,size=sizeof(argb),type=0;
      if(::RegQueryValueExW(dwm,L"ColorizationColor",0,&type,
                            reinterpret_cast<LPBYTE>(&argb),&size)==ERROR_SUCCESS&&
         type==REG_DWORD){
        const int r=(argb>>16)&255,g=(argb>>8)&255,b=argb&255;
        if(r+g+b>60&&r+g+b<720)cached=RGB(r,g,b);
      }
      ::RegCloseKey(dwm);
    }
  }
  if(!cached){
    typedef HRESULT(WINAPI* FnDwmGetColorizationColor)(DWORD*,BOOL*);
    HMODULE lib=::LoadLibraryW(L"dwmapi.dll");
    if(lib){
      FnDwmGetColorizationColor fn=reinterpret_cast<FnDwmGetColorizationColor>(
          reinterpret_cast<void*>(::GetProcAddress(lib,"DwmGetColorizationColor")));
      DWORD argb=0; BOOL opaque=FALSE;
      if(fn&&SUCCEEDED(fn(&argb,&opaque))){
        const int r=(argb>>16)&255,g=(argb>>8)&255,b=argb&255;
        if(r+g+b>60&&r+g+b<720)cached=RGB(r,g,b);
      }
      ::FreeLibrary(lib);
    }
  }
  if(!cached)cached=RGB(0,120,212);
  return cached;
}
void ResetThemeAccent(){ThemeAccent(true);}
Theme Palette() {
  Theme t;
  if (g_classic) {
    const COLORREF face = ::GetSysColor(COLOR_3DFACE);
    const COLORREF shade = ::GetSysColor(COLOR_3DSHADOW);
    t.bg = face; t.nav = face; t.nav_text = ::GetSysColor(COLOR_BTNTEXT);
    t.nav_sel = ::GetSysColor(COLOR_HIGHLIGHT); t.nav_hover = face;
    t.card = face; t.card_line = shade;
    t.text = ::GetSysColor(COLOR_WINDOWTEXT); t.muted = ::GetSysColor(COLOR_GRAYTEXT);
    t.accent = ::GetSysColor(COLOR_HIGHLIGHT); t.accent_text = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
    t.edit = ::GetSysColor(COLOR_WINDOW); t.edit_line = shade;
    t.button = face; t.button_line = shade;
    t.status_bg = face; t.line = shade;
  } else {
    t.bg = RGB(243,243,243); t.nav = RGB(238,238,238); t.nav_text = RGB(25,25,25);
    t.nav_sel = RGB(224,236,248); t.nav_hover = RGB(230,230,230);
    t.card = RGB(255,255,255); t.card_line = RGB(222,222,222);
    t.text = RGB(26,26,26); t.muted = RGB(105,105,105);
    const COLORREF accent=ThemeAccent();
    t.accent=accent;
    const int l=(GetRValue(accent)*299+GetGValue(accent)*587+
                 GetBValue(accent)*114)/1000;
    t.accent_text=l>150?RGB(0,0,0):RGB(255,255,255);
    t.nav_sel=RGB(GetRValue(accent)+(255-GetRValue(accent))*86/100,
                  GetGValue(accent)+(255-GetGValue(accent))*86/100,
                  GetBValue(accent)+(255-GetBValue(accent))*86/100);
    t.edit = RGB(252,252,252); t.edit_line = RGB(190,190,190);
    t.button = RGB(246,246,246); t.button_line = RGB(205,205,205);
    t.status_bg = RGB(238,238,238); t.line = RGB(215,215,215);
  }
  return t;
}

// "small" is a macro in the Windows SDK (rpcndr.h: #define small char), which
// MSVC pulls in through windows.h; keep the font member name distinct.
struct Fonts { HFONT ui, bold, small_ui, title, subtitle, italic; };
Fonts g_fonts;
std::wstring g_ui_font_face;
std::wstring LocaleUiFontFace() {
  if (g_self && g_self->config() && g_self->config()->system_font)
    return std::wstring();
  const std::string configured =
      g_self && g_self->config() ? g_self->config()->language : std::string();
  const std::string preferred =
      g_self && g_self->locale() ? g_self->locale()->Get("font") : std::string();
  return cea::UiFontFace(configured.empty() ? "auto" : configured, preferred);
}
HFONT MakeFont(int px, int weight, bool italic) {
  const std::wstring& locale_face = g_ui_font_face;
  /*
   Relive keeps DEFAULT_GUI_FONT (CJK via font linking) unless a modern CJK
   face is actually installed; ClearType fringes would show up in its DIB.
  */
  const bool os_font = g_self && g_self->config() &&
                       g_self->config()->system_font;
  if ((g_classic && locale_face.empty()) || os_font) {
    LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
    HFONT base = reinterpret_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));
    if (base && ::GetObjectW(base, sizeof(lf), &lf) ==
                    static_cast<int>(sizeof(lf))) {
      lf.lfHeight = -F(px); lf.lfWidth = 0; lf.lfWeight = weight;
      lf.lfItalic = italic ? TRUE : FALSE;
      lf.lfCharSet = DEFAULT_CHARSET;
      lf.lfQuality = g_classic ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY;
      HFONT font = ::CreateFontIndirectW(&lf);
      if (font) return font;
    }
  }
  const wchar_t* face = locale_face.empty()
      ? (g_classic ? L"Tahoma" : L"Segoe UI") : locale_face.c_str();
  const DWORD quality = g_classic ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY;
  HFONT f = ::CreateFontW(-F(px), 0, 0, 0, weight, italic ? TRUE : FALSE,
      FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      quality, DEFAULT_PITCH | FF_DONTCARE, face);
  return f ? f : reinterpret_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));
}
void MakeFonts() {
  g_ui_font_face = LocaleUiFontFace();
  g_fonts.ui = MakeFont(14, FW_NORMAL, false);
  g_fonts.bold = MakeFont(14, FW_SEMIBOLD, false);
  g_fonts.small_ui = MakeFont(12, FW_NORMAL, false);
  g_fonts.title = MakeFont(24, FW_SEMIBOLD, false);
  g_fonts.subtitle = MakeFont(13, FW_NORMAL, false);
  g_fonts.italic = MakeFont(14, FW_NORMAL, true);
}
void RebuildUiFonts() {
  const HFONT old[] = {g_fonts.ui, g_fonts.bold, g_fonts.small_ui,
                       g_fonts.title, g_fonts.subtitle, g_fonts.italic};
  MakeFonts();
  for (std::map<int, HWND>::const_iterator it = g_controls.begin();
       it != g_controls.end(); ++it) {
    if (it->second)
      ::SendMessageW(it->second, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_fonts.ui), TRUE);
  }
  for (std::size_t i = 0; i < sizeof(old) / sizeof(old[0]); ++i) {
    if (old[i]) ::DeleteObject(old[i]);
  }
}
void DrawTxt(HDC dc, const std::wstring& text, RECT r, COLORREF color,
             HFONT font, UINT flags, bool preserve_box = false, int dir = -1) {
  const bool rtl=dir<0?g_rtl:(dir!=0);
  HFONT old = reinterpret_cast<HFONT>(::SelectObject(dc, font));
  ::SetTextColor(dc, color);
  ::SetBkMode(dc, TRANSPARENT);
  UINT out=flags;
  if(rtl){
    /*
     GDI only shapes complex scripts when DT_RTLREADING keeps the DT_LEFT
     anchor. DT_RIGHT makes it emit isolated, LTR-ordered Arabic glyphs (or
     nothing at all on a 32bpp DIB), so anchor the box at the trailing edge
     instead of flipping the alignment bit.
    */
    bool complex=false;
    for(std::size_t i=0;i<text.size();++i){
      const wchar_t ch=text[i];
      if((ch>=0x0590&&ch<=0x08FF)||(ch>=0xFB1D&&ch<=0xFEFF)){
        complex=true; break;}
    }
    out=(out|DT_RTLREADING)&~DT_RIGHT;
    if(!(out&(DT_LEFT|DT_CENTER)))out|=DT_LEFT;
    if(!complex&&!(out&DT_CENTER)){
      out=(out|DT_RIGHT)&~DT_LEFT;
    } else if(!preserve_box&&!(out&DT_CENTER)&&
              (flags&(DT_SINGLELINE|DT_WORDBREAK))){
      UINT measure=out&~(DT_END_ELLIPSIS|DT_PATH_ELLIPSIS|
                         DT_WORD_ELLIPSIS);
      RECT probe=r;
      if(flags&DT_WORDBREAK){
        measure&=~DT_WORDBREAK;
        probe.right=probe.left+32767;
      }
      ::DrawTextW(dc,text.c_str(),-1,&probe,
                  measure|DT_CALCRECT|DT_NOPREFIX);
      const int w=probe.right-probe.left;
      if(w>0&&w+2<r.right-r.left)r.left=r.right-w-2;
    }
  }
  ::DrawTextW(dc, text.c_str(), -1, &r, out);
  ::SelectObject(dc, old);
}
void FillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF line) {
  if (g_classic) {
    HBRUSH brush = ::CreateSolidBrush(fill);
    HBRUSH ob = reinterpret_cast<HBRUSH>(::SelectObject(dc, brush));
    HPEN pen = ::CreatePen(PS_SOLID, 1, line);
    HPEN op = reinterpret_cast<HPEN>(::SelectObject(dc, pen));
    ::Rectangle(dc, r.left, r.top, r.right, r.bottom);
    ::SelectObject(dc, op); ::SelectObject(dc, ob);
    ::DeleteObject(pen); ::DeleteObject(brush);
    return;
  }
  HBRUSH brush = ::CreateSolidBrush(fill);
  HBRUSH ob = reinterpret_cast<HBRUSH>(::SelectObject(dc, brush));
  HPEN pen = ::CreatePen(PS_SOLID, 1, line);
  HPEN op = reinterpret_cast<HPEN>(::SelectObject(dc, pen));
  ::RoundRect(dc, r.left, r.top, r.right, r.bottom, S(radius), S(radius));
  ::SelectObject(dc, op); ::SelectObject(dc, ob);
  ::DeleteObject(pen); ::DeleteObject(brush);
}
void FillRect2(HDC dc, const RECT& r, COLORREF color) {
  HBRUSH brush = ::CreateSolidBrush(color);
  ::FillRect(dc, &r, brush);
  ::DeleteObject(brush);
}
const wchar_t kIconGlyphs[] = {
    0xF481,
    0xEE5E,
    0xF115,
    0xF1B7,
    0xF255,
    0xF6AA,
    0xF4A4,
    0xF4CC,
    0xF35A,
    0xEA18,
    0xED6A
};

std::vector<unsigned char> g_icon_font_bytes;
std::map<int, HFONT> g_icon_fonts;
bool g_icon_font_ready = false;

typedef HANDLE(WINAPI* FnAddFontMemResourceEx)(void*, unsigned long,
                                               void*, unsigned long*);
bool LoadIconFont() {
  if (!ReadEmbeddedAsset(CEA_RES_ICON_FONT, &g_icon_font_bytes)) return false;
  DynamicLibrary gdi;
  if (!gdi.Open("gdi32.dll")) return false;
  FnAddFontMemResourceEx fn =
      gdi.ProcAs<FnAddFontMemResourceEx>("AddFontMemResourceEx");
  if (!fn) return false;
  unsigned long count = 0;
  const HANDLE installed = fn(&g_icon_font_bytes[0],
      static_cast<unsigned long>(g_icon_font_bytes.size()), 0, &count);
  return installed != 0 && count > 0;
}

HFONT IconFont(int size) {
  std::map<int, HFONT>::const_iterator it = g_icon_fonts.find(size);
  if (it != g_icon_fonts.end()) return it->second;
  // Glyphs are rendered into a 32bpp DIB; ClearType would leave coloured fringes there.
  HFONT font = ::CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
      L"FluentSystemIcons-Regular");
  if (font) g_icon_fonts[size] = font;
  return font;
}

typedef BOOL(WINAPI* FnGdiAlphaBlend)(HDC,int,int,int,int,HDC,int,int,int,int,
                                      BLENDFUNCTION);
FnGdiAlphaBlend AlphaBlendFn(DynamicLibrary* msimg, DynamicLibrary* gdi) {
  FnGdiAlphaBlend blend = 0;
  if (msimg->Open("msimg32.dll")) {
    blend = msimg->ProcAs<FnGdiAlphaBlend>("AlphaBlend");
    if (!blend) blend = msimg->ProcAs<FnGdiAlphaBlend>("GdiAlphaBlend");
  }
  if (!blend && gdi->Open("gdi32.dll"))
    blend = gdi->ProcAs<FnGdiAlphaBlend>("GdiAlphaBlend");
  return blend;
}

HICON AppIcon(int size) {
  return reinterpret_cast<HICON>(::LoadImageW(
      ::GetModuleHandleW(0), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size,
      LR_DEFAULTCOLOR));
}

unsigned int AvatarAssetId(const std::string& name) {
  const std::string base = name.find_last_of("/\\") == std::string::npos
      ? name : name.substr(name.find_last_of("/\\") + 1);
  const std::string::size_type dot = base.rfind('.');
  const std::string stem = dot == std::string::npos ? base : base.substr(0, dot);
  if (stem.empty()) return 0;
  return EmbeddedAssetId("avatar_" + stem + ".rgba");
}

/* NT 4.0 and plain Win95 have no AlphaBlend at all, and Win98/ME sometimes
   refuse it once the GDI heap is tight. Composite into a screen-depth bitmap
   read back with GetDIBits, then blit the result, using only Win95-level GDI. */
bool SoftwareAlphaBlend(HDC dc, int x, int y, int size,
                        const unsigned char* src, int w, int h) {
  if (!src || size <= 0 || w <= 0 || h <= 0) return false;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, size, size);
  if (!mem || !bmp) {
    if (bmp) ::DeleteObject(bmp);
    if (mem) ::DeleteDC(mem);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bmp);
  ::BitBlt(mem, 0, 0, size, size, dc, x, y, SRCCOPY);
  ::SelectObject(mem, old);
  BITMAPINFO bi;
  ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = size;
  bi.bmiHeader.biHeight = size;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  std::vector<unsigned char> bg(static_cast<std::size_t>(size) * size * 4, 0);
  // The bitmap must not be selected into a DC while GetDIBits/SetDIBits run.
  bool ok = ::GetDIBits(mem, bmp, 0, static_cast<UINT>(size), &bg[0], &bi,
                        DIB_RGB_COLORS) != 0;
  if (ok) {
    const std::size_t row = static_cast<std::size_t>(size) * 4;
    for (int py = 0; py < size; ++py) {
      const int sy = py * h / size;
      const std::size_t dest =
          static_cast<std::size_t>(size - 1 - py) * row;
      for (int px = 0; px < size; ++px) {
        const int sx = px * w / size;
        const unsigned char* s = src +
            (static_cast<std::size_t>(sy) * w + sx) * 4;
        const unsigned int a = s[3];
        if (!a) continue;
        const std::size_t o = dest + static_cast<std::size_t>(px) * 4;
        const unsigned int rest = 255 - a;
        // Embedded RGBA is premultiplied BGRA, matching AC_SRC_ALPHA.
        for (int c = 0; c < 3; ++c)
          bg[o + c] = static_cast<unsigned char>(
              static_cast<unsigned int>(s[c]) +
              static_cast<unsigned int>(bg[o + c]) * rest / 255);
        bg[o + 3] = 255;
      }
    }
    ok = ::SetDIBits(mem, bmp, 0, static_cast<UINT>(size), &bg[0], &bi,
                     DIB_RGB_COLORS) != 0;
  }
  if (ok) {
    old = ::SelectObject(mem, bmp);
    ok = ::BitBlt(dc, x, y, size, size, mem, 0, 0, SRCCOPY) != FALSE;
    ::SelectObject(mem, old);
  }
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
  return ok;
}

bool DrawRgba(HDC dc, int x, int y, int size, unsigned int id, bool round) {
  std::vector<unsigned char> bytes;
  if (!ReadEmbeddedAsset(id, &bytes) || bytes.size() < 8) return false;
  const unsigned int w = bytes[0] | (bytes[1] << 8) |
                         (bytes[2] << 16) | (static_cast<unsigned int>(bytes[3]) << 24);
  const unsigned int h = bytes[4] | (bytes[5] << 8) |
                         (bytes[6] << 16) | (static_cast<unsigned int>(bytes[7]) << 24);
  if (w == 0 || h == 0 || w > 4096 || h > 4096) return false;
  const std::size_t pixels = static_cast<std::size_t>(w) * h * 4;
  if (bytes.size() < 8 + pixels) return false;
  // Probe both AlphaBlend (msimg32.dll, Win2000~Win7) and GdiAlphaBlend (newer alias).
  DynamicLibrary msimg, gdi;
  FnGdiAlphaBlend blend = AlphaBlendFn(&msimg, &gdi);
  BITMAPINFO bi; ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = static_cast<LONG>(w);
  bi.bmiHeader.biHeight = -static_cast<LONG>(h);
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = 0;
  HBITMAP bmp = ::CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
  if (!bmp || !bits) { if (bmp) ::DeleteObject(bmp); return false; }
  unsigned char* dst = static_cast<unsigned char*>(bits);
  for (std::size_t i = 0; i < pixels; ++i) dst[i] = bytes[8 + i];
  if (round) {
    const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    const double radius = (w < h ? w : h) / 2.0;
    for (unsigned int py = 0; py < h; ++py) {
      for (unsigned int px = 0; px < w; ++px) {
        const double dx = px - cx, dy = py - cy;
        if (dx * dx + dy * dy > radius * radius) {
          const std::size_t o = (static_cast<std::size_t>(py) * w + px) * 4;
          dst[o] = dst[o + 1] = dst[o + 2] = dst[o + 3] = 0;
        }
      }
    }
  }
  HDC mem = ::CreateCompatibleDC(dc);
  HGDIOBJ old = ::SelectObject(mem, bmp);
  BLENDFUNCTION bf; ZeroMemory(&bf, sizeof(bf));
  bf.BlendOp = AC_SRC_OVER;
  bf.SourceConstantAlpha = 255;
  bf.AlphaFormat = AC_SRC_ALPHA;
  BOOL ok = blend
      ? blend(dc, x, y, size, size, mem, 0, 0, static_cast<int>(w),
              static_cast<int>(h), bf)
      : FALSE;
  ::SelectObject(mem, old);
  ::DeleteDC(mem);
  ::DeleteObject(bmp);
  if (ok) return true;
  return SoftwareAlphaBlend(dc, x, y, size, &bytes[8],
                            static_cast<int>(w), static_cast<int>(h));
}

bool DrawGlyphSupersampled(HDC dc, int x, int y, int size, int kind,
                           COLORREF color) {
  const int big = size * 4;
  const int pad = big / 2;
  const int canvas = big + pad * 2;
  HFONT font = IconFont(big);
  DynamicLibrary msimg, gdi;
  FnGdiAlphaBlend blend = AlphaBlendFn(&msimg, &gdi);
  if (!font || !blend || big <= 0 || canvas > 1024) return false;
  BITMAPINFO bi; ZeroMemory(&bi, sizeof(bi));
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = canvas;
  bi.bmiHeader.biHeight = -canvas;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = 0;
  HBITMAP bmp = ::CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
  if (!bmp || !bits) { if (bmp) ::DeleteObject(bmp); return false; }
  unsigned char* dst = static_cast<unsigned char*>(bits);
  ZeroMemory(dst, static_cast<std::size_t>(canvas) * canvas * 4);
  HDC mem = ::CreateCompatibleDC(dc);
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  HFONT old_font = reinterpret_cast<HFONT>(::SelectObject(mem, font));
  ::SetTextColor(mem, RGB(255,255,255));
  ::SetBkColor(mem, RGB(0,0,0));
  ::SetBkMode(mem, TRANSPARENT);
  RECT box = {pad, pad, pad + big, pad + big};
  const wchar_t glyph = kIconGlyphs[kind];
  ::DrawTextW(mem, &glyph, 1, &box,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
  ::SelectObject(mem, old_font);
  const unsigned char r = static_cast<unsigned char>(GetRValue(color));
  const unsigned char g = static_cast<unsigned char>(GetGValue(color));
  const unsigned char b = static_cast<unsigned char>(GetBValue(color));
  for (int i = 0; i < canvas * canvas; ++i) {
    const unsigned int a = dst[static_cast<std::size_t>(i) * 4] >
                                   dst[static_cast<std::size_t>(i) * 4 + 1]
                               ? dst[static_cast<std::size_t>(i) * 4]
                               : dst[static_cast<std::size_t>(i) * 4 + 1];
    const unsigned int alpha = a > dst[static_cast<std::size_t>(i) * 4 + 2]
                                   ? a : dst[static_cast<std::size_t>(i) * 4 + 2];
    dst[static_cast<std::size_t>(i) * 4] =
        static_cast<unsigned char>(b * alpha / 255);
    dst[static_cast<std::size_t>(i) * 4 + 1] =
        static_cast<unsigned char>(g * alpha / 255);
    dst[static_cast<std::size_t>(i) * 4 + 2] =
        static_cast<unsigned char>(r * alpha / 255);
    dst[static_cast<std::size_t>(i) * 4 + 3] =
        static_cast<unsigned char>(alpha);
  }
  BLENDFUNCTION bf; ZeroMemory(&bf, sizeof(bf));
  bf.BlendOp = AC_SRC_OVER;
  bf.SourceConstantAlpha = 255;
  bf.AlphaFormat = AC_SRC_ALPHA;
  BOOL ok = FALSE;
  if (g_classic) {
    ok = blend(dc, x, y, size, size, mem, pad, pad, big, big, bf);
  } else {
    int min_x = canvas, min_y = canvas, max_x = -1, max_y = -1;
    for (int row = 0; row < canvas; ++row) {
      for (int col = 0; col < canvas; ++col) {
        if (dst[static_cast<std::size_t>(row * canvas + col) * 4 + 3] <= 4)
          continue;
        if (col < min_x) min_x = col;
        if (col > max_x) max_x = col;
        if (row < min_y) min_y = row;
        if (row > max_y) max_y = row;
      }
    }
    if (max_x >= 0) {
      const int bw = max_x - min_x + 1, bh = max_y - min_y + 1;
      const int side = bw > bh ? bw : bh;
      const int fit = size * 92 / 100;
      const int dw = fit * bw / side, dh = fit * bh / side;
      ok = blend(dc, x + (size - dw) / 2, y + (size - dh) / 2,
                 dw, dh, mem, min_x, min_y, bw, bh, bf);
    }
  }
  ::SelectObject(mem, old_bmp);
  ::DeleteDC(mem);
  ::DeleteObject(bmp);
  return ok != FALSE;
}

void DrawGlyph(HDC dc, int x, int y, int size, int kind, COLORREF color) {
  if (g_icon_font_ready && kind >= 0 &&
      kind < static_cast<int>(sizeof(kIconGlyphs) / sizeof(kIconGlyphs[0]))) {
    if (DrawGlyphSupersampled(dc, x, y, size, kind, color)) return;
    HFONT font = IconFont(size);
    if (font) {
      HFONT old = reinterpret_cast<HFONT>(::SelectObject(dc, font));
      ::SetTextColor(dc, color);
      ::SetBkMode(dc, TRANSPARENT);
      const wchar_t glyph = kIconGlyphs[kind];
      const int pad = size / 4 + 2;
      RECT box = {x - pad, y - pad, x + size + pad, y + size + pad};
      ::DrawTextW(dc, &glyph, 1, &box,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
      ::SelectObject(dc, old);
      return;
    }
  }
  HPEN pen = ::CreatePen(PS_SOLID, S(2), color);
  HPEN op = reinterpret_cast<HPEN>(::SelectObject(dc, pen));
  HBRUSH ob = reinterpret_cast<HBRUSH>(
      ::SelectObject(dc, ::GetStockObject(NULL_BRUSH)));
  const int r = x + size, b = y + size;
  const int m = x + size / 2, cy = y + size / 2;
  switch (kind) {
    case kIconHome:
      ::MoveToEx(dc, x, cy, 0); ::LineTo(dc, m, y); ::LineTo(dc, r, cy);
      ::Rectangle(dc, x + S(3), cy, r - S(3), b); break;
    case kIconDialog: case kIconToast:
      ::RoundRect(dc, x, y + S(2), r, b - S(2), S(4), S(4));
      ::MoveToEx(dc, x + S(4), y + S(7), 0); ::LineTo(dc, r - S(4), y + S(7));
      ::MoveToEx(dc, x + S(4), y + S(12), 0); ::LineTo(dc, m, y + S(12)); break;
    case kIconCapture:
      ::RoundRect(dc, x, y + S(4), r, b, S(3), S(3));
      ::Ellipse(dc, m - S(5), y + S(9), m + S(5), y + S(19)); break;
    case kIconSettings:
      ::Ellipse(dc, m - S(5), cy - S(5), m + S(5), cy + S(5));
      ::MoveToEx(dc, x, cy, 0); ::LineTo(dc, x + S(4), cy);
      ::MoveToEx(dc, r - S(4), cy, 0); ::LineTo(dc, r, cy);
      ::MoveToEx(dc, m, y, 0); ::LineTo(dc, m, y + S(4));
      ::MoveToEx(dc, m, b - S(4), 0); ::LineTo(dc, m, b); break;
    case kIconAbout:
      ::Ellipse(dc, x, y, r, b);
      ::MoveToEx(dc, m, y + S(9), 0); ::LineTo(dc, m, b - S(5)); break;
    case kIconMerge:
      ::Rectangle(dc, x, y, m, b); ::Rectangle(dc, m, y, r, b); break;
    case kIconShield:
      ::MoveToEx(dc, x, y + S(2), 0); ::LineTo(dc, r, y + S(2));
      ::LineTo(dc, r, cy); ::LineTo(dc, m, b); ::LineTo(dc, x, cy);
      ::LineTo(dc, x, y + S(2));
      ::MoveToEx(dc, m, y + S(8), 0); ::LineTo(dc, m, b - S(6)); break;
    case kIconExit:
      ::Rectangle(dc, m - S(2), y, r, b - S(8));
      ::Rectangle(dc, x, y + S(8), m + S(2), b);
      ::MoveToEx(dc, x + S(6), y + S(14), 0); ::LineTo(dc, m - S(4), b - S(6));
      ::MoveToEx(dc, m - S(4), y + S(14), 0); ::LineTo(dc, x + S(6), b - S(6)); break;
    default:
      ::Rectangle(dc, x, y + S(4), r, b - S(2));
      ::MoveToEx(dc, x, y + S(9), 0); ::LineTo(dc, r, y + S(9)); break;
  }
  ::SelectObject(dc, ob); ::SelectObject(dc, op); ::DeleteObject(pen);
}

struct Control {
  int id, page, x, y, w, h, flags;
  Kind kind; const char* key; bool primary;
  Control(int i,int p,int X,int Y,int W,int H,Kind k,const char* t=0,
          bool pr=false,int f=0)
    : id(i),page(p),x(X),y(Y),w(W),h(H),flags(f),kind(k),key(t),primary(pr) {}
};
struct Label {
  int page, x, y, w, h, px; const char* key; std::wstring literal;
  bool bold, muted, formatted; UINT flags;
  Label(int p,int X,int Y,int W,int H,const char* k,const std::wstring& lit,
        int size,bool b,bool m,UINT f,bool fmt=false)
    : page(p),x(X),y(Y),w(W),h(H),px(size),key(k),literal(lit),
      bold(b),muted(m),formatted(fmt),flags(f) {}
};
struct Card { int page,x,y,w,h; Card(int p,int X,int Y,int W,int H):page(p),x(X),y(Y),w(W),h(H){} };
struct GlyphSpec { int page,x,y,size,kind; GlyphSpec(int p,int X,int Y,int Z,int K):page(p),x(X),y(Y),size(Z),kind(K){} };
struct NavSpec { RECT r; int page; const char* key; int glyph; };
struct Layout {
  int cw,ch,content_x,content_y,content_w,content_h,body_y,virtual_h;
  std::vector<Card> cards; std::vector<Label> labels;
  std::vector<Control> controls; std::vector<GlyphSpec> glyphs;
  std::vector<NavSpec> nav;
};
Layout g_layout;
int NavEdgeX(){
  const Layout& L=g_layout;
  return g_rtl?L.content_x+L.content_w+S(kPad)/2
              :L.content_x-S(kPad)/2;
}
void MirrorLayout(Layout& L){
  if(!g_rtl)return;
  const int cw=L.cw, frame=L.content_w;
  for(std::size_t i=0;i<L.cards.size();++i)L.cards[i].x=frame-L.cards[i].x-L.cards[i].w;
  for(std::size_t i=0;i<L.labels.size();++i)L.labels[i].x=frame-L.labels[i].x-L.labels[i].w;
  for(std::size_t i=0;i<L.controls.size();++i)L.controls[i].x=frame-L.controls[i].x-L.controls[i].w;
  for(std::size_t i=0;i<L.glyphs.size();++i)L.glyphs[i].x=frame-L.glyphs[i].x-L.glyphs[i].size;
  for(std::size_t i=0;i<L.nav.size();++i){
    const int left=L.nav[i].r.left,right=L.nav[i].r.right;
    L.nav[i].r.left=cw-right; L.nav[i].r.right=cw-left;
  }
  L.content_x=cw-L.content_x-frame;
}
struct ColumnChunk { int start_y, end_y, dx, dy; };
void ReflowColumns(Layout& L,int full_w,int col_w,int cols,int gap){
  struct Row { int y,h; };
  std::vector<Row> rows;
  for(std::size_t i=0;i<L.cards.size();++i){
    const Card& c=L.cards[i]; if(c.page!=g_page)continue;
    bool found=false;
    for(std::size_t j=0;j<rows.size();++j)
      if(rows[j].y==c.y){rows[j].h=c.h>rows[j].h?c.h:rows[j].h;found=true;break;}
    if(!found)rows.push_back(Row{c.y,c.h});
  }
  if(rows.size()<2)return;
  std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){return a.y<b.y;});
  for(std::size_t i=0;i<rows.size();++i)rows[i].h+=gap;
  int total=0; for(std::size_t i=0;i<rows.size();++i)total+=rows[i].h;
  const int target=total/cols;
  std::vector<ColumnChunk> chunks;
  std::size_t first=0; int acc=0;
  for(std::size_t i=0;i<rows.size();++i){
    acc+=rows[i].h;
    const bool last_chunk=chunks.size()==static_cast<std::size_t>(cols-1);
    if(last_chunk||i+1==rows.size()||
       (acc>=target*(static_cast<int>(chunks.size())+1)&&i+1<rows.size())){
      const int start=rows[first].y;
      const int end=rows[i].y+rows[i].h;
      const int slot=static_cast<int>(chunks.size());
      const int dx=(g_rtl?(cols-1-slot):slot)*(col_w+gap);
      chunks.push_back(ColumnChunk{start,end,dx,rows[0].y-start});
      first=i+1; acc=0;
      if(static_cast<int>(chunks.size())>=cols)break;
    }
  }
  if(chunks.empty())return;
  auto Pick = [&chunks](int cy) -> const ColumnChunk* {
    for(std::size_t i=0;i<chunks.size();++i)
      if(cy<chunks[i].end_y)return &chunks[i];
    return &chunks[chunks.size()-1];
  };
  for(std::size_t i=0;i<L.cards.size();++i){Card& c=L.cards[i];
    if(c.page!=g_page)continue; const ColumnChunk* k=Pick(c.y+c.h/2);
    c.x+=k->dx; c.y+=k->dy;}
  for(std::size_t i=0;i<L.labels.size();++i){Label& l=L.labels[i];
    if(l.page!=g_page)continue; const ColumnChunk* k=Pick(l.y+l.h/2);
    l.x+=k->dx; l.y+=k->dy;}
  for(std::size_t i=0;i<L.controls.size();++i){Control& c=L.controls[i];
    if(c.page!=g_page)continue; const ColumnChunk* k=Pick(c.y+c.h/2);
    c.x+=k->dx; c.y+=k->dy;}
  for(std::size_t i=0;i<L.glyphs.size();++i){GlyphSpec& g=L.glyphs[i];
    if(g.page!=g_page)continue; const ColumnChunk* k=Pick(g.y+g.size/2);
    g.x+=k->dx; g.y+=k->dy;}
  int max_h=0;
  for(std::size_t i=0;i<L.cards.size();++i)
    if(L.cards[i].page==g_page&&L.cards[i].y+L.cards[i].h>max_h)
      max_h=L.cards[i].y+L.cards[i].h;
  for(std::size_t i=0;i<L.controls.size();++i)
    if(L.controls[i].page==g_page&&L.controls[i].y+L.controls[i].h>max_h)
      max_h=L.controls[i].y+L.controls[i].h;
  for(std::size_t i=0;i<L.labels.size();++i)
    if(L.labels[i].page==g_page&&L.labels[i].y+L.labels[i].h>max_h)
      max_h=L.labels[i].y+L.labels[i].h;
  L.virtual_h=max_h+S(24);
  L.content_w=full_w;
}

void AddCard(Layout& L,int p,int x,int y,int w,int h){L.cards.push_back(Card(p,x,y,w,h));}
void AddLabel(Layout& L,int p,int x,int y,int w,int h,const char* k,int px,
              bool bold=false,bool muted=false,
              UINT f=DT_LEFT|DT_VCENTER|DT_SINGLELINE,bool formatted=false){
  L.labels.push_back(Label(p,x,y,w,h,k,std::wstring(),px,bold,muted,f,formatted));}
void AddLiteral(Layout& L,int p,int x,int y,int w,int h,const std::wstring& s,
                int px,bool bold=false,bool muted=false,
                UINT f=DT_LEFT|DT_TOP|DT_WORDBREAK){
  L.labels.push_back(Label(p,x,y,w,h,0,s,px,bold,muted,f));}
void AddCtl(Layout& L,int p,int id,Kind k,int x,int y,int w,int h,
            const char* key=0,bool primary=false,int flags=0){
  L.controls.push_back(Control(id,p,x,y,w,h,k,key,primary,flags));}
void AddField(Layout& L,int p,int id,Kind k,int x,int y,int w,int h,
              const char* key,int flags=0){
  AddLabel(L,p,x,y,w,S(18),key,12,false,true);
  AddCtl(L,p,id,k,x,y+S(20),w,h,0,false,flags);}
struct Action { int id; const char* key; bool primary; };
int ButtonMinWidth(const char* key){
  if(!key||!g_hwnd)return 0;
  HDC dc=::GetDC(g_hwnd);
  const int w=TextWidth(dc,T(key),g_fonts.ui)+S(24);
  ::ReleaseDC(g_hwnd,dc);
  return w;
}
int AddActionRow(Layout& L,int p,int x,int y,int full,
                 const Action* actions,int count){
  if(count<=0)return 0;
  const int gap=S(12);
  int cols=g_classic?2:(count<4?count:4);
  int wanted=0;
  for(int i=0;i<count;++i)
    if(ButtonMinWidth(actions[i].key)>wanted)wanted=ButtonMinWidth(actions[i].key);
  while(cols>1&&(full-gap*(cols-1))/cols<wanted)--cols;
  const int bw=(full-gap*(cols-1))/cols;
  const int row_h=S(44);
  for(int i=0;i<count;++i){
    const int col=i%cols, row=i/cols;
    AddCtl(L,p,actions[i].id,kButton,x+col*(bw+gap),y+row*row_h,
           bw,S(34),actions[i].key,actions[i].primary);
  }
  return ((count+cols-1)/cols)*row_h;
}
void AddFieldPair(Layout& L,int p,int id1,Kind k1,int id2,Kind k2,int x,int y,
                  int half,const char* key1,const char* key2){
  AddField(L,p,id1,k1,x,y,S(220),S(28),key1);
  AddField(L,p,id2,k2,x+half+S(16),y,S(220),S(28),key2);
}
void AddGlyph(Layout& L,int p,int x,int y,int size,int kind){
  L.glyphs.push_back(GlyphSpec(p,x,y,size,kind));}

const char* const kTitles[kPageCount] = {
  0, keys::kWindowGroupDialog, keys::kWindowGroupToast,
  keys::kBalloonPageTitle, keys::kWindowCaptureOptions,
  keys::kUacTitle, keys::kSettingsTitle, 0};
const char* const kSubtitles[kPageCount] = {
  keys::kHomeSubtitle, keys::kDialogSubtitle, keys::kToastSubtitle,
  keys::kBalloonPageSubtitle, keys::kCaptureSubtitle,
  keys::kUacSubtitle, keys::kSettingsSubtitle, 0};

bool SpecialMode() {
  return g_self && g_self->config()->dialog_mode == "special";
}
std::vector<std::string> SpecialTypesHere() {
  return AvailableSpecialTypes(g_self->version());
}
std::string SpecialTypeHere() {
  const AppConfig& c = *g_self->config();
  const std::vector<std::string> types = SpecialTypesHere();
  for (std::size_t i = 0; i < types.size(); ++i)
    if (types[i] == c.special_type) return types[i];
  return types.empty() ? std::string() : types[0];
}
bool StoppedTitleField(){
  const std::string type=SpecialTypeHere();
  return SpecialMode()&&(type=="stopped"||type=="not_responding");
}
int SpecialColorIndex(const std::string& id) {
  for (int i = 0; i < SpecialBsodColorCount(); ++i)
    if (id == SpecialBsodColorIds()[i]) return i;
  return SpecialBsodColorCount();
}
int DialogApiSelection(const AppConfig& c) {
  if (c.dialog_mode == "special")
    return IndexOf(SpecialTypesHere(), c.special_type);
  return IndexOf(AvailableDialogApis(g_self->version()), c.dialog_type);
}
std::vector<std::string> SplitSpecialOptions(const std::string& text) {
  std::vector<std::string> out(5);
  std::string::size_type start=0;
  int i=0;
  while(i<5){
    const std::string::size_type bar=text.find('|',start);
    out[i]=text.substr(start,bar==std::string::npos?std::string::npos:bar-start);
    if(bar==std::string::npos)break;
    start=bar+1; ++i;
  }
  return out;
}
void AddLiteralField(Layout& L, int p, int id, Kind k, int x, int y, int w,
                     int h, const std::wstring& label, int flags = 0) {
  AddLiteral(L, p, x, y, w, S(18), label, 12, false, true);
  AddCtl(L, p, id, k, x, y + S(20), w, h, 0, false, flags);
}

void BuildHome(Layout& L) {
  const int side=g_native_controls?::GetSystemMetrics(SM_CXVSCROLL)/2:0;
  const int inner=L.content_w-2*side;
  const int p=kPageHome, gap=S(16), w=(inner-gap)/2, h=S(158), y0=L.body_y;
  const int x0=side+(inner-gap-2*w)/2;
  struct E { int id,glyph; const char *title,*desc,*button; };
  const bool balloon_card=!g_toast_capable&&!g_reliveex_line;
  std::vector<E> items;
  items.push_back(E{kIdBtnHomeCapture,kIconCapture,keys::kWindowNavCapture,keys::kWindowCardCaptureDesc,keys::kWindowCardOpenCapture});
  items.push_back(E{kIdBtnHomeDialog,kIconDialog,keys::kWindowNavDialog,keys::kWindowCardDialogDesc,keys::kWindowCardOpenDialog});
  if(g_toast_capable)
    items.push_back(E{kIdBtnHomeToast,kIconToast,keys::kWindowNavToast,
                      keys::kWindowCardToastDesc,keys::kWindowCardOpenToast});
  else if(balloon_card)
    items.push_back(E{kIdBtnHomeToast,kIconBalloon,keys::kBalloonPageTitle,
                      keys::kBalloonPageSubtitle,keys::kWindowCardOpenBalloon});
  items.push_back(E{kIdBtnHomeIcons,kIconDesktop,keys::kCaptureDesktopIcons,keys::kWindowCardIconsDesc,keys::kWindowCaptureNow});
  items.push_back(E{kIdBtnHomeCompose,kIconMerge,keys::kWindowCardMergeBmps,keys::kWindowCardComposeDesc,keys::kComposeExport});
  items.push_back(E{kIdBtnHomeSettings,kIconSettings,keys::kSettingsTitle,keys::kWindowCardSettingsDesc,keys::kWindowCardOpenSettings});
  for(std::size_t i=0;i<items.size();++i){
    const int x=x0+static_cast<int>(i%2)*(w+gap), y=y0+static_cast<int>(i/2)*(h+gap);
    AddCard(L,p,x,y,w,h);
    const int icon_size=g_classic?S(24):S(20);
    const int icon_inset=(S(24)-icon_size)/2;
    AddGlyph(L,p,x+S(20)+icon_inset,y+S(18)+icon_inset,icon_size,items[i].glyph);
    AddLiteral(L,p,x+S(20),y+S(52),w-S(40),S(22),T(items[i].title),15,true);
    AddLiteral(L,p,x+S(20),y+S(80),w-S(40),S(38),T(items[i].desc),12,false,true);
    AddCtl(L,p,items[i].id,kButton,x+S(20),y+h-S(48),S(140),S(32),items[i].button,i==0);
  }
}
void BuildCapture(Layout& L) {
  const int p=kPageCapture, hidden=kPageHidden, in=S(24), full=L.content_w-in*2;
  const int half=(full-S(16))/2;
  int y=L.body_y;
  const bool desktop=g_self->config()->capture_target=="desktop_icons";
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kWindowCaptureOptions),16,true);
  int yy=y+S(52);
  AddField(L,p,kIdComboTarget,kCombo,in,yy,half,S(28),keys::kWindowCaptureTarget);
  // Overlay selection needs layered windows; ReliveEX only offers the hotkey path.
  AddField(L,desktop||g_reliveex_line?hidden:p,kIdComboMethod,kCombo,
           in+half+S(16),yy,half,S(28),keys::kWindowCaptureMethod);
  yy+=S(62);
  AddCtl(L,desktop?hidden:p,kIdToggleKeepCeaVisible,kToggle,in,yy,full,S(26),keys::kCaptureKeepCea);
  if(!desktop)yy+=S(38);
  const bool xp_shadow=desktop&&caps::HasDesktopIconTextShadow(g_self->version());
  if(desktop){
    AddField(L,p,kIdEditDelay,kEdit,in,yy,half,S(28),keys::kWindowCaptureIconsDelay);
    AddCtl(L,p,kIdToggleSeparate,kToggle,in+half+S(16),yy+S(18),half,S(26),keys::kWindowCaptureTaskbar); yy+=S(62);
    if(xp_shadow){
      AddCtl(L,p,kIdToggleDesktopTextShadow,kToggle,in,yy,full,S(26),keys::kCaptureDesktopTextShadow);
      yy+=S(42);
    }
  } else {
    AddField(L,hidden,kIdEditDelay,kEdit,in,yy,half,S(28),keys::kWindowCaptureIconsDelay);
    AddCtl(L,hidden,kIdToggleSeparate,kToggle,in+half+S(16),yy+S(18),half,S(26),keys::kWindowCaptureTaskbar);
  }
  if(!xp_shadow)
    AddCtl(L,hidden,kIdToggleDesktopTextShadow,kToggle,in,yy,full,S(26),keys::kCaptureDesktopTextShadow);
  // No balloon/Toast shell before Win8, so there is nothing to notify with.
  AddCtl(L,g_reliveex_line?hidden:p,kIdToggleNotifyCapture,kToggle,in,yy,full,
         S(26),keys::kSettingsNotifyOnCapture);
  if(!g_reliveex_line)yy+=S(42);
  AddCtl(L,p,kIdBtnCapture,kButton,in,yy,S(180),S(34),keys::kWindowCaptureNow,true);
  AddCtl(L,g_reliveex_line?hidden:p,kIdBtnShowNotify,kButton,in+S(192),yy,
         S(180),S(34),keys::kWindowShowNotification);
  const int card_h=yy-y+S(50);
  AddCard(L,p,0,y,L.content_w,card_h);
  y+=card_h+S(20);
  AddCard(L,p,0,y,L.content_w,S(280));
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kComposeTitle),16,true);
  yy=y+S(52);
  AddField(L,p,kIdEditWhite,kEdit,in,yy,half-S(90),S(28),keys::kComposeWhite);
  AddCtl(L,p,kIdBtnBrowseWhite,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonBrowse);
  AddField(L,p,kIdEditBlack,kEdit,in+half+S(16),yy,half-S(90),S(28),keys::kComposeBlack);
  AddCtl(L,p,kIdBtnBrowseBlack,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonBrowse); yy+=S(62);
  AddField(L,p,kIdEditComposeOut,kEdit,in,yy,full-S(90),S(28),keys::kComposeOutput);
  AddCtl(L,p,kIdBtnBrowseComposeOut,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonBrowse); yy+=S(62);
  AddCtl(L,p,kIdBtnComposeExport,kButton,in,yy,S(200),S(34),keys::kComposeExport,true);
}
struct DlgRef { int id; Kind kind; int flags; };
void ReserveDialogControls(Layout& L,int p){
  static const DlgRef refs[]={
    {kIdComboDialogMode,kCombo,0},{kIdComboDialogApi,kCombo,0},
    {kIdEditDialogTitle,kEdit,0},{kIdEditDialogInstruction,kEdit,0},
    {kIdEditDialogContent,kEdit,1},{kIdComboDialogButtons,kCombo,0},
    {kIdComboTemplateFormat,kCombo,0},
    {kIdBtnResetDialogCustom,kButton,0},{kIdBtnPreviewDialog,kButton,0},
    {kIdBtnDialogExportTpl,kButton,0},{kIdBtnDialogImportTpl,kButton,0},
    {kIdComboTitleIconKind,kCombo,0},{kIdComboBodyIconKind,kCombo,0},
    {kIdEditTitleIcon,kEdit,0},{kIdBtnBrowseTitleIcon,kButton,0},
    {kIdEditBodyIcon,kEdit,0},{kIdBtnBrowseBodyIcon,kButton,0},
    {kIdBtnPickFont,kButton,0},{kIdBtnResetFont,kButton,0},
    {kIdToggleButtonsCustom,kToggle,0},
    {kIdEditSpecialWinverApp,kEdit,0},{kIdEditSpecialWinverText,kEdit,0},
    {kIdEditSpecialBsodTitle,kEdit,0},{kIdEditSpecialBsodText,kEdit,1},
    {kIdComboSpecialBsodColor,kCombo,0},{kIdEditSpecialBsodColorValue,kEdit,0},
    {kIdEditSpecialStopIcon,kEdit,0},{kIdBtnBrowseSpecialStopIcon,kButton,0},
    {kIdEditSpecialStopTitleIcon,kEdit,0},
    {kIdBtnBrowseSpecialStopTitleIcon,kButton,0},
    {kIdComboSpecialStopCount,kCombo,0},{kIdBtnSpecialAddOption,kButton,0},
    {kIdEditSpecialStopOption1,kEdit,0},{kIdEditSpecialStopOption2,kEdit,0},
    {kIdEditSpecialStopOption3,kEdit,0},{kIdEditSpecialStopOption4,kEdit,0},
    {kIdEditSpecialStopOption5,kEdit,0},{kIdEditSpecialStopDetail,kEdit,0},
    {kIdToggleSpecialShowDetails,kToggle,0}};
  for(std::size_t i=0;i<sizeof(refs)/sizeof(refs[0]);++i){
    bool found=false;
    for(std::size_t j=0;j<L.controls.size();++j)
      if(L.controls[j].id==refs[i].id&&L.controls[j].page==p){found=true;break;}
    if(!found)AddCtl(L,kPageHidden,refs[i].id,refs[i].kind,0,0,S(10),S(10),
                     0,false,refs[i].flags);
  }
}
void BuildDialog(Layout& L) {
  const int p=kPageDialog, in=S(24), full=L.content_w-in*2;
  const int half=(full-S(16))/2;
  const AppConfig* cfg=g_self->config();
  const bool special=SpecialMode();
  const std::string stype=SpecialTypeHere();
  const bool bsod=special&&stype=="bsod";
  const bool stopped=special&&stype=="stopped";
  const bool no_response=special&&stype=="not_responding";
  const bool winver=special&&stype=="winver";
  const bool generic=!special||stopped||no_response;
  const bool font_allowed=!special||bsod;
  const bool custom_title=cfg->dialog_title_icon_kind=="custom";
  const bool custom_body=cfg->dialog_body_icon_kind=="custom";
  const bool color_custom=cfg->special_bsod_color=="custom";
  int y=L.body_y;
  auto Begin=[&](const char* header){
    const int top=y;
    if(header)AddLiteral(L,p,in,top+S(16),full,S(24),T(header),16,true);
    return top;
  };
  auto End=[&](int top,int yy){
    const int h=yy-top+S(12);
    AddCard(L,p,0,top,L.content_w,h);
    y=top+h+S(20);
  };
  int top=Begin(0);
  int yy=top+S(16);
  AddField(L,p,kIdComboDialogMode,kCombo,in,yy,half,S(28),keys::kWindowDialogMode);
  AddField(L,p,kIdComboDialogApi,kCombo,in+half+S(16),yy,half,S(28),
           special?keys::kWindowDialogType:keys::kWindowDialogApiType); yy+=S(62);
  if(bsod){
    AddField(L,p,kIdEditSpecialBsodTitle,kEdit,in,yy,full,S(28),keys::kWindowDialogTitle); yy+=S(62);
    AddField(L,p,kIdEditSpecialBsodText,kEdit,in,yy,full,S(64),keys::kWindowDialogContent,1); yy+=S(98);
    AddField(L,p,kIdComboSpecialBsodColor,kCombo,in,yy,half,S(28),keys::kSpecialBsodColor);
    if(color_custom)
      AddField(L,p,kIdEditSpecialBsodColorValue,kEdit,in+half+S(16),yy,half,S(28),keys::kSpecialBsodColorValue);
    yy+=S(62);
  }
  if(generic){
    AddField(L,p,kIdEditDialogTitle,kEdit,in,yy,full,S(28),
             (stopped||no_response)?keys::kSpecialProgram:keys::kWindowDialogTitle); yy+=S(62);
    /*
     The instruction line belongs to the custom / TaskDialog window, which
     needs Vista or later. Relive and ReliveEX run on XP and earlier, so that
     field is always disabled there; drop it from the layout entirely.
    */
    if(!g_classic){
      AddField(L,p,kIdEditDialogInstruction,kEdit,in,yy,full,S(28),keys::kWindowDialogInstruction); yy+=S(62);
    }
    AddField(L,p,kIdEditDialogContent,kEdit,in,yy,full,S(64),keys::kWindowDialogContent,1); yy+=S(98);
  }
  /*
   Title/body icon selection belongs to the same card as the dialog fields,
   matching the Modern layout; a separate card leaves a blank strip between them.
  */
  if(!special){
    AddField(L,p,kIdComboTitleIconKind,kCombo,in,yy,half,S(28),keys::kDialogTitleIcon);
    AddField(L,p,kIdComboBodyIconKind,kCombo,in+half+S(16),yy,half,S(28),keys::kDialogBodyIcon); yy+=S(62);
    if(custom_title||custom_body){
      if(custom_title){
        AddField(L,p,kIdEditTitleIcon,kEdit,in,yy,half-S(90),S(28),keys::kDialogIconFile);
        AddCtl(L,p,kIdBtnBrowseTitleIcon,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonPickIcon);
      }
      if(custom_body){
        AddField(L,p,kIdEditBodyIcon,kEdit,in+half+S(16),yy,half-S(90),S(28),keys::kDialogIconFile);
        AddCtl(L,p,kIdBtnBrowseBodyIcon,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonPickIcon);
      }
      yy+=S(62);
    }
  }
  End(top,yy);
  if(!special){
    top=Begin(keys::kWindowDialogButtons);
    yy=top+S(52);
    AddCtl(L,p,kIdComboDialogButtons,kCombo,in,yy,S(220),S(28));
    yy+=S(62);
    End(top,yy);
  }
  if(winver||stopped||no_response){
    top=Begin(SpecialTypeLabelKey(stype));
    yy=top+S(52);
    if(winver){
      AddField(L,p,kIdEditSpecialWinverApp,kEdit,in,yy,full,S(28),keys::kSpecialProgram); yy+=S(62);
      AddField(L,p,kIdEditSpecialWinverText,kEdit,in,yy,full,S(28),keys::kSpecialWinverText); yy+=S(62);
    }
    if(stopped||no_response){
      // Title bar icon on the left, in-window program icon on the right.
      AddField(L,p,kIdEditSpecialStopTitleIcon,kEdit,in,yy,half-S(90),S(28),keys::kSpecialStopTitleIcon);
      AddCtl(L,p,kIdBtnBrowseSpecialStopTitleIcon,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonPickIcon);
      AddField(L,p,kIdEditSpecialStopIcon,kEdit,in+half+S(16),yy,half-S(90),S(28),keys::kSpecialStopProgramIcon);
      AddCtl(L,p,kIdBtnBrowseSpecialStopIcon,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonPickIcon);
      yy+=S(62);
      AddField(L,p,kIdComboSpecialStopCount,kCombo,in,yy,S(220),S(28),keys::kSpecialStopOptionCount);
      AddCtl(L,p,kIdBtnSpecialAddOption,kButton,in+half+S(16),yy+S(20),S(120),S(28),keys::kDialogButtonAdd); yy+=S(62);
      int count=cfg->special_stop_option_count;
      if(count<1||count>5)count=3;
      for(int i=0;i<count;++i){
        const int x=in+(i%2)*(half+S(16)), oy=yy+(i/2)*S(62);
        const std::wstring label=Utf8ToWide(
            g_self->locale()->Format(keys::kSpecialStopOption,std::to_string(i+1)));
        AddLiteralField(L,p,kIdEditSpecialStopOption1+i,kEdit,x,oy,half,S(28),label);
      }
      yy+=((count+1)/2)*S(62);
      AddCtl(L,p,kIdToggleSpecialShowDetails,kToggle,in,yy,full,S(26),
             keys::kSpecialShowDetails); yy+=S(42);
      if(cfg->special_show_details){
        AddField(L,p,kIdEditSpecialStopDetail,kEdit,in,yy,full,S(28),keys::kSpecialStopDetail); yy+=S(62);
      }
    }
    End(top,yy);
  }
  if(font_allowed){
    top=Begin(keys::kDialogFontFace);
    yy=top+S(52);
    const Action font_actions[2]={
      {kIdBtnPickFont,keys::kDialogFontPick,false},
      {kIdBtnResetFont,keys::kDialogFontReset,false}};
    yy+=AddActionRow(L,p,in,yy,full,font_actions,2);
    const std::wstring auto_text=T(keys::kWindowCaptureDelayAuto);
    const std::wstring face=cfg->dialog_custom.font_face.empty()
        ?auto_text:Utf8ToWide(cfg->dialog_custom.font_face);
    const std::wstring size=cfg->dialog_custom.font_size>0
        ?std::to_wstring(cfg->dialog_custom.font_size):auto_text;
    AddLiteral(L,p,in,yy,full,S(20),Utf8ToWide(
        g_self->locale()->Format(keys::kDialogFontSummary,
            WideToUtf8(face),WideToUtf8(size))),12,false,true);
    yy+=S(30);
    End(top,yy);
  }
  top=Begin(keys::kDialogTemplateFormat);
  yy=top+S(52);
  AddCtl(L,p,kIdComboTemplateFormat,kCombo,in,yy,S(220),S(28)); yy+=S(62);
  const Action actions[4]={
    {kIdBtnResetDialogCustom,keys::kDialogButtonReset,false},
    {kIdBtnPreviewDialog,keys::kDialogGenerate,true},
    {kIdBtnDialogExportTpl,keys::kButtonExportTemplate,false},
    {kIdBtnDialogImportTpl,keys::kButtonImportTemplate,false}};
  yy+=AddActionRow(L,p,in,yy,full,actions,4);
  End(top,yy);
  ReserveDialogControls(L,p);
}
void BuildToast(Layout& L) {
  const int p=kPageToast, hidden=kPageHidden, in=S(24), full=L.content_w-in*2;
  const int half=(full-S(16))/2;
  int y=L.body_y;
  if(!g_toast_capable){
    AddCard(L,p,0,y,L.content_w,S(90));
    AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kMsgUnsupportedOs),15,true);
    AddLiteral(L,p,in,y+S(46),full,S(24),T(keys::kLogErrorToastUnavailable),12,false,true);
    y+=S(90)+S(20);
  }
  const int start=y;
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kWindowGroupToast),16,true);
  int yy=y+S(52);
  if(g_toast_capable){
    AddField(L,p,kIdEditToastSource,kEdit,in,yy,full-S(170),S(28),keys::kWindowToastSource);
    AddCtl(L,p,kIdBtnPickApp,kButton,in+full-S(160),yy+S(20),S(160),S(28),keys::kWindowToastPickApp); yy+=S(62);
    // Same installed-app combo as Modern, on every Toast-capable OS.
    AddField(L,p,kIdComboToastAppList,kCombo,in,yy,full,S(28),keys::kToastPageAppList); yy+=S(62);
    AddField(L,p,kIdEditToastAumid,kEdit,in,yy,full,S(28),keys::kWindowToastAumid); yy+=S(62);
    const bool show_attribution=g_self&&g_self->config()->toast.show_attribution;
    AddCtl(L,p,kIdToggleShowAttribution,kToggle,in,yy,full,S(26),
           keys::kToastPageShowAttribution); yy+=S(36);
    AddField(L,show_attribution?p:hidden,kIdEditToastAttribution,kEdit,in,yy,
             full,S(28),keys::kToastPageAttribution);
    if(show_attribution)yy+=S(62);
    AddCtl(L,p,kIdBtnClearRegistrations,kButton,in,yy,S(240),S(30),keys::kToastPageUnregister); yy+=S(44);
  }
  AddField(L,p,kIdEditToastTitle,kEdit,in,yy,full,S(28),keys::kWindowToastTitle); yy+=S(62);
  AddField(L,p,kIdEditToastBody,kEdit,in,yy,full,S(64),keys::kWindowToastBody,1); yy+=S(98);
  if(g_toast_capable){
    AddField(L,p,kIdEditToastButton1,kEdit,in,yy,half,S(28),keys::kWindowToastButton1);
    AddField(L,p,kIdEditToastButton2,kEdit,in+half+S(16),yy,half,S(28),keys::kWindowToastButton2); yy+=S(62);
  }
  AddCard(L,p,0,start,L.content_w,yy-start+S(16));
  y+=yy-start+S(16)+S(20);

  if(g_toast_capable){
  const int appearance=y;
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kToastPageAppearance),16,true);
  yy=y+S(52);
    const bool win8=!g_self->version().IsAtLeast(10,0);
    if(win8){
      AddField(L,p,kIdEditToastImage1,kEdit,in,yy,half-S(90),S(28),keys::kToastPageImage);
      AddCtl(L,p,kIdBtnBrowseToastImage1,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonBrowse);
      AddCtl(L,p,kIdToggleToastShowImage,kToggle,in+half+S(16),yy+S(20),
             S(220),S(26),keys::kToastPageShowImage); yy+=S(62);
    }else{
      AddField(L,p,kIdEditToastImage1,kEdit,in,yy,half-S(90),S(28),keys::kWindowToastImage1);
      AddCtl(L,p,kIdBtnBrowseToastImage1,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonBrowse);
      AddField(L,p,kIdComboKind1,kCombo,in+half+S(16),yy,S(220),S(28),keys::kToastPageImageKind); yy+=S(62);
      AddField(L,p,kIdEditToastImage2,kEdit,in,yy,half-S(90),S(28),keys::kWindowToastImage2);
      AddCtl(L,p,kIdBtnBrowseToastImage2,kButton,in+half-S(84),yy+S(20),S(80),S(28),keys::kButtonBrowse);
      AddField(L,p,kIdComboKind2,kCombo,in+half+S(16),yy,S(220),S(28),keys::kToastPageImageKind); yy+=S(62);
    }
    AddField(L,p,kIdEditToastIcon,kEdit,in,yy,full-S(260),S(28),keys::kWindowToastIcon);
    AddCtl(L,p,kIdBtnBrowseIcon,kButton,in+full-S(250),yy+S(20),S(110),S(28),keys::kButtonPickIcon);
    AddCtl(L,p,kIdBtnUseAppIcon,kButton,in+full-S(132),yy+S(20),S(132),S(28),keys::kWindowToastUseAppIcon); yy+=S(62);
    if(!g_self->version().IsAtLeast(10,0)){
      AddField(L,p,kIdEditToastBgColor,kEdit,in,yy,S(220),S(28),keys::kToastPageBackground);
      AddCtl(L,p,kIdBtnToastBgPick,kButton,in+S(232),yy+S(20),S(120),S(28),keys::kToastPageBackgroundPick);
      AddCtl(L,p,kIdBtnToastBgDefault,kButton,in+S(364),yy+S(20),S(120),S(28),keys::kToastPageBackgroundDefault);
      yy+=S(62);
    }
    const Action actions[4]={
      {kIdBtnToastXml,keys::kWindowToastXmlButton,false},
      {kIdBtnPreviewToast,keys::kWindowToastGenerateButton,true},
      {kIdBtnToastExportTpl,keys::kButtonExportTemplate,false},
      {kIdBtnToastImportTpl,keys::kButtonImportTemplate,false}};
    yy+=AddActionRow(L,p,in,yy,full,actions,4);
    AddCard(L,p,0,appearance,L.content_w,yy-appearance+S(16));
  }
}
void BuildBalloon(Layout& L) {
  const int p=kPageBalloon, hidden=kPageHidden, in=S(24), full=L.content_w-in*2;
  const int half=(full-S(16))/2;
  int y=L.body_y;
  const bool custom_icon=g_self->config()->balloon_icon_kind=="custom";
  const int icon_page=custom_icon?p:hidden;
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kBalloonPageTitle),16,true);
  int yy=y+S(52);
  AddField(L,p,kIdEditBalloonSource,kEdit,in,yy,full-S(90),S(28),keys::kBalloonPageSource);
  AddCtl(L,p,kIdBtnBrowseBalloonSource,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonPickIcon); yy+=S(62);
  AddFieldPair(L,p,kIdComboBalloonDuration,kCombo,kIdComboBalloonIconKind,kCombo,
               in,yy,half,keys::kBalloonPageDuration,keys::kBalloonPageIconKind); yy+=S(62);
  if(custom_icon){
    AddField(L,icon_page,kIdEditBalloonIcon,kEdit,in,yy,full-S(90),S(28),keys::kBalloonPageIcon);
    AddCtl(L,icon_page,kIdBtnBrowseBalloonIcon,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonPickIcon); yy+=S(62);
  }
  AddField(L,p,kIdEditBalloonTitle,kEdit,in,yy,full,S(28),keys::kBalloonPageContentTitle); yy+=S(62);
  AddField(L,p,kIdEditBalloonText,kEdit,in,yy,full,S(28),keys::kBalloonPageContentText); yy+=S(62);
  const Action actions[3]={
    {kIdBtnPreviewBalloon,keys::kBalloonPageGenerate,true},
    {kIdBtnBalloonExportTpl,keys::kButtonExportTemplate,false},
    {kIdBtnBalloonImportTpl,keys::kButtonImportTemplate,false}};
  yy+=AddActionRow(L,p,in,yy,full,actions,3);
  AddCard(L,p,0,y,L.content_w,yy-y+S(16));
}
void BuildUac(Layout& L) {
  const int p=kPageUac, in=S(24), full=L.content_w-in*2;
  const int y0=L.body_y;
  const bool need_admin=UacNeedsElevation();
  const int hint_h=need_admin?S(70):0;
  int y=y0+hint_h;
  AddCard(L,p,0,y0,L.content_w,S(574)+hint_h);
  if(need_admin){
    /*
     Hint text is a single compact line: keep it close to the action button
     instead of leaving the tall blank strip a S(40) literal box produced.
    */
    AddLiteral(L,p,in,y0+S(12),full,S(24),T(keys::kUacPageAdminHint),
               12,false,true,DT_LEFT|DT_TOP|DT_WORDBREAK);
    AddCtl(L,p,kIdBtnUacRestartAdmin,kButton,in,y0+S(38),
           S(220),S(30),keys::kWindowRestartElevated);
  }
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kUacTitle),16,true);
  int yy=y+S(52);
  AddField(L,p,kIdEditUacName,kEdit,in,yy,full,S(28),keys::kUacPageDisplayName); yy+=S(62);
  AddField(L,p,kIdEditUacPublisher,kEdit,in,yy,full,S(28),keys::kUacPagePublisher); yy+=S(62);
  AddField(L,p,kIdComboUacSign,kCombo,in,yy,S(220),S(28),keys::kUacPageSign);
  /*
   AddField puts its control at yy+S(20)..yy+S(48); leave a small breathing
   gap before the hint and only a short one before the next labelled field.
  */
  AddLiteral(L,p,in,yy+S(56),full,S(36),T(keys::kUacPageHint),12,false,true,
             DT_LEFT|DT_TOP|DT_WORDBREAK);
  yy+=S(102);
  AddField(L,p,kIdEditUacFileName,kEdit,in,yy,full,S(28),keys::kUacPageFileName); yy+=S(62);
  AddField(L,p,kIdEditUacParameters,kEdit,in,yy,full,S(28),keys::kUacPageParameters); yy+=S(62);
  AddField(L,p,kIdEditUacOutputDir,kEdit,in,yy,full-S(90),S(28),keys::kUacPageOutputDir);
  AddCtl(L,p,kIdBtnBrowseUacOutputDir,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonBrowse); yy+=S(62);
  AddField(L,p,kIdEditUacIcon,kEdit,in,yy,full-S(90),S(28),keys::kUacPageIcon);
  AddCtl(L,p,kIdBtnBrowseUacIcon,kButton,in+full-S(80),yy+S(20),S(80),S(28),keys::kButtonPickIcon); yy+=S(62);
  AddCtl(L,p,kIdBtnGenerateUac,kButton,in,yy,S(200),S(34),keys::kUacPageGenerate,true);
}
void BuildSettings(Layout& L) {
  const int p=kPageSettings, in=S(24), full=L.content_w-in*2;
  const int half=(full-S(16))/2;
  int y=L.body_y;
  /* Elevation restart belongs to the UAC page only; keep the general card
     identical on every line and OS so panel order never differs. */
  const int general_h=S(180);
  AddCard(L,p,0,y,L.content_w,general_h);
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsGroupGeneral),16,true);
  int yy=y+S(52);
  AddField(L,p,kIdComboLanguage,kCombo,in,yy,half,S(28),keys::kSettingsLanguage);
  AddField(L,p,kIdComboCloseAction,kCombo,in+half+S(16),yy,half,S(28),
           keys::kSettingsCloseAction);
  AddLabel(L,p,in,y+S(106),S(220),S(20),keys::kWindowLanguageTranslator,12,
           false,true,DT_LEFT|DT_VCENTER|DT_SINGLELINE,true);
  AddCtl(L,p,kIdToggleConfirmExit,kToggle,in,y+S(132),
         full,S(26),keys::kSettingsConfirmExit);
  y+=general_h+S(20);
  const bool custom_names=g_self&&g_self->config()->custom_file_name;
  int fy=y+S(52);
  AddField(L,p,kIdEditOutputDir,kEdit,in,fy,full-S(90),S(28),keys::kSettingsOutputDir);
  AddCtl(L,p,kIdBtnBrowseOutputDir,kButton,in+full-S(80),fy+S(20),S(80),S(28),keys::kButtonBrowse);
  fy+=S(62);
  AddCtl(L,p,kIdToggleSort,kToggle,in,fy,full,S(26),keys::kSettingsSort);
  fy+=S(36);
  AddCtl(L,p,kIdToggleCustomFileName,kToggle,in,fy,full,S(26),keys::kSettingsCustomFileName);
  fy+=S(36);
  if(custom_names){
    AddField(L,p,kIdEditFileNamePattern,kEdit,in,fy,half,S(28),keys::kSettingsFileNamePattern);
    AddField(L,p,kIdEditDesktopNamePattern,kEdit,in+half+S(16),fy,half,S(28),keys::kSettingsDesktopNamePattern);
    fy+=S(62);
    if(g_name_hint_target==kIdEditFileNamePattern||
       g_name_hint_target==kIdEditDesktopNamePattern)
      fy+=NameHintBoxHeight(g_name_hint_target)+S(6);
    const int third=(full-S(32))/3;
    AddField(L,p,kIdEditFileNameTimeFormat,kEdit,in,fy,third,S(28),keys::kSettingsFileNameTimeFormat);
    AddField(L,p,kIdEditFileNameFocused,kEdit,in+third+S(16),fy,third,S(28),keys::kSettingsFileNameFocused);
    AddField(L,p,kIdEditFileNameUnfocused,kEdit,in+2*(third+S(16)),fy,third,S(28),keys::kSettingsFileNameUnfocused);
    fy+=S(62);
  }
  const Action file_actions[2]={
    {kIdBtnOpenFolder,keys::kWindowOpenFolder,false},
    {kIdBtnSave,keys::kButtonSave,true}};
  fy+=AddActionRow(L,p,in,fy,full,file_actions,2)+S(6);
  const int files_h=fy-y+S(16);
  AddCard(L,p,0,y,L.content_w,files_h);
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsGroupFiles),16,true);
  y+=files_h+S(20);
  AddCard(L,p,0,y,L.content_w,S(220));
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsGroupHotkey),16,true);
  yy=y+S(52);
  AddCtl(L,p,kIdToggleHotkey,kToggle,in,yy,full,S(26),keys::kWindowHotkeyEnable); yy+=S(36);
  AddCtl(L,p,kIdToggleCtrl,kToggle,in,yy,S(100),S(26),keys::kButtonApply,false,100);
  AddCtl(L,p,kIdToggleAlt,kToggle,in+S(110),yy,S(100),S(26),keys::kButtonApply,false,101);
  AddCtl(L,p,kIdToggleShift,kToggle,in+S(220),yy,S(100),S(26),keys::kButtonApply,false,102);
  AddCtl(L,p,kIdToggleWin,kToggle,in+S(330),yy,S(100),S(26),keys::kButtonApply,false,103);
  yy+=S(40);
  AddField(L,p,kIdComboHotkeyKey,kCombo,in,yy,S(220),S(28),keys::kHotkeyKey);
  y+=S(220)+S(20);
  const int shot_h=S(170);
  AddCard(L,p,0,y,L.content_w,shot_h);
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsShotOptions),16,true);
  yy=y+S(52);
  const int tg[5]={kIdToggleShotActive,kIdToggleShotInactive,kIdToggleShotMask,
                   kIdToggleShotCursor,kIdToggleShotClipboard};
  const char* tk[5]={keys::kShotOutputActive,keys::kShotOutputInactive,
                     keys::kShotOutputMask,keys::kShotCursor,keys::kShotClipboard};
  for(int i=0;i<5;++i)
    AddCtl(L,p,tg[i],kToggle,in+(i%2)*(half+S(16)),yy+(i/2)*S(34),half,S(26),tk[i]);
  y+=shot_h+S(20);
  const Action log_actions[2]={
    {kIdBtnExportLog,keys::kButtonExportLog,false},
    {kIdBtnClearLog,keys::kSettingsLogClear,false}};
  const int log_actions_h=AddActionRow(L,p,in,y+S(214),full,log_actions,2);
  const int log_h=S(214)+log_actions_h+S(12);
  AddCard(L,p,0,y,L.content_w,log_h);
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsLogHeader),16,true);
  AddCtl(L,p,kIdToggleShowLog,kToggle,in,y+S(50),full,S(26),keys::kSettingsShowLog);
  AddCtl(L,p,kIdEditLog,kLog,in,y+S(86),full,S(120));
  y+=log_h+S(20);
  AddLiteral(L,p,in,y+S(16),full,S(24),T(keys::kSettingsAdvancedGroup),16,true);
  const Action adv_actions[2]={
    {kIdBtnPrepareLocale,keys::kSettingsAdvancedPrepareLocale,false},
    {kIdBtnResetSettings,keys::kSettingsAdvancedReset,false}};
  const int adv_actions_h=AddActionRow(L,p,in,y+S(52),full,adv_actions,2);
  const int dir_y=y+S(52)+adv_actions_h+S(8);
  AddField(L,p,kIdComboLayoutDirection,kCombo,in,dir_y,full,S(28),
           keys::kSettingsLayoutDirection);
  AddLabel(L,p,in,dir_y+S(56),full,S(20),keys::kSettingsLayoutHint,12,
           false,true);
  AddCard(L,p,0,y,L.content_w,S(52)+adv_actions_h+S(96));
}
/*
 Credit rows on the about page follow the content width just like the card
 columns: >= 2 per row on compact windows, up to 4 on wide ones. Keep a column
 wide enough for an avatar, a name and the link row.
*/
int AboutCreditColumns(int content_w) {
  const int gap = S(24);
  const int min_w = S(230);
  int n = (content_w - S(80) + gap) / (min_w + gap);
  if (n < 2) n = 2;
  if (n > 4) n = 4;
  return n;
}
int AboutContentHeight(int content_w) {
  int h=S(240)+S(24);
  const int columns=AboutCreditColumns(content_w);
  const std::vector<CreditEntry>* lists[4]={&g_authors,&g_trailblazers,
                                            &g_thanks,&g_contributors};
    for(int gi=0;gi<4;++gi){
      const std::vector<CreditEntry>& list=*lists[gi];
      if(list.empty())continue;
      h+=S(32);
      const int rows=(static_cast<int>(list.size())+columns-1)/columns;
      for(int r=0;r<rows;++r)h+=S(80);
      h+=S(12);
    }
  return h;
}
void BuildAbout(Layout& L) {
  const int need=AboutContentHeight(L.content_w);
  const int h=L.content_h>need?L.content_h:need;
  AddCard(L,kPageAbout,0,L.body_y,L.content_w,h);
}
void BuildLayout(int cw,int ch) {
  Layout& L=g_layout;
  if(g_hwnd){
    RECT client; ZeroMemory(&client,sizeof(client));
    if(::GetClientRect(g_hwnd,&client)&&client.right>0&&client.bottom>0){
      cw=client.right; ch=client.bottom;
    }
  }
  L.cw=cw; L.ch=ch;
  L.cards.clear(); L.labels.clear(); L.controls.clear();
  L.glyphs.clear(); L.nav.clear();
  const int nav_w=NavWidth(cw), status_area=StatusArea();
  L.content_x=nav_w+S(kPad); L.content_y=S(24);
  const int orig_content_x=L.content_x;
  const int full_w=cw-L.content_x-S(kPad)-
      (g_native_controls?::GetSystemMetrics(SM_CXVSCROLL):0);
  const int gap=S(16);
  int cols=1, build_w=full_w<S(420)?S(420):full_w;
  if(g_page!=kPageAbout){
    for(int n=3;n>=2;--n){
      const int w=(full_w-(n-1)*gap)/n;
      if(w>=S(560)){cols=n;build_w=w;break;}
    }
  }
  L.content_w=build_w;
  L.content_h=ch-L.content_y-status_area;
  if(L.content_h<S(200)) L.content_h=S(200);
  L.body_y=(g_page==kPageAbout)?0:S(72);
  struct D { int p; const char* k; int g; };
  std::vector<D> defs;
  defs.push_back(D{kPageHome,keys::kWindowNavHome,kIconHome});
  defs.push_back(D{kPageDialog,keys::kWindowNavDialog,kIconDialog});
  if(g_toast_capable)
    defs.push_back(D{kPageToast,keys::kWindowNavToast,kIconToast});
  // Balloon notifications need the Win2000 shell; never offer them on Win95-ME/NT4.
  if(!g_reliveex_line)
    defs.push_back(D{kPageBalloon,keys::kBalloonPageTitle,kIconBalloon});
  defs.push_back(D{kPageCapture,keys::kWindowNavCapture,kIconCapture});
  if(!g_classic)
    defs.push_back(D{kPageUac,keys::kWindowNavUac,kIconShield});
  defs.push_back(D{kPageSettings,keys::kWindowNavSettings,kIconSettings});
  defs.push_back(D{kPageAbout,keys::kWindowNavAbout,kIconAbout});
  defs.push_back(D{kPageHidden,keys::kTrayExit,kIconExit});
  const int n=static_cast<int>(defs.size()), footers=3, ih=S(44), sp=S(4);
  for(int i=0;i<n;++i){
    const bool footer=i>=n-footers;
    const int y=footer?ch-status_area-(n-i)*(ih+sp):S(92)+i*(ih+sp);
    NavSpec nv; nv.r.left=S(12); nv.r.top=y; nv.r.right=nav_w-S(12); nv.r.bottom=y+ih;
    nv.page=defs[i].p; nv.key=defs[i].k; nv.glyph=defs[i].g;
    L.nav.push_back(nv);
  }
  BuildHome(L); BuildCapture(L); BuildDialog(L);
  BuildToast(L); BuildBalloon(L); BuildUac(L); BuildSettings(L); BuildAbout(L);
  const int in=S(24);
  for(std::size_t i=0;i<L.controls.size();++i){
    Control& c=L.controls[i];
    if(c.kind!=kButton||!c.key||c.page==kPageHidden)continue;
    const int need=ButtonMinWidth(c.key);
    if(need<=c.w)continue;
    const int limit=L.content_w-in-c.x;
    const int w=need<limit?need:limit;
    if(w<=c.w)continue;
    bool clash=false;
    for(std::size_t j=0;j<L.controls.size()&&!clash;++j){
      const Control& o=L.controls[j];
      if(j==i||o.page!=c.page)continue;
      if(o.y<c.y+c.h&&o.y+o.h>c.y&&o.x>=c.x+c.w&&o.x<c.x+w)clash=true;
    }
    if(!clash)c.w=w;
  }
  int max_h=0;
  for(std::size_t i=0;i<L.cards.size();++i)
    if(L.cards[i].page==g_page&&L.cards[i].y+L.cards[i].h>max_h)
      max_h=L.cards[i].y+L.cards[i].h;
  for(std::size_t i=0;i<L.controls.size();++i)
    if(L.controls[i].page==g_page&&L.controls[i].y+L.controls[i].h>max_h)
      max_h=L.controls[i].y+L.controls[i].h;
  for(std::size_t i=0;i<L.labels.size();++i)
    if(L.labels[i].page==g_page&&L.labels[i].y+L.labels[i].h>max_h)
      max_h=L.labels[i].y+L.labels[i].h;
  L.virtual_h=max_h+S(24);
  if(g_page==kPageAbout&&L.virtual_h<L.content_h)L.virtual_h=L.content_h;
  MirrorLayout(L);
  if(cols>1){
    L.content_x=g_rtl?cw-orig_content_x-full_w:orig_content_x;
    ReflowColumns(L,full_w,build_w,cols,gap);
  }
}

HWND Ctl(int id){std::map<int,HWND>::const_iterator it=g_controls.find(id);return it==g_controls.end()?0:it->second;}
std::string TextOf(int id){HWND h=Ctl(id);if(!h)return std::string();wchar_t b[1024];int n=::GetWindowTextW(h,b,1024);return n<=0?std::string():WideToUtf8(std::wstring(b,n));}
void SetTextOf(int id,const std::wstring& s){HWND h=Ctl(id);if(h)::SetWindowTextW(h,s.c_str());}
// Native controls need SetWindowTextW for their captions, or XP/2000 buttons and check boxes are blank.
void ApplyControlLabels(){
  if(!g_native_controls)return;
  for(std::size_t i=0;i<g_layout.controls.size();++i){
    const Control& c=g_layout.controls[i];
    if(!c.key||(c.kind!=kButton&&c.kind!=kToggle))continue;
    HWND h=Ctl(c.id); if(!h)continue;
    if(c.kind==kToggle&&c.flags>=100){
      /*
       Match the config/log hotkey notation (ALT+PRINTSCREEN): modifier
       captions use the same upper case as the key list and the status log.
      */
      const wchar_t* mod=c.flags==100?L"CTRL":(c.flags==101?L"ALT":
                          (c.flags==102?L"SHIFT":L"WIN"));
      ::SetWindowTextW(h,mod);
    } else ::SetWindowTextW(h,W(T(c.key)));
  }
}
std::map<int,std::vector<int> > g_combo_order;
bool ComboSortable(int id){
  static const int excluded[]={
    kIdComboLanguage,kIdComboTarget,kIdComboMethod,kIdComboCloseAction,
    kIdComboDialogMode,kIdComboHotkeyKey,
    kIdComboBalloonIconKind,kIdComboTitleIconKind,
    kIdComboBodyIconKind,kIdComboTitleIconIndex,kIdComboBodyIconIndex,
    kIdComboBalloonIconIndex,kIdComboBalloonSourceIndex,
    kIdComboSpecialStopIconIndex,kIdComboSpecialStopTitleIconIndex,
    kIdComboSpecialStopCount,kIdComboBalloonDuration};
  for(std::size_t i=0;i<sizeof(excluded)/sizeof(excluded[0]);++i)
    if(id==excluded[i])return false;
  return true;
}
void SortCombo(int id){
  g_combo_order.erase(id);
  HWND h=Ctl(id); if(!h)return;
  const int n=static_cast<int>(::SendMessageW(h,CB_GETCOUNT,0,0));
  if(n<2)return;
  std::vector<std::wstring> labels(n);
  bool numeric=true;
  for(int i=0;i<n;++i){
    const LRESULT len=::SendMessageW(h,CB_GETLBTEXTLEN,i,0);
    std::wstring s(static_cast<std::size_t>(len)+1,L'\0');
    ::SendMessageW(h,CB_GETLBTEXT,i,reinterpret_cast<LPARAM>(&s[0]));
    const std::wstring::size_type nul=s.find(L'\0');
    s.resize(nul==std::wstring::npos?s.size()-1:nul);
    for(std::size_t k=0;k<s.size();++k)if(!iswdigit(s[k]))numeric=false;
    labels[static_cast<std::size_t>(i)]=s;
  }
  std::vector<int> pinned,rest;
  for(int i=0;i<n;++i){
    if(IsDynamicComboLabel(labels[i]))pinned.push_back(i);
    else rest.push_back(i);
  }
  if(!numeric&&ComboSortable(id))
    std::stable_sort(rest.begin(),rest.end(),
        [&labels](int a,int b){return LocaleCompare(labels[a],labels[b])<0;});
  std::vector<int> order=pinned;
  order.insert(order.end(),rest.begin(),rest.end());
  if(id==kIdComboSpecialBsodColor){
    const int custom=SpecialBsodColorCount();
    std::vector<int>::iterator it=std::find(order.begin(),order.end(),custom);
    if(it!=order.end()){order.erase(it);order.insert(order.begin(),custom);}
  }
  bool identity=true;
  for(int i=0;i<n;++i)if(order[i]!=i)identity=false;
  if(identity)return;
  ::SendMessageW(h,CB_RESETCONTENT,0,0);
  for(std::size_t i=0;i<order.size();++i)AddItem(id,labels[order[i]]);
  g_combo_order[id]=order;
}
int SelOf(int id){
  HWND h=Ctl(id);if(!h)return -1;
  int d=static_cast<int>(::SendMessageW(h,CB_GETCURSEL,0,0));
  if(d<0)return -1;
  std::map<int,std::vector<int> >::const_iterator it=g_combo_order.find(id);
  if(it!=g_combo_order.end()&&d<static_cast<int>(it->second.size()))
    d=it->second[static_cast<std::size_t>(d)];
  return d;
}
void SetSel(int id,int i){
  HWND h=Ctl(id);if(!h)return;
  int d=i;
  std::map<int,std::vector<int> >::const_iterator it=g_combo_order.find(id);
  if(it!=g_combo_order.end()){
    for(std::size_t k=0;k<it->second.size();++k)
      if(it->second[k]==i){d=static_cast<int>(k);break;}
  }
  ::SendMessageW(h,CB_SETCURSEL,static_cast<WPARAM>(d),0);
}
void Reset(int id){HWND h=Ctl(id);if(h)::SendMessageW(h,CB_RESETCONTENT,0,0);}
void AddItem(int id,const std::wstring& s){HWND h=Ctl(id);if(h)::SendMessageW(h,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));}
bool OwnerDrawnToggle(int id){
  if(!g_native_controls)return false;
  HWND h=Ctl(id); if(!h)return false;
  return (static_cast<unsigned long>(::GetWindowLongW(h,GWL_STYLE))&0xF)==
         static_cast<unsigned long>(BS_OWNERDRAW);
}
bool Checked(int id){
  if(g_native_controls&&!OwnerDrawnToggle(id)){HWND h=Ctl(id);
    if(h)return ::SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;}
  std::map<int,bool>::const_iterator it=g_toggles.find(id);
  return it!=g_toggles.end()&&it->second;
}
void SetChecked(int id,bool v){
  g_toggles[id]=v;
  if(g_native_controls){HWND h=Ctl(id);
    if(h)::SendMessageW(h,BM_SETCHECK,v?BST_CHECKED:BST_UNCHECKED,0);}
}
int IndexOf(const std::vector<std::string>& v,const std::string& s){
  for(std::size_t i=0;i<v.size();++i)if(v[i]==s)return static_cast<int>(i);return 0;}
const char* const kIconKinds[6]={"none","info","warning","error","question","custom"};
const char* const kButtonKinds[4]={"ok","okcancel","yesno","retrycancel"};
const char* IconKey(const char* k){
  std::string s(k);
  if(s=="warning")return keys::kWindowDialogIconWarning;
  if(s=="error")return keys::kWindowDialogIconError;
  if(s=="question")return keys::kWindowDialogIconQuestion;
  if(s=="custom")return keys::kWindowDialogIconCustom;
  if(s=="none")return keys::kWindowDialogIconNone;
  return keys::kWindowDialogIconInfo;}
const char* ButtonKey(const char* k){
  std::string s(k);
  if(s=="okcancel")return keys::kWindowDialogButtonsOkCancel;
  if(s=="yesno")return keys::kWindowDialogButtonsYesNo;
  if(s=="retrycancel")return keys::kWindowDialogButtonsRetryCancel;
  return keys::kWindowDialogButtonsOk;}
const char* ImageKindKey(const std::string& k){
  if(k=="inline")return keys::kWindowToastKindInline;
  if(k=="hero")return keys::kWindowToastKindHero;
  if(k=="logo_circle")return keys::kWindowToastKindCircle;
  if(k=="logo_square")return keys::kWindowToastKindSquare;
  return keys::kWindowToastKindNone;}

void LanguageCodes(){
  g_locale_root=ResolveAppPaths(0).locale_root;
  g_language_codes.clear(); g_language_codes.push_back("");
  std::vector<std::string> codes=AvailableLocaleCodes(g_locale_root);
  for(std::size_t i=0;i<codes.size();++i){
    if(codes[i].empty())continue;
    bool dup=false;
    for(std::size_t j=1;j<g_language_codes.size();++j)
      if(g_language_codes[j]==codes[i])dup=true;
    if(!dup)g_language_codes.push_back(codes[i]);
  }
  if(g_language_codes.size()==1){
    g_language_codes.push_back("zh-TW");
    g_language_codes.push_back("zh-CN");
    g_language_codes.push_back("en-US");
  }
}
std::wstring LanguageLabel(const std::string& c){
  if(c.empty())return T(keys::kSettingsFollowSystem);
  return Utf8ToWide(LocaleDisplayName(c,g_locale_root));
}
void ShowSystemFontPicker(){
  if(!g_self)return;
  AppConfig* c=g_self->config();
  LOGFONTW lf; ZeroMemory(&lf,sizeof(lf)); lf.lfCharSet=DEFAULT_CHARSET;
  if(!c->dialog_custom.font_face.empty()){
    const std::wstring face=Utf8ToWide(c->dialog_custom.font_face);
    for(std::size_t i=0;i<face.size()&&i<LF_FACESIZE-1;++i)
      lf.lfFaceName[i]=face[i];
  }
  if(c->dialog_custom.font_size>0)
    lf.lfHeight=-::MulDiv(c->dialog_custom.font_size,96,72);
  CHOOSEFONTW cf; ZeroMemory(&cf,sizeof(cf));
  cf.lStructSize=sizeof(cf); cf.hwndOwner=g_hwnd; cf.lpLogFont=&lf;
  cf.Flags=CF_SCREENFONTS|CF_INITTOLOGFONTSTRUCT|CF_FORCEFONTEXIST;
  if(!::ChooseFontW(&cf))return;
  c->dialog_custom.font_face=WideToUtf8(std::wstring(lf.lfFaceName));
  c->dialog_custom.font_size=cf.iPointSize>0?cf.iPointSize/10:0;
  std::string err;
  SaveConfig(g_self->config_path(),*c,&err);
  g_self->sink()->OnConfigEdited();
  RebuildCurrent();
}
void ResetSystemFont(){
  if(!g_self)return;
  AppConfig* c=g_self->config();
  c->dialog_custom.font_face.clear();
  c->dialog_custom.font_size=0;
  std::string err;
  SaveConfig(g_self->config_path(),*c,&err);
  g_self->sink()->OnConfigEdited();
  SyncControls(); RebuildCurrent();
}

std::wstring RegTextValue(HKEY key,const wchar_t* name){
  DWORD type=0,size=0;
  if(::RegQueryValueExW(key,name,0,&type,0,&size)!=ERROR_SUCCESS||
     (type!=REG_SZ&&type!=REG_EXPAND_SZ)||size<sizeof(wchar_t))return std::wstring();
  std::wstring data(size/sizeof(wchar_t)+1,L'\0');
  if(::RegQueryValueExW(key,name,0,&type,
      reinterpret_cast<LPBYTE>(&data[0]),&size)!=ERROR_SUCCESS)return std::wstring();
  std::size_t n=0; while(n<data.size()&&data[n]!=L'\0')++n;
  data.resize(n); return data;
}
std::wstring AppIconPath(std::wstring text){
  while(!text.empty()&&(text[0]==L'"'||text[0]==L' '))text.erase(text.begin());
  const std::size_t quote=text.find(L'"');
  if(quote!=std::wstring::npos)text.resize(quote);
  const std::size_t comma=text.rfind(L',');
  if(comma!=std::wstring::npos&&comma+1<text.size()){
    bool numeric=true;
    for(std::size_t i=comma+1;i<text.size();++i)
      if(!std::iswdigit(text[i]))numeric=false;
    if(numeric)text.resize(comma);
  }
  while(!text.empty()&&text[text.size()-1]==L' ')text.erase(text.size()-1);
  return ::GetFileAttributesW(text.c_str())==INVALID_FILE_ATTRIBUTES
      ?std::wstring():text;
}
struct AppEntry{std::wstring name;std::wstring icon;std::wstring aumid;};

/* Package APIs are Win8+; resolve them at runtime so the Win2000/Relive
   build keeps its old import table. */
struct PackageInfoReference{void* reserved;};
typedef LONG(WINAPI* FnOpenPackageInfo)(const wchar_t*,unsigned int,
                                       PackageInfoReference**);
typedef LONG(WINAPI* FnClosePackageInfo)(PackageInfoReference*);
typedef LONG(WINAPI* FnPackageApplicationIds)(PackageInfoReference*,
                                             unsigned int*,unsigned char*,
                                             unsigned int*);

std::string ReadSmallFile(const std::wstring& path,std::size_t limit){
  HANDLE f=::CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,0,
                          OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,0);
  if(f==INVALID_HANDLE_VALUE)return std::string();
  std::vector<char> data(limit+1,0);
  DWORD read=0;
  ::ReadFile(f,&data[0],static_cast<DWORD>(limit),&read,0);
  ::CloseHandle(f);
  return std::string(data.data(),read);
}

std::wstring ManifestTag(const std::string& xml,const char* tag){
  const std::string open=std::string("<")+tag+">";
  const std::string close=std::string("</")+tag+">";
  const std::size_t a=xml.find(open);
  if(a==std::string::npos)return std::wstring();
  const std::size_t b=xml.find(close,a+open.size());
  if(b==std::string::npos)return std::wstring();
  const std::string value=xml.substr(a+open.size(),b-a-open.size());
  std::wstring wide=Utf8ToWide(value);
  for(std::size_t i=0;i<wide.size();++i)if(wide[i]==L'/')wide[i]=L'\\';
  while(!wide.empty()&&wide[0]==L'\\')wide.erase(wide.begin());
  return wide;
}

// MSIX logos are logical URIs; Windows may ship only a qualified variant.
std::wstring ResolvePackagedLogo(const std::wstring& root){
  const std::string xml=ReadSmallFile(root+L"\\AppxManifest.xml",131072);
  const std::wstring relative=ManifestTag(xml,"Logo");
  if(relative.empty())return std::wstring();
  const std::wstring path=root+(root.back()==L'\\'?L"":L"\\")+relative;
  if(::GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return path;
  const std::size_t dot=path.rfind(L'.');
  if(dot==std::wstring::npos)return std::wstring();
  static const wchar_t* const qualifiers[]={
    L".scale-200",L".scale-100",L".scale-150",L".targetsize-256",
    L".targetsize-48",L".scale-400"};
  for(std::size_t i=0;i<sizeof(qualifiers)/sizeof(qualifiers[0]);++i){
    const std::wstring candidate=path.substr(0,dot)+qualifiers[i]+
                                 path.substr(dot);
    if(::GetFileAttributesW(candidate.c_str())!=INVALID_FILE_ATTRIBUTES)
      return candidate;
  }
  return std::wstring();
}

std::wstring PackageFamilyName(const std::wstring& full){
  const std::size_t first=full.find(L'_'),last=full.rfind(L'_');
  if(first==std::wstring::npos||last==std::wstring::npos||last<=first)
    return std::wstring();
  return full.substr(0,first)+L"_"+full.substr(last+1);
}

std::wstring FirstPackagedAumid(const wchar_t* full){
  HMODULE kernel=::GetModuleHandleW(L"kernel32.dll");
  if(!kernel)return std::wstring();
  FnOpenPackageInfo open=reinterpret_cast<FnOpenPackageInfo>(
      ::GetProcAddress(kernel,"OpenPackageInfoByFullName"));
  FnClosePackageInfo close=reinterpret_cast<FnClosePackageInfo>(
      ::GetProcAddress(kernel,"ClosePackageInfo"));
  FnPackageApplicationIds ids=reinterpret_cast<FnPackageApplicationIds>(
      ::GetProcAddress(kernel,"GetPackageApplicationIds"));
  PackageInfoReference* ref=0;
  if(!open||!ids||open(full,0,&ref)!=0||!ref)return std::wstring();
  unsigned int length=0,count=0;
  LONG result=ids(ref,&length,0,&count);
  std::wstring first;
  if((result==122||result==0)&&length>0&&count>0){
    std::vector<unsigned char> buffer(length+8,0);
    unsigned int used=length,written=0;
    if(ids(ref,&used,&buffer[0],&written)==0&&written>0){
      /* The buffer starts with one pointer-sized slot per id, then the
         null-terminated ids themselves. */
      const std::size_t offset=static_cast<std::size_t>(written)*
                               sizeof(void*);
      if(offset<buffer.size()){
        const wchar_t* p=reinterpret_cast<const wchar_t*>(&buffer[offset]);
        const wchar_t* end=reinterpret_cast<const wchar_t*>(
            &buffer[0]+buffer.size()-sizeof(wchar_t));
        if(p<end&&*p){
          std::size_t n=0;
          while(p+n<end&&p[n]!=L'\0')++n;
          if(p+n<end)first.assign(p,n);
        }
      }
    }
  }
  if(close)close(ref);
  if(!first.empty())return first;
  const std::wstring family=PackageFamilyName(full);
  return family.empty()?std::wstring():family+L"!App";
}

std::vector<AppEntry> EnumeratePackagedApps(){
  std::vector<AppEntry> list;
  if(!g_self||!g_self->version().IsAtLeast(6,2))return list;
  HMODULE kernel=::GetModuleHandleW(L"kernel32.dll");
  if(!kernel||!::GetProcAddress(kernel,"GetPackageApplicationIds"))return list;
  HKEY parent=0;
  const wchar_t* repo=L"Software\\Classes\\Local Settings\\Software\\"
      L"Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages";
  if(::RegOpenKeyExW(HKEY_CURRENT_USER,repo,0,KEY_READ,&parent)!=ERROR_SUCCESS)
    return list;
  wchar_t full[512]={0};
  for(DWORD i=0;;++i){
    DWORD length=512;
    if(::RegEnumKeyExW(parent,i,full,&length,0,0,0,0)!=ERROR_SUCCESS)break;
    HKEY key=0;
    if(::RegOpenKeyExW(parent,full,0,KEY_READ,&key)!=ERROR_SUCCESS)continue;
    HKEY app=0;
    const bool has_app=::RegOpenKeyExW(key,L"App",0,KEY_READ,&app)==ERROR_SUCCESS;
    if(app)::RegCloseKey(app);
    if(has_app){
      AppEntry e;
      e.name=RegTextValue(key,L"DisplayName");
      if(e.name.empty()||e.name.find(L"ms-resource")!=std::wstring::npos){
        const std::wstring package=full;
        e.name=package.substr(0,package.find(L'_'));
      }
      const std::wstring root=RegTextValue(key,L"PackageRootFolder");
      if(!root.empty())e.icon=ResolvePackagedLogo(root);
      e.aumid=FirstPackagedAumid(full);
      if(!e.name.empty())list.push_back(e);
    }
    ::RegCloseKey(key);
  }
  ::RegCloseKey(parent);
  return list;
}

void AppendPackagedApps(std::vector<AppEntry>* list){
  /* The package repository does not change while the window is open; cache it
     so combo refills stay instant, the same way Modern caches InstalledApps. */
  static const std::vector<AppEntry> cached=EnumeratePackagedApps();
  list->insert(list->end(),cached.begin(),cached.end());
}

void LoadInstalledApps(){
  g_app_list_names.clear(); g_app_list_icons.clear(); g_app_list_aumids.clear();
  std::vector<AppEntry> list;
  const struct{HKEY root;const wchar_t* path;}roots[]={
    {HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"},
    {HKEY_LOCAL_MACHINE,L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"},
    {HKEY_CURRENT_USER,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"}};
  for(std::size_t r=0;r<sizeof(roots)/sizeof(roots[0]);++r){
    HKEY parent=0;
    if(::RegOpenKeyExW(roots[r].root,roots[r].path,0,KEY_READ,&parent)!=ERROR_SUCCESS)continue;
    wchar_t name[256]={0};
    for(DWORD i=0;;++i){
      DWORD length=256;
      if(::RegEnumKeyExW(parent,i,name,&length,0,0,0,0)!=ERROR_SUCCESS)break;
      HKEY key=0;
      if(::RegOpenKeyExW(parent,name,0,KEY_READ,&key)!=ERROR_SUCCESS)continue;
      DWORD system=0,size=sizeof(system);
      ::RegQueryValueExW(key,L"SystemComponent",0,0,
                         reinterpret_cast<LPBYTE>(&system),&size);
      const std::wstring display=RegTextValue(key,L"DisplayName");
      const std::wstring parent_name=RegTextValue(key,L"ParentDisplayName");
      const std::wstring release=RegTextValue(key,L"ReleaseType");
      if(!system&&!display.empty()&&parent_name.empty()&&
         release.find(L"Update")==std::wstring::npos){
        AppEntry e; e.name=display;
        e.icon=AppIconPath(RegTextValue(key,L"DisplayIcon"));
        list.push_back(e);
      }
      ::RegCloseKey(key);
    }
    ::RegCloseKey(parent);
  }
  AppendPackagedApps(&list);
  std::stable_sort(list.begin(),list.end(),[](const AppEntry& a,const AppEntry& b){
    return LocaleCompare(a.name,b.name)<0;});
  for(std::size_t i=0;i<list.size();++i){
    if(!g_app_list_names.empty()&&
       LocaleCompare(g_app_list_names.back(),list[i].name)==0){
      if(g_app_list_icons.back().empty()&&!list[i].icon.empty())
        g_app_list_icons.back()=list[i].icon;
      if(g_app_list_aumids.back().empty()&&!list[i].aumid.empty())
        g_app_list_aumids.back()=list[i].aumid;
      continue;
    }
    g_app_list_names.push_back(list[i].name);
    g_app_list_icons.push_back(list[i].icon);
    g_app_list_aumids.push_back(list[i].aumid);
  }
}

/* Match Modern: a packaged app keeps its real FamilyName!App identity, a
   desktop app gets a CrazyErrorAsseter.* id and needs a registration; the
   icon goes to the app icon field only, never to a custom toast image. */
bool ApplyToastAppListChoice(){
  HWND combo=Ctl(kIdComboToastAppList); if(!combo)return false;
  const int sel=static_cast<int>(::SendMessageW(combo,CB_GETCURSEL,0,0));
  const std::size_t index=static_cast<std::size_t>(sel-1);
  if(sel<=0||index>=g_app_list_names.size())return false;
  const std::wstring& name=g_app_list_names[index];
  const std::wstring& icon=g_app_list_icons[index];
  const std::wstring& packaged=index<g_app_list_aumids.size()
      ?g_app_list_aumids[index]:std::wstring();
  SetTextOf(kIdEditToastSource,name);
  std::wstring aumid;
  if(!packaged.empty()){
    aumid=Utf8ToWide(ClampAumid(WideToUtf8(packaged)));
  }else{
    aumid=L"CrazyErrorAsseter.";
    for(std::size_t i=0;i<name.size();++i){
      const wchar_t ch=name[i];
      if(std::iswalnum(ch)||ch==L'_'||ch==L'.'||ch==L'-')aumid+=ch;
      else if(ch<=L' '&&aumid[aumid.size()-1]!=L'_')aumid+=L'_';
    }
    if(aumid==L"CrazyErrorAsseter.")aumid+=L"App";
  }
  SetTextOf(kIdEditToastAumid,aumid);
  AppConfig* c=g_self?g_self->config():0;
  if(c)c->toast.app_path=WideToUtf8(icon);
  if(!icon.empty())SetTextOf(kIdEditToastIcon,icon);
  if(g_icon_placeholder){
    HWND h=Ctl(kIdEditToastIcon);
    if(h)::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
    g_icon_placeholder=false;
  }
  return packaged.empty();
}

void FillCombos(){
  const AppConfig* c=g_self->config();
  Reset(kIdComboTemplateFormat);
  AddItem(kIdComboTemplateFormat,T(keys::kDialogTemplateIni));
  AddItem(kIdComboTemplateFormat,T(keys::kDialogTemplateAhk));
  AddItem(kIdComboTemplateFormat,T(keys::kDialogTemplateVbs));
  Reset(kIdComboLanguage);
  for(std::size_t i=0;i<g_language_codes.size();++i)AddItem(kIdComboLanguage,LanguageLabel(g_language_codes[i]));
  Reset(kIdComboLayoutDirection);
  AddItem(kIdComboLayoutDirection,T(keys::kSettingsLayoutByLanguage));
  AddItem(kIdComboLayoutDirection,T(keys::kSettingsLayoutForceLtr));
  AddItem(kIdComboLayoutDirection,T(keys::kSettingsLayoutForceRtl));
  Reset(kIdComboCloseAction);
  AddItem(kIdComboCloseAction,T(keys::kSettingsCloseActionExit));
  AddItem(kIdComboCloseAction,T(keys::kSettingsCloseActionTray));
  Reset(kIdComboTarget);
  AddItem(kIdComboTarget,T(keys::kCaptureWindow));
  AddItem(kIdComboTarget,T(keys::kCaptureDesktop));
  Reset(kIdComboMethod);
  AddItem(kIdComboMethod,T(keys::kWindowCaptureMethodOverlay));
  AddItem(kIdComboMethod,T(keys::kWindowCaptureMethodFocus));
  Reset(kIdComboDialogMode);
  AddItem(kIdComboDialogMode,T(keys::kWindowDialogModeMagicBox));
  AddItem(kIdComboDialogMode,T(keys::kSpecialMode));
  Reset(kIdComboDialogApi);
  if(SpecialMode()){
    const std::vector<std::string> types=SpecialTypesHere();
    for(std::size_t i=0;i<types.size();++i)
      AddItem(kIdComboDialogApi,T(SpecialTypeLabelKey(types[i])));
  } else {
    const std::vector<std::string> apis=AvailableDialogApis(g_self->version());
    for(std::size_t i=0;i<apis.size();++i)AddItem(kIdComboDialogApi,Utf8ToWide(apis[i]));
  }
  Reset(kIdComboSpecialBsodColor);
  for(int i=0;i<SpecialBsodColorCount();++i)
    AddItem(kIdComboSpecialBsodColor,T(SpecialBsodColorLabelKey(SpecialBsodColorIds()[i])));
  AddItem(kIdComboSpecialBsodColor,T(keys::kWindowDialogIconCustom));
  Reset(kIdComboSpecialStopCount);
  for(int i=1;i<=5;++i)AddItem(kIdComboSpecialStopCount,std::to_wstring(i));
  Reset(kIdComboBalloonIconKind);
  for(int i=0;i<6;++i)AddItem(kIdComboBalloonIconKind,T(IconKey(kIconKinds[i])));
  Reset(kIdComboDialogButtons);
  for(int i=0;i<4;++i)AddItem(kIdComboDialogButtons,T(ButtonKey(kButtonKinds[i])));
  Reset(kIdComboTitleIconKind); Reset(kIdComboBodyIconKind);
  for(int i=0;i<6;++i){
    AddItem(kIdComboTitleIconKind,T(IconKey(kIconKinds[i])));
    AddItem(kIdComboBodyIconKind,T(IconKey(kIconKinds[i])));
  }
  const std::vector<std::string>& kinds=ToastImageKinds();
  Reset(kIdComboKind1); Reset(kIdComboKind2);
  for(std::size_t i=0;i<kinds.size();++i){
    AddItem(kIdComboKind1,T(ImageKindKey(kinds[i])));
    AddItem(kIdComboKind2,T(ImageKindKey(kinds[i])));
  }
  Reset(kIdComboBalloonDuration);
  AddItem(kIdComboBalloonDuration,T(keys::kBalloonPageDurationAuto));
  const int durations[5]={5,10,15,30,60};
  for(int i=0;i<5;++i)AddItem(kIdComboBalloonDuration,std::to_wstring(durations[i]));
  Reset(kIdComboWidth);
  AddItem(kIdComboWidth,T(keys::kDialogWidthWide));
  AddItem(kIdComboWidth,T(keys::kDialogWidthNarrow));
  Reset(kIdComboUacSign);
  AddItem(kIdComboUacSign,T(keys::kUacPageUnsigned));
  AddItem(kIdComboUacSign,T(keys::kUacPageSigned));
  AddItem(kIdComboUacSign,T(keys::kUacPageBlocked));
  g_hotkey_keys.clear();
  const char* const fixed[]={"PRINTSCREEN","ESC","SPACE","TAB","ENTER","BACKSPACE"};
  for(int i=0;i<6;++i)g_hotkey_keys.push_back(fixed[i]);
  for(int i=1;i<=12;++i)g_hotkey_keys.push_back("F"+std::to_string(i));
  for(char ch='A';ch<='Z';++ch)g_hotkey_keys.push_back(std::string(1,ch));
  Reset(kIdComboHotkeyKey);
  for(std::size_t i=0;i<g_hotkey_keys.size();++i)AddItem(kIdComboHotkeyKey,Utf8ToWide(g_hotkey_keys[i]));
  Reset(kIdComboToastAppList);
  AddItem(kIdComboToastAppList,T(keys::kWindowToastKindNone));
  LoadInstalledApps();
  for(std::size_t i=0;i<g_app_list_names.size();++i)
    AddItem(kIdComboToastAppList,g_app_list_names[static_cast<std::size_t>(i)]);
  static const int combos[]={
    kIdComboTarget,kIdComboMethod,kIdComboDialogApi,
    kIdComboDialogButtons,kIdComboTitleIconKind,kIdComboBodyIconKind,
    kIdComboWidth,
    kIdComboKind1,kIdComboKind2,kIdComboLanguage,
    kIdComboHotkeyKey,kIdComboBalloonDuration,
    kIdComboBalloonIconKind,kIdComboDialogMode,kIdComboSpecialBsodColor,
    kIdComboSpecialStopCount,kIdComboTemplateFormat};
  for(std::size_t i=0;i<sizeof(combos)/sizeof(combos[0]);++i)SortCombo(combos[i]);
}
std::string DefaultEditText(int id){
  static const AppConfig d;
  switch(id){
    case kIdEditOutputDir:return d.output_dir;
    case kIdEditFileNamePattern:return d.file_name_pattern;
    case kIdEditDesktopNamePattern:return d.desktop_name_pattern;
    case kIdEditFileNameTimeFormat:return d.file_name_time_format;
    case kIdEditFileNameFocused:return d.file_name_focused;
    case kIdEditFileNameUnfocused:return d.file_name_unfocused;
    case kIdEditSpecialBsodColorValue:return d.special_bsod_custom_color;
    case kIdEditSpecialBsodText:return DefaultBsodText();
    case kIdEditSpecialStopTitleIcon:return DefaultSpecialTitleIcon();
    default:return std::string();
  }
}
bool DefaultFontEditable(int id){
  static const int ids[]={
    kIdEditOutputDir,kIdEditWhite,kIdEditBlack,
    kIdEditFileNamePattern,kIdEditDesktopNamePattern,kIdEditFileNameTimeFormat,
    kIdEditFileNameFocused,kIdEditFileNameUnfocused,
    kIdEditComposeOut,kIdEditToastSource,kIdEditToastAumid,
    kIdEditToastTitle,kIdEditToastBody,kIdEditToastButton1,
    kIdEditToastButton2,kIdEditToastImage1,kIdEditToastImage2,
    kIdEditDialogTitle,kIdEditDialogInstruction,kIdEditDialogContent,
    kIdEditTitleIcon,kIdEditBodyIcon,
    kIdEditBalloonIcon,kIdEditBalloonTitle,kIdEditBalloonText,
    kIdEditBalloonSource,kIdEditSpecialWinverApp,kIdEditSpecialWinverText,
    kIdEditSpecialBsodTitle,kIdEditSpecialBsodText,
    kIdEditSpecialBsodColorValue,kIdEditSpecialStopIcon,
    kIdEditSpecialStopTitleIcon,kIdEditSpecialStopOption1,
    kIdEditSpecialStopOption2,kIdEditSpecialStopOption3,
    kIdEditSpecialStopOption4,kIdEditSpecialStopOption5,
    kIdEditSpecialStopDetail};
  for(std::size_t i=0;i<sizeof(ids)/sizeof(ids[0]);++i)if(ids[i]==id)return true;
  return false;
}
void ApplyDefaultFont(int id){
  HWND h=Ctl(id); if(!h)return;
  const std::wstring cur=Utf8ToWide(TextOf(id));
  const std::wstring def=Utf8ToWide(DefaultEditText(id));
  if(cur==T(keys::kWindowCaptureDelayAuto)||
     cur==T(keys::kWindowToastUseAppIcon))return;
  ::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(cur==def?g_fonts.italic:g_fonts.ui),TRUE);
}
void ApplyDefaultFonts(){
  static const int ids[]={
    kIdEditOutputDir,kIdEditWhite,kIdEditBlack,
    kIdEditFileNamePattern,kIdEditDesktopNamePattern,kIdEditFileNameTimeFormat,
    kIdEditFileNameFocused,kIdEditFileNameUnfocused,
    kIdEditComposeOut,kIdEditToastSource,kIdEditToastAumid,
    kIdEditToastTitle,kIdEditToastBody,kIdEditToastButton1,
    kIdEditToastButton2,kIdEditToastImage1,kIdEditToastImage2,
    kIdEditDialogTitle,kIdEditDialogInstruction,kIdEditDialogContent,
    kIdEditTitleIcon,kIdEditBodyIcon,
    kIdEditBalloonIcon,kIdEditBalloonTitle,kIdEditBalloonText,
    kIdEditBalloonSource,kIdEditSpecialWinverApp,kIdEditSpecialWinverText,
    kIdEditSpecialBsodTitle,kIdEditSpecialBsodText,
    kIdEditSpecialBsodColorValue,kIdEditSpecialStopIcon,
    kIdEditSpecialStopTitleIcon,kIdEditSpecialStopOption1,
    kIdEditSpecialStopOption2,kIdEditSpecialStopOption3,
    kIdEditSpecialStopOption4,kIdEditSpecialStopOption5,
    kIdEditSpecialStopDetail};
  for(std::size_t i=0;i<sizeof(ids)/sizeof(ids[0]);++i)ApplyDefaultFont(ids[i]);
}

bool OpenComboDropped(HWND combo){
  wchar_t cls[32]={0};
  return ::GetClassNameW(combo,cls,32)>0&&::_wcsicmp(cls,L"ComboBox")==0&&
         ::SendMessageW(combo,CB_GETDROPPEDSTATE,0,0)!=0;
}
bool CursorInsideComboList(HWND combo){
  RECT r;
  bool found=false;
  COMBOBOXINFO info; ZeroMemory(&info,sizeof(info)); info.cbSize=sizeof(info);
  if(::SendMessageW(combo,0x0164,0,
                    reinterpret_cast<LPARAM>(&info))&&
     info.hwndList&&::IsWindowVisible(info.hwndList))
    found=::GetWindowRect(info.hwndList,&r)!=0;
  // Win2000/XP have no CB_GETCOMBOBOXINFO; the dropped-control rect is enough.
  if(!found&&OpenComboDropped(combo))
    found=::SendMessageW(combo,0x015B,0,
                         reinterpret_cast<LPARAM>(&r))!=0;
  if(!found)return false;
  POINT pt;
  if(!::GetCursorPos(&pt))return false;
  return pt.x>=r.left&&pt.x<=r.right&&pt.y>=r.top&&pt.y<=r.bottom;
}
bool OpenComboAtCursor(HWND combo){
  return OpenComboDropped(combo)&&CursorInsideComboList(combo);
}
bool ConfirmAppExit(){
  if(!g_self||!g_self->config()||!g_self->config()->confirm_exit)return true;
  return ::MessageBoxW(g_hwnd,W(T(keys::kDialogExitConfirm)),L"Crazy Error Asseter",
      MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
}
bool g_exiting=false;
bool g_end_session=false;
void RequestAppExit(bool confirm){
  if(g_exiting)return;
  if(confirm&&!ConfirmAppExit())return;
  g_exiting=true;
  ::KillTimer(g_hwnd,kNameHintTimer);
  ::KillTimer(g_hwnd,kMarqueeTimer);
  RemoveTrayIcon();
  if(g_hwnd)::DestroyWindow(g_hwnd);
  ::PostQuitMessage(0);
}
void HideMainWindowToTray(){
  if(!g_hwnd||g_exiting)return;
  if(!g_tray_added)AddTrayIcon();
  ::ShowWindow(g_hwnd,SW_HIDE);
}
void CloseStrayDropdown(){
  HWND focus=::GetFocus();
  if(focus&&focus!=g_hwnd&&OpenComboDropped(focus)&&
     !CursorInsideComboList(focus))
    ::SendMessageW(focus,CB_SHOWDROPDOWN,0,0);
}
void RefreshSpecialIconIndices(){ RebuildCurrent(); }
void RefreshBalloonIconIndices(){ RebuildCurrent(); }
int ParseInt(const std::string& s,int fallback){
  char* end=0; long v=std::strtol(s.c_str(),&end,10);
  return end==s.c_str()?fallback:static_cast<int>(v);
}
void SyncControls(){
  const AppConfig& c=*g_self->config();
  SetSel(kIdComboTemplateFormat,g_template_format);
  SetTextOf(kIdEditOutputDir,Utf8ToWide(c.output_dir));
  SetTextOf(kIdEditDelay,Utf8ToWide(std::to_string(c.desktop_icons_delay_ms)));
  g_delay_placeholder=false;
  SetSel(kIdComboTarget,c.capture_target=="desktop_icons"?1:0);
  SetSel(kIdComboMethod,c.capture_method=="focus"?1:0);
  SetChecked(kIdToggleSeparate,c.desktop_taskbar_separate);
  SetChecked(kIdToggleDesktopTextShadow,c.desktop_text_shadow);
  SetChecked(kIdToggleNotifyCapture,c.notify_on_capture);
  SetChecked(kIdToggleKeepCeaVisible,c.keep_cea_visible);
  SetChecked(kIdToggleShowAttribution,c.toast.show_attribution);
  SetChecked(kIdToggleSort,c.sort_by_source);
  SetChecked(kIdToggleCustomFileName,c.custom_file_name);
  SetTextOf(kIdEditFileNamePattern,Utf8ToWide(c.file_name_pattern));
  SetTextOf(kIdEditDesktopNamePattern,Utf8ToWide(c.desktop_name_pattern));
  SetTextOf(kIdEditFileNameTimeFormat,Utf8ToWide(c.file_name_time_format));
  SetTextOf(kIdEditFileNameFocused,Utf8ToWide(c.file_name_focused));
  SetTextOf(kIdEditFileNameUnfocused,Utf8ToWide(c.file_name_unfocused));
  SetTextOf(kIdEditWhite,Utf8ToWide(c.white_image));
  SetTextOf(kIdEditBlack,Utf8ToWide(c.black_image));
  SetTextOf(kIdEditComposeOut,Utf8ToWide(c.compose_output_path));
  SetSel(kIdComboDialogMode,c.dialog_mode=="special"?1:0);
  SetSel(kIdComboDialogApi,DialogApiSelection(c));
  SetTextOf(kIdEditDialogTitle,Utf8ToWide(StoppedTitleField()?c.special_program:c.dialog_title));
  SetTextOf(kIdEditDialogInstruction,Utf8ToWide(c.dialog_instruction));
  SetTextOf(kIdEditDialogContent,Utf8ToWide(c.dialog_content));
  SetSel(kIdComboDialogButtons,IndexOf(std::vector<std::string>(kButtonKinds,kButtonKinds+4),c.dialog_buttons));
  const std::vector<std::string> kinds6(kIconKinds,kIconKinds+6);
  SetSel(kIdComboTitleIconKind,IndexOf(kinds6,c.dialog_title_icon_kind));
  SetSel(kIdComboBodyIconKind,IndexOf(kinds6,c.dialog_body_icon_kind));
  SetTextOf(kIdEditTitleIcon,Utf8ToWide(MakeIconSpec(c.dialog_custom.title_icon_path,c.dialog_custom.title_icon_index)));
  SetTextOf(kIdEditBodyIcon,Utf8ToWide(MakeIconSpec(c.dialog_custom.body_icon_path,c.dialog_custom.body_icon_index)));
  SetSel(kIdComboWidth,c.dialog_titlebar_width=="narrow"?1:0);
  SetChecked(kIdToggleButtonsCustom,c.dialog_buttons_custom);
  SetTextOf(kIdEditToastSource,Utf8ToWide(c.toast.source));
  SetTextOf(kIdEditToastAumid,Utf8ToWide(c.toast.aumid));
  SetTextOf(kIdEditToastTitle,Utf8ToWide(c.toast.title));
  SetTextOf(kIdEditToastBody,Utf8ToWide(c.toast.body));
  SetTextOf(kIdEditToastButton1,Utf8ToWide(c.toast.button1));
  SetTextOf(kIdEditToastButton2,Utf8ToWide(c.toast.button2));
  SetTextOf(kIdEditToastImage1,Utf8ToWide(c.toast.image1.path));
  SetTextOf(kIdEditToastImage2,Utf8ToWide(c.toast.image2.path));
  SetChecked(kIdToggleToastShowImage,c.toast.show_image);
  SetSel(kIdComboKind1,IndexOf(ToastImageKinds(),c.toast.image1.kind));
  SetSel(kIdComboKind2,IndexOf(ToastImageKinds(),c.toast.image2.kind));
  SetTextOf(kIdEditToastIcon,Utf8ToWide(c.toast.app_icon));
  SetTextOf(kIdEditToastBgColor,Utf8ToWide(c.toast.background_color));
  SetTextOf(kIdEditToastAttribution,Utf8ToWide(c.toast.attribution));
  g_icon_placeholder=false;
  int li=0;
  for(std::size_t i=1;i<g_language_codes.size();++i)
    if(g_language_codes[i]==c.language)li=static_cast<int>(i);
  SetSel(kIdComboLanguage,li);
  SetChecked(kIdToggleShowLog,c.show_log);
  SetChecked(kIdToggleConfirmExit,c.confirm_exit);
  SetSel(kIdComboLayoutDirection,static_cast<int>(ConfigLayoutDirection(c)));
  SetSel(kIdComboCloseAction,c.close_action=="exit"?0:1);
  SetChecked(kIdToggleHotkey,c.capture_mode=="hotkey");
  const WindowShotOptions& o=c.window_shot;
  SetChecked(kIdToggleShotActive,o.save_active_dark||o.save_active_light);
  SetChecked(kIdToggleShotInactive,o.save_inactive_dark||o.save_inactive_light);
  SetChecked(kIdToggleShotMask,o.save_mask);
  SetTextOf(kIdEditBalloonSource,Utf8ToWide(MakeIconSpec(c.balloon_source,c.balloon_source_index)));
  SetSel(kIdComboBalloonIconKind,IndexOf(std::vector<std::string>(kIconKinds,kIconKinds+6),c.balloon_icon_kind));
  SetTextOf(kIdEditBalloonIcon,Utf8ToWide(MakeIconSpec(c.balloon_icon,c.balloon_icon_index)));
  SetTextOf(kIdEditBalloonTitle,Utf8ToWide(c.balloon_title));
  SetTextOf(kIdEditBalloonText,Utf8ToWide(c.balloon_text));
  const int bd[6]={0,5,10,15,30,60}; int bi=0;
  for(int i=1;i<6;++i)if(bd[i]==c.balloon_duration)bi=i;
  SetSel(kIdComboBalloonDuration,bi);
  SetTextOf(kIdEditUacName,Utf8ToWide(c.uac_display_name));
  SetTextOf(kIdEditUacPublisher,Utf8ToWide(c.uac_publisher));
  SetTextOf(kIdEditUacIcon,Utf8ToWide(MakeIconSpec(c.uac_icon,c.uac_icon_index)));
  SetTextOf(kIdEditUacFileName,Utf8ToWide(c.uac_file_name));
  SetTextOf(kIdEditUacParameters,Utf8ToWide(c.uac_parameters));
  SetTextOf(kIdEditUacOutputDir,Utf8ToWide(c.uac_output_dir));
  SetSel(kIdComboUacSign,c.uac_blocked_prompt?2:(c.uac_signed?1:0));
  SetChecked(kIdToggleShotCursor,o.capture_cursor);
  SetChecked(kIdToggleShotClipboard,o.save_to_clipboard);
  std::string upper=c.hotkey;
  for(std::size_t i=0;i<upper.size();++i)
    if(upper[i]>='a'&&upper[i]<='z')upper[i]=static_cast<char>(upper[i]-32);
  SetChecked(kIdToggleCtrl,upper.find("CTRL")!=std::string::npos);
  SetChecked(kIdToggleAlt,upper.find("ALT")!=std::string::npos);
  SetChecked(kIdToggleShift,upper.find("SHIFT")!=std::string::npos);
  SetChecked(kIdToggleWin,upper.find("WIN")!=std::string::npos);
  const std::string::size_type plus=upper.rfind('+');
  SetSel(kIdComboHotkeyKey,IndexOf(g_hotkey_keys,plus==std::string::npos?upper:upper.substr(plus+1)));
  SetTextOf(kIdEditSpecialWinverApp,Utf8ToWide(c.special_winver_app));
  SetTextOf(kIdEditSpecialWinverText,Utf8ToWide(c.special_winver_text));
  SetTextOf(kIdEditSpecialBsodTitle,Utf8ToWide(c.special_bsod_title));
  SetTextOf(kIdEditSpecialBsodText,Utf8ToWide(c.special_bsod_text.empty()?DefaultBsodText():c.special_bsod_text));
  SetSel(kIdComboSpecialBsodColor,SpecialColorIndex(c.special_bsod_color));
  SetTextOf(kIdEditSpecialBsodColorValue,Utf8ToWide(c.special_bsod_custom_color));
  SetTextOf(kIdEditSpecialStopIcon,Utf8ToWide(MakeIconSpec(c.special_stop_icon,c.special_stop_icon_index)));
  // Both stopped templates show the WerFault default when no icon is chosen.
  SetTextOf(kIdEditSpecialStopTitleIcon,Utf8ToWide(c.special_stop_title_icon.empty()
      ?DefaultSpecialTitleIcon():MakeIconSpec(c.special_stop_title_icon,c.special_stop_title_icon_index)));
  int oc=c.special_stop_option_count-1;
  if(oc<0||oc>4)oc=2;
  SetSel(kIdComboSpecialStopCount,oc);
  const std::vector<std::string> opts=SplitSpecialOptions(c.special_stop_options);
  for(int i=0;i<5;++i)SetTextOf(kIdEditSpecialStopOption1+i,Utf8ToWide(opts[i]));
  SetTextOf(kIdEditSpecialStopDetail,Utf8ToWide(c.special_stop_detail));
  SetChecked(kIdToggleSpecialShowDetails,c.special_show_details);
  ApplyDefaultFonts();
}
void ReadControls(AppConfig* c){
  c->output_dir=TextOf(kIdEditOutputDir);
  c->desktop_icons_delay_ms=g_delay_placeholder?0:ParseInt(TextOf(kIdEditDelay),0);
  c->capture_target=SelOf(kIdComboTarget)==1?"desktop_icons":"window";
  c->capture_method=g_reliveex_line?"focus":
      (SelOf(kIdComboMethod)==1?"focus":"overlay");
  c->desktop_taskbar_separate=Checked(kIdToggleSeparate);
  if(Ctl(kIdToggleDesktopTextShadow))
    c->desktop_text_shadow=Checked(kIdToggleDesktopTextShadow);
  c->notify_on_capture=Checked(kIdToggleNotifyCapture);
  c->keep_cea_visible=Checked(kIdToggleKeepCeaVisible);
  if(Ctl(kIdToggleShowAttribution))
    c->toast.show_attribution=Checked(kIdToggleShowAttribution);
  c->sort_by_source=Checked(kIdToggleSort);
  c->custom_file_name=Checked(kIdToggleCustomFileName);
  if(Ctl(kIdEditFileNamePattern)){
    c->file_name_pattern=TextOf(kIdEditFileNamePattern);
    c->desktop_name_pattern=TextOf(kIdEditDesktopNamePattern);
    c->file_name_time_format=TextOf(kIdEditFileNameTimeFormat);
    c->file_name_focused=TextOf(kIdEditFileNameFocused);
    c->file_name_unfocused=TextOf(kIdEditFileNameUnfocused);
  }
  c->white_image=TextOf(kIdEditWhite);
  c->black_image=TextOf(kIdEditBlack);
  c->compose_output_path=TextOf(kIdEditComposeOut);
  c->dialog_mode=SelOf(kIdComboDialogMode)==1?"special":"classic";
  const int api=SelOf(kIdComboDialogApi);
  if(c->dialog_mode=="special"){
    const std::vector<std::string> types=SpecialTypesHere();
    if(api>=0&&api<static_cast<int>(types.size()))c->special_type=types[api];
  } else {
    const std::vector<std::string> apis=AvailableDialogApis(g_self->version());
    if(api>=0&&api<static_cast<int>(apis.size()))c->dialog_type=apis[api];
  }
  if(StoppedTitleField())c->special_program=TextOf(kIdEditDialogTitle);
  else c->dialog_title=TextOf(kIdEditDialogTitle);
  // Keep the shared config.ini value intact on Relive lines, where the field
  // is not part of the layout.
  if(Ctl(kIdEditDialogInstruction))
    c->dialog_instruction=TextOf(kIdEditDialogInstruction);
  c->dialog_content=TextOf(kIdEditDialogContent);
  const int buttons=SelOf(kIdComboDialogButtons);
  if(buttons>=0&&buttons<4)c->dialog_buttons=kButtonKinds[buttons];
  const int tk=SelOf(kIdComboTitleIconKind),bk=SelOf(kIdComboBodyIconKind);
  if(tk>=0&&tk<6){c->dialog_title_icon_kind=kIconKinds[tk];c->dialog_custom.title_icon_kind=kIconKinds[tk];}
  if(bk>=0&&bk<6)c->dialog_body_icon_kind=kIconKinds[bk];
  c->dialog_icon=c->dialog_body_icon_kind=="custom"?"none":c->dialog_body_icon_kind;
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditTitleIcon),&p,&ix);
   c->dialog_custom.title_icon_path=p; c->dialog_custom.title_icon_index=ix;}
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditBodyIcon),&p,&ix);
   c->dialog_custom.body_icon_path=p; c->dialog_custom.body_icon_index=ix;}
  const int width=SelOf(kIdComboWidth);
  if(width>=0)c->dialog_titlebar_width=width==1?"narrow":"wide";
  c->dialog_buttons_custom=Checked(kIdToggleButtonsCustom);
  c->toast.source=TextOf(kIdEditToastSource);
  c->toast.aumid=NormalizeUserAumid(TextOf(kIdEditToastAumid));
  c->toast.title=TextOf(kIdEditToastTitle);
  c->toast.body=TextOf(kIdEditToastBody);
  c->toast.button1=TextOf(kIdEditToastButton1);
  c->toast.button2=TextOf(kIdEditToastButton2);
  c->toast.image1.path=TextOf(kIdEditToastImage1);
  if(Ctl(kIdToggleToastShowImage))
    c->toast.show_image=Checked(kIdToggleToastShowImage);
  if(Ctl(kIdEditToastImage2))c->toast.image2.path=TextOf(kIdEditToastImage2);
  const std::vector<std::string>& kinds=ToastImageKinds();
  const int k1=SelOf(kIdComboKind1),k2=SelOf(kIdComboKind2);
  if(k1>=0&&k1<static_cast<int>(kinds.size()))c->toast.image1.kind=kinds[k1];
  if(k2>=0&&k2<static_cast<int>(kinds.size()))c->toast.image2.kind=kinds[k2];
  if(!g_icon_placeholder)c->toast.app_icon=TextOf(kIdEditToastIcon);
  if(Ctl(kIdEditToastBgColor))c->toast.background_color=TextOf(kIdEditToastBgColor);
  if(Ctl(kIdEditToastAttribution))
    c->toast.attribution=TextOf(kIdEditToastAttribution);
  const int li=SelOf(kIdComboLanguage);
  if(li>=0&&li<static_cast<int>(g_language_codes.size())&&!g_language_codes[li].empty())
    c->language=g_language_codes[li];
  else c->language="auto";
  c->show_log=Checked(kIdToggleShowLog);
  c->confirm_exit=Checked(kIdToggleConfirmExit);
  const int ld=SelOf(kIdComboLayoutDirection);
  c->force_ltr=ld==kLayoutForceLtr;
  c->force_rtl=ld==kLayoutForceRtl;
  const int ca=SelOf(kIdComboCloseAction);
  if(ca>=0)c->close_action=ca==0?"exit":"tray";
  c->capture_mode=Checked(kIdToggleHotkey)?"hotkey":"offline";
  const int hk=SelOf(kIdComboHotkeyKey);
  if(hk>=0&&hk<static_cast<int>(g_hotkey_keys.size())){
    std::string combo;
    if(Checked(kIdToggleCtrl))combo+="CTRL+";
    if(Checked(kIdToggleAlt))combo+="ALT+";
    if(Checked(kIdToggleShift))combo+="SHIFT+";
    if(Checked(kIdToggleWin))combo+="WIN+";
    c->hotkey=combo+g_hotkey_keys[hk];
  }
  WindowShotOptions& o=c->window_shot;
  o.save_active_dark=Checked(kIdToggleShotActive);
  o.save_active_light=Checked(kIdToggleShotActive);
  o.save_inactive_dark=Checked(kIdToggleShotInactive);
  o.save_inactive_light=Checked(kIdToggleShotInactive);
  o.save_mask=Checked(kIdToggleShotMask);
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditBalloonSource),&p,&ix);
   c->balloon_source=p; c->balloon_source_index=ix;}
  c->balloon_title=TextOf(kIdEditBalloonTitle);
  c->balloon_text=TextOf(kIdEditBalloonText);
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditBalloonIcon),&p,&ix);
   c->balloon_icon=p; c->balloon_icon_index=ix;}
  const int bkind=SelOf(kIdComboBalloonIconKind);
  if(bkind>=0&&bkind<6)c->balloon_icon_kind=kIconKinds[bkind];
  const int bdur[6]={0,5,10,15,30,60}; const int bdi=SelOf(kIdComboBalloonDuration);
  if(bdi>=0&&bdi<6)c->balloon_duration=bdur[bdi];
  c->uac_display_name=TextOf(kIdEditUacName);
  c->uac_publisher=TextOf(kIdEditUacPublisher);
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditUacIcon),&p,&ix);
   c->uac_icon=p; c->uac_icon_index=ix;}
  c->uac_file_name=TextOf(kIdEditUacFileName);
  c->uac_parameters=TextOf(kIdEditUacParameters);
  c->uac_output_dir=TextOf(kIdEditUacOutputDir);
  const int uac_sign=SelOf(kIdComboUacSign);
  c->uac_signed=(uac_sign==1);
  c->uac_blocked_prompt=(uac_sign==2);
  o.capture_cursor=Checked(kIdToggleShotCursor);
  o.save_to_clipboard=Checked(kIdToggleShotClipboard);
  c->special_winver_app=TextOf(kIdEditSpecialWinverApp);
  c->special_winver_text=TextOf(kIdEditSpecialWinverText);
  c->special_bsod_title=TextOf(kIdEditSpecialBsodTitle);
  c->special_bsod_text=TextOf(kIdEditSpecialBsodText);
  const int bc=SelOf(kIdComboSpecialBsodColor);
  c->special_bsod_color=(bc>=0&&bc<SpecialBsodColorCount())
      ?SpecialBsodColorIds()[bc]:(bc==SpecialBsodColorCount()?"custom":"blue");
  c->special_bsod_custom_color=TextOf(kIdEditSpecialBsodColorValue);
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditSpecialStopIcon),&p,&ix);
   c->special_stop_icon=p; c->special_stop_icon_index=ix;}
  {std::string p;int ix;ParseIconSpec(TextOf(kIdEditSpecialStopTitleIcon),&p,&ix);
   // The displayed WerFault default is a hint, not a user setting.
   if(p==DefaultSpecialTitleIcon()&&ix==0){
     c->special_stop_title_icon.clear(); c->special_stop_title_icon_index=0;
   }else{
     c->special_stop_title_icon=p; c->special_stop_title_icon_index=ix;
   }}
  const int oc=SelOf(kIdComboSpecialStopCount);
  if(oc>=0&&oc<5)c->special_stop_option_count=oc+1;
  c->special_stop_options.clear();
  for(int i=0;i<5;++i){
    if(i)c->special_stop_options+="|";
    c->special_stop_options+=TextOf(kIdEditSpecialStopOption1+i);
  }
  // Hiding the details field must not erase the text the user typed earlier.
  if(Ctl(kIdEditSpecialStopDetail))
    c->special_stop_detail=TextOf(kIdEditSpecialStopDetail);
  c->special_show_details=Checked(kIdToggleSpecialShowDetails);
}

void ApplyHotkey(){
  if(g_hotkey_registered){::UnregisterHotKey(g_hwnd,kHotkeyId);g_hotkey_registered=false;}
  AppConfig* c=g_self->config();
  HotkeyCombo combo; std::string error;
  if(!ParseHotkey(c->hotkey,&combo,&error)){
    g_self->SetStatus(g_self->locale()->Format(keys::kLogHotkeyBusy,c->hotkey));return;}
  const std::string normalized=HotkeyToString(combo);
  if(!::RegisterHotKey(g_hwnd,kHotkeyId,combo.modifiers,combo.vk)){
    g_self->SetStatus(g_self->locale()->Format(keys::kLogHotkeyBusy,normalized));return;}
  g_hotkey_registered=true;
  g_self->SetStatus(g_self->locale()->Format(keys::kLogHotkeyOn,normalized));
}
std::wstring PickFile(const wchar_t* filter,const wchar_t* title){
  wchar_t sel[MAX_PATH]={0}; OPENFILENAMEW ofn; ZeroMemory(&ofn,sizeof(ofn));
  ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=g_hwnd; ofn.lpstrFilter=filter;
  ofn.lpstrFile=sel; ofn.nMaxFile=MAX_PATH; ofn.lpstrTitle=title;
  ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
  return ::GetOpenFileNameW(&ofn)?std::wstring(sel):std::wstring();
}
std::wstring PickFolder(){
  wchar_t path[MAX_PATH]={0}; BROWSEINFOW info; ZeroMemory(&info,sizeof(info));
  info.hwndOwner=g_hwnd; info.pszDisplayName=path;
  info.lpszTitle=W(T(keys::kSettingsOutputDir)); info.ulFlags=BIF_RETURNONLYFSDIRS;
  LPITEMIDLIST pidl=::SHBrowseForFolderW(&info); if(!pidl)return std::wstring();
  wchar_t resolved[MAX_PATH]={0};
  return ::SHGetPathFromIDListW(pidl,resolved)?std::wstring(resolved):std::wstring();
}
std::wstring PickSave(){
  wchar_t sel[MAX_PATH]={0}; OPENFILENAMEW ofn; ZeroMemory(&ofn,sizeof(ofn));
  ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=g_hwnd;
  ofn.lpstrFilter=L"PNG\0*.png\0All files\0*.*\0"; ofn.lpstrFile=sel;
  ofn.nMaxFile=MAX_PATH; ofn.lpstrTitle=W(T(keys::kComposeOutput));
  ofn.lpstrDefExt=L"png";
  ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
  return ::GetSaveFileNameW(&ofn)?std::wstring(sel):std::wstring();
}
std::wstring PickSaveText(const std::wstring& title){
  wchar_t sel[MAX_PATH]={0}; OPENFILENAMEW ofn; ZeroMemory(&ofn,sizeof(ofn));
  ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=g_hwnd;
  ofn.lpstrFilter=L"Text\0*.txt\0All files\0*.*\0"; ofn.lpstrFile=sel;
  ofn.nMaxFile=MAX_PATH; ofn.lpstrTitle=title.c_str();
  ofn.lpstrDefExt=L"txt";
  ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
  return ::GetSaveFileNameW(&ofn)?std::wstring(sel):std::wstring();
}
std::string DirOf(const std::wstring& path){
  const std::wstring::size_type s=path.find_last_of(L"\\/");
  return s==std::wstring::npos?std::string():WideToUtf8(path.substr(0,s));
}
void AutoComposeOutput(){
  const std::wstring white=Utf8ToWide(TextOf(kIdEditWhite));
  const std::wstring black=Utf8ToWide(TextOf(kIdEditBlack));
  if(white.empty()||black.empty()||!TextOf(kIdEditComposeOut).empty())return;
  const std::string a=DirOf(white),b=DirOf(black);
  std::string dir=(a==b&&!a.empty())?a:std::string();
  if(dir.empty()){
    wchar_t desktop[MAX_PATH]={0};
    if(SUCCEEDED(::SHGetFolderPathW(0,CSIDL_DESKTOPDIRECTORY,0,SHGFP_TYPE_CURRENT,desktop))){
      const std::wstring folder=std::wstring(desktop)+L"\\CEA";
      ::SHCreateDirectoryExW(0,folder.c_str(),0);
      dir=WideToUtf8(folder);
    }
  }
  if(dir.empty())return;
  const std::string name=g_self->config()->output_name.empty()?std::string("CEA"):g_self->config()->output_name;
  SetTextOf(kIdEditComposeOut,Utf8ToWide(JoinPath(dir,name+".png")));
}
void SaveSettings(){
  ReadControls(g_self->config());
  std::string error;
  if(SaveConfig(g_self->config_path(),*g_self->config(),&error))
    g_self->SetStatus(g_self->locale()->Format(keys::kLogSettingsSaved,g_self->config_path()));
  else g_self->SetStatus(g_self->locale()->Format(keys::kLogErrorConfigSave,error));
  ApplyHotkey(); g_self->sink()->OnConfigEdited();
}
static const char* const kTemplateFormats[3]={"ini","ahk","vbs"};
std::string CurrentTemplateFormat(const char* kind){
  if(kind&&std::string(kind)=="dialog"&&
     g_template_format>=0&&g_template_format<3)
    return kTemplateFormats[g_template_format];
  return "ini";
}
std::wstring TemplateFilter(const std::string& format){
  const std::wstring ext=Utf8ToWide(format);
  std::wstring out;
  out+=ext; out+=L'\0'; out+=L"*."; out+=ext; out+=L'\0';
  out+=L"All files"; out+=L'\0'; out+=L"*.*"; out+=L'\0';
  return out;
}
std::string TemplateFormatOfPath(const std::wstring& path){
  std::string ext=WideToUtf8(path.substr(path.find_last_of(L'.')+1));
  for(std::size_t i=0;i<ext.size();++i)
    if(ext[i]>='A'&&ext[i]<='Z')ext[i]=static_cast<char>(ext[i]+32);
  if(ext=="ahk"||ext=="vbs")return ext;
  return "ini";
}
std::wstring PickTemplateSave(const std::string& format){
  wchar_t sel[MAX_PATH]={0}; OPENFILENAMEW ofn; ZeroMemory(&ofn,sizeof(ofn));
  ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=g_hwnd;
  const std::wstring filter=TemplateFilter(format);
  const std::wstring ext=Utf8ToWide(format);
  const std::wstring title=W(T(keys::kButtonExportTemplate));
  ofn.lpstrFilter=filter.c_str(); ofn.lpstrFile=sel;
  ofn.nMaxFile=MAX_PATH; ofn.lpstrTitle=title.c_str();
  ofn.lpstrDefExt=ext.c_str();
  ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
  return ::GetSaveFileNameW(&ofn)?std::wstring(sel):std::wstring();
}
void TemplateAction(const char* kind,bool exporting){
  AppConfig* c=g_self->config();
  ReadControls(c);
  const std::string format=CurrentTemplateFormat(kind);
  std::string err;
  if(exporting){
    const std::wstring path=PickTemplateSave(format);
    if(path.empty())return;
    const std::string out=ExportTemplateAs(*c,kind,format);
    if(!WriteTextFile(WideToUtf8(path),out,&err))
      g_self->SetStatus(g_self->locale()->Get(keys::kLogErrorGeneric));
    else g_self->SetStatus(g_self->locale()->Format(keys::kLogTemplateExported,WideToUtf8(path)));
    return;
  }
  const std::wstring filter=std::wstring(L"Templates")+L'\0'+
      L"*.ini;*.ahk;*.vbs"+L'\0'+L"All files"+L'\0'+L"*.*"+L'\0';
  const std::wstring path=PickFile(filter.c_str(),W(T(keys::kButtonImportTemplate)));
  if(path.empty())return;
  const std::string import_format=TemplateFormatOfPath(path);
  std::string text;
  if(!ReadTextFile(WideToUtf8(path),&text,&err)||
     !ImportTemplateAs(text,kind,import_format,c,&err)){
    g_self->SetStatus(g_self->locale()->Get(keys::kLogErrorTemplateImport));
    return;
  }
  FillCombos(); SyncControls(); ApplyControlLabels();
  SaveConfig(g_self->config_path(),*c,&err);
  g_self->sink()->OnConfigEdited();
  g_self->SetStatus(g_self->locale()->Get(keys::kLogTemplateImported));
}
int* IconIndexSlot(AppConfig* c,int edit_id){
  switch(edit_id){
    case kIdEditTitleIcon:return &c->dialog_custom.title_icon_index;
    case kIdEditBodyIcon:return &c->dialog_custom.body_icon_index;
    case kIdEditUacIcon:return &c->uac_icon_index;
    case kIdEditBalloonIcon:return &c->balloon_icon_index;
    case kIdEditBalloonSource:return &c->balloon_source_index;
    case kIdEditSpecialStopIcon:return &c->special_stop_icon_index;
    case kIdEditSpecialStopTitleIcon:return &c->special_stop_title_icon_index;
  }
  return 0;
}
// PickIconDlg replaces the old index dropdowns; Win2000 falls back to a file dialog.
std::wstring PickIconFor(int edit_id,const char* title_key){
  AppConfig* c=g_self->config();
  ReadControls(c);
  int* slot=IconIndexSlot(c,edit_id);
  std::string path; int start=0;
  ParseIconSpec(TextOf(edit_id),&path,&start);
  std::string chosen; int index=start;
  const IconPickResult picked=PickSystemIcon(g_hwnd,path,start,&chosen,&index);
  if(picked==kIconPickCancelled)return std::wstring();
  if(picked==kIconPickUnsupported){
    const std::wstring f=PickFile(
        L"Icon\0*.ico;*.exe;*.dll;*.icl\0All files\0*.*\0",W(T(title_key)));
    if(f.empty())return std::wstring();
    chosen=WideToUtf8(f); index=0;
  }
  if(slot)*slot=index;
  return Utf8ToWide(MakeIconSpec(chosen,index));
}
struct LocalePicker {
  HWND combo;
  int selected;
  bool done;
};

LRESULT CALLBACK LocalePickerProc(HWND hwnd,UINT message,WPARAM wparam,
                                   LPARAM lparam){
  LocalePicker* p=reinterpret_cast<LocalePicker*>(
      ::GetWindowLongPtrW(hwnd,GWLP_USERDATA));
  if(!p)return ::DefWindowProcW(hwnd,message,wparam,lparam);
  if(message==WM_COMMAND){
    switch(LOWORD(wparam)){
      case 1:
        p->selected=static_cast<int>(::SendMessageW(p->combo,CB_GETCURSEL,0,0));
        p->done=true; return 0;
      case 2: p->selected=-1; p->done=true; return 0;
    }
  }
  if(message==WM_CLOSE){p->selected=-1;p->done=true;return 0;}
  return ::DefWindowProcW(hwnd,message,wparam,lparam);
}

// Win2000-era modal picker; returns an empty string when cancelled.
std::string PickLocaleExportCode(){
  const std::vector<std::string> codes=ExportableLocaleCodes(g_locale_root);
  if(codes.empty())return std::string();
  const wchar_t* cls=L"CEA_LocaleExportPicker";
  WNDCLASSEXW wc; ZeroMemory(&wc,sizeof(wc));
  wc.cbSize=sizeof(wc);
  wc.lpfnWndProc=&LocalePickerProc;
  wc.hInstance=::GetModuleHandleW(0);
  wc.hCursor=::LoadCursorW(0,IDC_ARROW);
  wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
  wc.lpszClassName=cls;
  if(!::RegisterClassExW(&wc)&&::GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)
    return std::string();
  const int cw_client=S(360),ch_client=S(158),pad=S(16);
  const int cw=cw_client-2*pad;
  RECT frame={0,0,cw_client,ch_client};
  ::AdjustWindowRectEx(&frame,WS_POPUP|WS_CAPTION|WS_SYSMENU,FALSE,
                       WS_EX_DLGMODALFRAME);
  const int w=frame.right-frame.left,h=frame.bottom-frame.top;
  RECT owner; ZeroMemory(&owner,sizeof(owner));
  ::GetWindowRect(g_hwnd,&owner);
  int x=owner.left+((owner.right-owner.left)-w)/2;
  int y=owner.top+((owner.bottom-owner.top)-h)/2;
  const int sw=::GetSystemMetrics(SM_CXSCREEN),sh=::GetSystemMetrics(SM_CYSCREEN);
  if(x<0)x=0; if(y<0)y=0;
  if(x+w>sw)x=sw-w; if(y+h>sh)y=sh-h;
  const std::wstring title=T(keys::kSettingsExportLocaleTitle);
  const std::wstring prompt=T(keys::kSettingsExportLocalePrompt);
  const std::wstring ok_text=T(keys::kButtonOk);
  const std::wstring cancel_text=T(keys::kButtonCancel);
  LocalePicker picker; ZeroMemory(&picker,sizeof(picker));
  picker.selected=-1;
  HWND hwnd=::CreateWindowExW(WS_EX_DLGMODALFRAME,cls,title.c_str(),
      WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_VISIBLE,x,y,w,h,g_hwnd,0,
      ::GetModuleHandleW(0),0);
  if(!hwnd)return std::string();
  ::SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&picker));
  HINSTANCE inst=::GetModuleHandleW(0);
  HWND label=::CreateWindowExW(0,L"Static",prompt.c_str(),
      WS_CHILD|WS_VISIBLE,pad,pad,cw,S(22),hwnd,0,inst,0);
  picker.combo=::CreateWindowExW(0,L"ComboBox",L"",
      WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST,
      pad,pad+S(30),cw,S(120),hwnd,reinterpret_cast<HMENU>(3),inst,0);
  const int bw=S(96),bh=S(28),by=ch_client-pad-bh;
  HWND ok=::CreateWindowExW(0,L"Button",ok_text.c_str(),
      WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,
      cw_client-pad-2*bw-S(8),by,bw,bh,hwnd,reinterpret_cast<HMENU>(1),inst,0);
  HWND cancel=::CreateWindowExW(0,L"Button",cancel_text.c_str(),
      WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
      cw_client-pad-bw,by,bw,bh,hwnd,reinterpret_cast<HMENU>(2),inst,0);
  const HWND children[]={label,picker.combo,ok,cancel};
  for(int i=0;i<4;++i)
    if(children[i])::SendMessageW(children[i],WM_SETFONT,
        reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
  for(std::size_t i=0;i<codes.size();++i)
    ::SendMessageW(picker.combo,CB_ADDSTRING,0,
        reinterpret_cast<LPARAM>(Utf8ToWide(codes[i]).c_str()));
  ::SendMessageW(picker.combo,CB_SETCURSEL,0,0);
  ::EnableWindow(g_hwnd,FALSE);
  ::SetForegroundWindow(hwnd);
  MSG msg;
  while(!picker.done&&::IsWindow(hwnd)){
    if(::GetMessageW(&msg,0,0,0)<=0)break;
    if(!::IsDialogMessageW(hwnd,&msg)){
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
  }
  ::EnableWindow(g_hwnd,TRUE);
  ::SetForegroundWindow(g_hwnd);
  ::DestroyWindow(hwnd);
  if(picker.selected>=0&&picker.selected<static_cast<int>(codes.size()))
    return codes[picker.selected];
  return std::string();
}

void HandleButton(int id){
  MainWindowSink* sink=g_self->sink(); AppConfig* c=g_self->config();
  switch(id){
    case kIdBtnHomeCapture: g_page=kPageCapture; break;
    case kIdBtnHomeDialog: g_page=kPageDialog; break;
    case kIdBtnHomeToast: g_page=g_toast_capable?kPageToast:kPageBalloon; break;
    case kIdBtnHomeSettings: g_page=kPageSettings; break;
    case kIdBtnHomeIcons: ReadControls(c); c->capture_target="desktop_icons"; sink->OnCaptureNow(); break;
    case kIdBtnHomeCompose: ReadControls(c); sink->OnCompose(); break;
    case kIdBtnCapture: ReadControls(c); sink->OnCaptureNow(); break;
    case kIdBtnShowNotify: ReadControls(c); sink->OnShowNotification(); break;
    case kIdBtnComposeExport: ReadControls(c); sink->OnCompose(); break;
    case kIdBtnBrowseWhite:{const std::wstring f=PickFile(L"Images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.tiff\0All files\0*.*\0",W(T(keys::kComposeWhite)));
      if(!f.empty()){SetTextOf(kIdEditWhite,f);AutoComposeOutput();}break;}
    case kIdBtnBrowseBlack:{const std::wstring f=PickFile(L"Images\0*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.tif;*.tiff\0All files\0*.*\0",W(T(keys::kComposeBlack)));
      if(!f.empty()){SetTextOf(kIdEditBlack,f);AutoComposeOutput();}break;}
    case kIdBtnBrowseComposeOut:{const std::wstring f=PickSave();if(!f.empty())SetTextOf(kIdEditComposeOut,f);break;}
    case kIdBtnPreviewDialog: ReadControls(c); sink->OnPreviewDialog(); break;
    case kIdBtnPickFont: ShowSystemFontPicker(); break;
    case kIdBtnResetFont: ResetSystemFont(); break;
    case kIdBtnResetDialogCustom:{
      ResetDialogCustomization(c);
      FillCombos(); SyncControls(); ApplyControlLabels();
      std::string err;
      SaveConfig(g_self->config_path(),*c,&err);
      g_self->sink()->OnConfigEdited();
      break;}
    case kIdBtnBrowseTitleIcon:{const std::wstring f=PickIconFor(kIdEditTitleIcon,keys::kDialogTitleIcon);
      if(!f.empty())SetTextOf(kIdEditTitleIcon,f);break;}
    case kIdBtnBrowseBodyIcon:{const std::wstring f=PickIconFor(kIdEditBodyIcon,keys::kDialogBodyIcon);
      if(!f.empty())SetTextOf(kIdEditBodyIcon,f);break;}
    case kIdBtnPickApp:{
      const std::wstring f=PickFile(L"Executable\0*.exe\0All files\0*.*\0",W(T(keys::kWindowToastPickApp)));
      if(f.empty())break;
      const std::string app=WideToUtf8(f);
      const std::string::size_type slash=app.find_last_of("\\/");
      std::string leaf=slash==std::string::npos?app:app.substr(slash+1);
      const std::string::size_type dot=leaf.rfind('.');
      if(dot!=std::string::npos)leaf=leaf.substr(0,dot);
      if(TextOf(kIdEditToastSource).empty())SetTextOf(kIdEditToastSource,Utf8ToWide(leaf));
      SetTextOf(kIdEditToastAumid,Utf8ToWide("CrazyErrorAsseter."+leaf));
      SetTextOf(kIdEditToastIcon,f);
      ReadControls(c); c->toast.app_path=app; sink->OnRegisterAppIdentity(); break;}
    case kIdBtnBrowseToastImage1:{
      const std::wstring f=PickFile(L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0All files\0*.*\0",W(T(keys::kWindowToastImage1)));
      if(!f.empty())SetTextOf(kIdEditToastImage1,f);break;}
    case kIdBtnBrowseToastImage2:{
      const std::wstring f=PickFile(L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0All files\0*.*\0",W(T(keys::kWindowToastImage2)));
      if(!f.empty())SetTextOf(kIdEditToastImage2,f);break;}
    case kIdBtnBrowseIcon:{const std::wstring f=PickIconFor(kIdEditToastIcon,keys::kWindowToastIcon);
      if(!f.empty()){
        if(g_icon_placeholder){HWND h=Ctl(kIdEditToastIcon);
          if(h)::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
          g_icon_placeholder=false;}
        SetTextOf(kIdEditToastIcon,f);
      }break;}
    case kIdBtnUseAppIcon:{ReadControls(c);if(!c->toast.app_path.empty())SetTextOf(kIdEditToastIcon,Utf8ToWide(c->toast.app_path));break;}
    case kIdBtnToastBgPick:{
      static COLORREF custom[16];
      CHOOSECOLORW cc; ZeroMemory(&cc,sizeof(cc));
      cc.lStructSize=sizeof(cc); cc.hwndOwner=g_hwnd; cc.lpCustColors=custom;
      cc.Flags=CC_FULLOPEN|CC_RGBINIT;
      const std::wstring current=Utf8ToWide(TextOf(kIdEditToastBgColor));
      std::wstring hex=current;
      if(!hex.empty()&&hex[0]==L'#')hex.erase(0,1);
      if(hex.size()==6){
        bool valid=true;
        for(std::size_t k=0;k<hex.size();++k)if(!std::iswxdigit(hex[k]))valid=false;
        if(valid){
          wchar_t* end=0;
          const unsigned long rgb=::wcstoul(hex.c_str(),&end,16);
          if(end&&*end==0)cc.rgbResult=RGB((rgb>>16)&255,(rgb>>8)&255,rgb&255);
        }
      }
      if(!::ChooseColorW(&cc))break;
      wchar_t text[16];
      ::wsprintfW(text,L"#%02X%02X%02X",GetRValue(cc.rgbResult),
                  GetGValue(cc.rgbResult),GetBValue(cc.rgbResult));
      SetTextOf(kIdEditToastBgColor,text);break;}
    case kIdBtnToastBgDefault: SetTextOf(kIdEditToastBgColor,L""); break;
    case kIdBtnToastXml: ReadControls(c); sink->OnExportToastXml(); break;
    case kIdBtnPreviewToast: ReadControls(c); sink->OnPreviewToast(); break;
    case kIdBtnPreviewBalloon: ReadControls(c); sink->OnPreviewBalloon(); break;
    case kIdBtnGenerateUac: ReadControls(c); sink->OnGenerateUac(); break;
    case kIdBtnUacRestartAdmin: sink->OnRestartElevated(); break;
    case kIdBtnBrowseUacIcon:{
      const std::wstring f=PickIconFor(kIdEditUacIcon,keys::kUacPageIcon);
      if(!f.empty())SetTextOf(kIdEditUacIcon,f);break;}
    case kIdBtnToastExportTpl: TemplateAction("toast",true); break;
    case kIdBtnToastImportTpl: TemplateAction("toast",false); break;
    case kIdBtnBalloonExportTpl: TemplateAction("balloon",true); break;
    case kIdBtnBalloonImportTpl: TemplateAction("balloon",false); break;
    case kIdBtnDialogExportTpl: TemplateAction("dialog",true); break;
    case kIdBtnDialogImportTpl: TemplateAction("dialog",false); break;
    case kIdBtnBrowseBalloonIcon:{
      const std::wstring f=PickIconFor(kIdEditBalloonIcon,keys::kBalloonPageIcon);
      if(!f.empty()){SetTextOf(kIdEditBalloonIcon,f);RefreshBalloonIconIndices();}break;}
    case kIdBtnBrowseBalloonSource:{
      const std::wstring f=PickIconFor(kIdEditBalloonSource,keys::kBalloonPageSource);
      if(!f.empty()){SetTextOf(kIdEditBalloonSource,f);RefreshBalloonIconIndices();}break;}
    case kIdBtnClearRegistrations: ReadControls(c); sink->OnUnregisterAppIdentities(); break;
    case kIdBtnBrowseSpecialStopIcon:{
      const std::wstring f=PickIconFor(kIdEditSpecialStopIcon,keys::kSpecialStopProgramIcon);
      if(!f.empty()){
        const std::string before=TextOf(kIdEditSpecialStopIcon);
        const std::wstring title=Utf8ToWide(TextOf(kIdEditSpecialStopTitleIcon));
        if(title.empty()||title==Utf8ToWide(before))SetTextOf(kIdEditSpecialStopTitleIcon,f);
        SetTextOf(kIdEditSpecialStopIcon,f);RefreshSpecialIconIndices();
      }break;}
    case kIdBtnBrowseSpecialStopTitleIcon:{
      const std::wstring f=PickIconFor(kIdEditSpecialStopTitleIcon,keys::kSpecialStopTitleIcon);
      if(!f.empty()){SetTextOf(kIdEditSpecialStopTitleIcon,f);RefreshSpecialIconIndices();}break;}
    case kIdBtnSpecialAddOption:{
      ReadControls(c);
      if(c->special_stop_option_count<5){
        ++c->special_stop_option_count;
        SyncControls();
      }
      break;}
    case kIdBtnBrowseOutputDir:{const std::wstring f=PickFolder();if(!f.empty())SetTextOf(kIdEditOutputDir,f);break;}
    case kIdBtnBrowseUacOutputDir:{const std::wstring f=PickFolder();if(!f.empty())SetTextOf(kIdEditUacOutputDir,f);break;}
    case kIdBtnOpenFolder:{const std::string d=TextOf(kIdEditOutputDir);
      ::ShellExecuteW(g_hwnd,L"open",Utf8ToWide(d.empty()?std::string("."):d).c_str(),0,0,SW_SHOWNORMAL);break;}
    case kIdBtnSave: SaveSettings(); break;
    case kIdBtnPrepareLocale:{
      const std::string code=PickLocaleExportCode();
      if(code.empty())break;
      std::string path,error;
      if(!ExportLocaleFile(g_locale_root,code,&path,&error))
        g_self->SetStatus(g_self->locale()->Format(keys::kLogErrorLocaleTemplate,error));
      else
        g_self->SetStatus(g_self->locale()->Format(keys::kLogLocaleTemplateReady,path));
      break;}
    case kIdBtnResetSettings:{
      *c=AppConfig();
      std::string error;
      if(!SaveConfig(g_self->config_path(),*c,&error)){
        g_self->SetStatus(g_self->locale()->Format(keys::kLogErrorSettingsReset,error));
        break;
      }
      sink->OnLanguageChanged(c->language,&error);
      g_self->RefreshTexts();
      g_template_format=0; g_name_hint_target=0;
      ::KillTimer(g_hwnd,kNameHintTimer);
      FillCombos(); SyncControls(); ApplyControlLabels(); ApplyHotkey();
      RebuildCurrent();
      ApplyWindowGeometry();
      sink->OnConfigEdited();
      g_self->SetStatus(g_self->locale()->Get(keys::kLogSettingsReset));
      break;}
    case kIdBtnClearLog:{HWND h=Ctl(kIdEditLog);if(h)::SetWindowTextW(h,L"");break;}
    case kIdBtnExportLog:{
      HWND h=Ctl(kIdEditLog); if(!h)break;
      const int len=::GetWindowTextLengthW(h);
      std::wstring text(static_cast<std::size_t>(len)+1,L'\0');
      ::GetWindowTextW(h,&text[0],len+1); text.resize(len);
      const std::wstring path=PickSaveText(T(keys::kButtonExportLog));
      if(path.empty())break;
      std::string err;
      if(!WriteTextFile(WideToUtf8(path),WideToUtf8(text),&err))
        g_self->SetStatus(g_self->locale()->Get(keys::kLogErrorGeneric));
      else
        g_self->SetStatus(g_self->locale()->Format(keys::kLogSaved,WideToUtf8(path)));
      break;}
    default: break;
  }
}
void ApplyDelayPlaceholder(bool focused){
  HWND h=Ctl(kIdEditDelay); if(!h)return;
  if(focused){
    if(g_delay_placeholder){SetTextOf(kIdEditDelay,L"0");
      ::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
      g_delay_placeholder=false;}
  } else if(!g_delay_placeholder&&(TextOf(kIdEditDelay)=="0"||TextOf(kIdEditDelay).empty())){
    SetTextOf(kIdEditDelay,T(keys::kWindowCaptureDelayAuto));
    ::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.italic),TRUE);
    g_delay_placeholder=true;
  }
}
void ApplyIconPlaceholder(bool focused){
  if(!g_toast_capable)return;
  HWND h=Ctl(kIdEditToastIcon); if(!h)return;
  const std::string app=g_self->config()->toast.app_path;
  if(focused){
    if(g_icon_placeholder){SetTextOf(kIdEditToastIcon,Utf8ToWide(app));
      ::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
      g_icon_placeholder=false;}
  } else if(!g_icon_placeholder&&!app.empty()&&TextOf(kIdEditToastIcon)==app){
    SetTextOf(kIdEditToastIcon,T(keys::kWindowToastUseAppIcon));
    ::SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.italic),TRUE);
    g_icon_placeholder=true;
  }
}
void RebuildCurrent(){
  RECT client; ZeroMemory(&client,sizeof(client));
  if(g_hwnd&&::GetClientRect(g_hwnd,&client)&&client.right>0&&client.bottom>0){
    Rebuild(client.right,client.bottom);
    return;
  }
  Rebuild(g_layout.cw,g_layout.ch);
}
void SetPage(int page){
  if(page<0||page>=kPageCount)return;
  g_page=page; g_scroll=0;
  RebuildCurrent();
}

void DrawButtonItem(DRAWITEMSTRUCT* item){
  const Theme t=Palette(); const Control* spec=0;
  for(std::size_t i=0;i<g_layout.controls.size();++i)
    if(g_layout.controls[i].id==static_cast<int>(item->CtlID))spec=&g_layout.controls[i];
  HDC dc=item->hDC;
  const bool primary=spec&&spec->primary;
  const bool down=(item->itemState&ODS_SELECTED)!=0;
  if(g_classic){
    const RECT& rc=item->rcItem;
    FillRect2(dc,rc,primary?t.accent:t.button);
    ::DrawEdge(dc,const_cast<RECT*>(&rc),down?EDGE_SUNKEN:EDGE_RAISED,BF_RECT);
    if(primary){
      HPEN pen=::CreatePen(PS_SOLID,1,t.text);
      HPEN op=reinterpret_cast<HPEN>(::SelectObject(dc,pen));
      HBRUSH ob=reinterpret_cast<HBRUSH>(::SelectObject(dc,::GetStockObject(NULL_BRUSH)));
      ::Rectangle(dc,rc.left+S(3),rc.top+S(3),rc.right-S(3),rc.bottom-S(3));
      ::SelectObject(dc,ob);::SelectObject(dc,op);::DeleteObject(pen);
    }
  } else if(spec&&spec->kind==kToggle&&OwnerDrawnToggle(spec->id)){
    FillRect2(dc,item->rcItem,t.card);
  } else {
    FillRound(dc,item->rcItem,6,primary?(down?t.muted:t.accent):(down?t.nav_sel:t.button),
              primary?t.accent:t.button_line);
  }
  std::wstring label;
  if(spec&&spec->key){
    if(spec->kind==kToggle&&spec->flags>=100){
      const int f=spec->flags;
      label=f==100?L"CTRL":(f==101?L"ALT":(f==102?L"SHIFT":L"WIN"));
    } else label=T(spec->key);
  }
  if(spec&&spec->kind==kToggle){
    const bool checked=Checked(spec->id);
    const bool disabled=(item->itemState&ODS_DISABLED)!=0;
    const int side=S(13);
    const int mid=item->rcItem.top+
        (item->rcItem.bottom-item->rcItem.top-side)/2;
    RECT box=g_rtl
        ?RECT{item->rcItem.right-side,mid,item->rcItem.right,mid+side}
        :RECT{item->rcItem.left,mid,item->rcItem.left+side,mid+side};
    DrawNativeCheckBox(dc,box,checked,disabled);
    RECT text=g_rtl
        ?RECT{item->rcItem.left,item->rcItem.top,
              box.left-S(6),item->rcItem.bottom}
        :RECT{box.right+S(6),item->rcItem.top,
              item->rcItem.right,item->rcItem.bottom};
    DrawTxt(dc,label,text,disabled?t.muted:t.text,g_fonts.ui,
            DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    return;
  }
  DrawTxt(dc,label,item->rcItem,primary?t.accent_text:t.text,g_fonts.ui,
          DT_CENTER|DT_VCENTER|DT_SINGLELINE);
}
bool ComboItemRtl(HWND combo,int index){
  if(combo==Ctl(kIdComboLanguage)&&index>=0&&
     index<static_cast<int>(g_language_codes.size())){
    const std::string& code=g_language_codes[static_cast<std::size_t>(index)];
    return code.empty()?g_rtl:IsRtlLanguage(code);
  }
  return g_rtl;
}
void DrawComboItem(DRAWITEMSTRUCT* item){
  const Theme t=Palette();
  const bool selected=(item->itemState&ODS_SELECTED)!=0;
  const bool edit_area=(item->itemState&ODS_COMBOBOXEDIT)!=0;
  FillRect2(item->hDC,item->rcItem,selected?t.nav_sel:(edit_area?t.edit:t.card));
  wchar_t label[512]={0};
  if(item->itemID>=0)::SendMessageW(item->hwndItem,CB_GETLBTEXT,item->itemID,reinterpret_cast<LPARAM>(label));
  RECT r=item->rcItem; r.left+=S(8); r.right-=S(8);
  const bool font_auto=item->hwndItem==Ctl(kIdComboBalloonDuration)&&
                       item->itemID==0;
  const bool rtl=ComboItemRtl(item->hwndItem,item->itemID);
  const COLORREF fg=selected&&g_classic?
      ::GetSysColor(COLOR_HIGHLIGHTTEXT):(font_auto?t.muted:t.text);
  DrawTxt(item->hDC,label,r,fg,
          font_auto?g_fonts.italic:g_fonts.ui,
          DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS,false,rtl?1:0);
  if(edit_area&&!g_native_controls){
    HPEN pen=::CreatePen(PS_SOLID,1,t.edit_line);
    HPEN op=reinterpret_cast<HPEN>(::SelectObject(item->hDC,pen));
    HBRUSH ob=reinterpret_cast<HBRUSH>(::SelectObject(item->hDC,::GetStockObject(NULL_BRUSH)));
    if(g_classic)::Rectangle(item->hDC,r.left-S(8),r.top,r.right+S(8),r.bottom);
    else ::RoundRect(item->hDC,r.left-S(8),r.top,r.right+S(8),r.bottom,S(4),S(4));
    ::SelectObject(item->hDC,ob); ::SelectObject(item->hDC,op); ::DeleteObject(pen);
  }
}
std::wstring NameHintLine(int id,bool available){
  if(!g_self||!g_self->locale())return std::wstring();
  const bool desktop=id==kIdEditDesktopNamePattern;
  const char* value=available
      ?(desktop?kNameVarsDesktop:kNameVarsWindow)
      :(desktop?kNameRequiredDesktop:kNameRequiredWindow);
  return Utf8ToWide(g_self->locale()->Format(
      available?keys::kSettingsNameHintAvailable:keys::kSettingsNameHintRequired,
      value));
}
AppConfig NameHintConfig(){
  AppConfig c=g_self?*g_self->config():AppConfig();
  c.file_name_time_format=TextOf(kIdEditFileNameTimeFormat);
  c.file_name_focused=TextOf(kIdEditFileNameFocused);
  c.file_name_unfocused=TextOf(kIdEditFileNameUnfocused);
  return c;
}
int NameHintBoxHeight(int id){
  if(!g_self||!g_self->locale()||!id)return 0;
  const std::size_t details=NameHintDetailLines(
      NameHintConfig(),*g_self->locale(),id==kIdEditDesktopNamePattern).size();
  return S(8)+static_cast<int>(2+details)*S(18)+S(8);
}
std::vector<std::wstring> NameHintLines(int id){
  std::vector<std::wstring> lines;
  if(!g_self||!g_self->locale()||!id)return lines;
  lines.push_back(NameHintLine(id,true));
  lines.push_back(NameHintLine(id,false));
  const std::vector<std::string> details=NameHintDetailLines(
      NameHintConfig(),*g_self->locale(),id==kIdEditDesktopNamePattern);
  for(std::size_t i=0;i<details.size();++i)
    lines.push_back(Utf8ToWide(details[i]));
  return lines;
}
void InvalidateNameHint(){
  if(!g_hwnd||!g_name_hint_target||g_page!=kPageSettings)return;
  const Layout& L=g_layout;
  const int oy=L.content_y-g_scroll;
  for(std::size_t i=0;i<L.controls.size();++i){
    const Control& c=L.controls[i];
    if(c.id!=g_name_hint_target||c.page!=g_page)continue;
    const int top=oy+c.y+c.h+S(6);
    RECT r={L.content_x+S(24),top,L.content_x+L.content_w-S(24),
            top+NameHintBoxHeight(g_name_hint_target)};
    ::InvalidateRect(g_hwnd,&r,FALSE);
    break;
  }
}
int TextWidth(HDC dc,const std::wstring& text,HFONT font){
  HFONT old=reinterpret_cast<HFONT>(::SelectObject(dc,font));
  SIZE sz={0,0};
  ::GetTextExtentPoint32W(dc,text.c_str(),static_cast<int>(text.size()),&sz);
  ::SelectObject(dc,old);
  return sz.cx;
}
int MarqueeOffset(int overflow){
  if(overflow<=0)return 0;
  const int hold=10, span=overflow+hold*2;
  const int phase=g_marquee_phase%(2*span);
  const int p=phase<span?phase:2*span-phase;
  if(p<hold)return 0;
  if(p>=span-hold)return overflow;
  return p-hold;
}
void DrawMarqueeText(HDC dc,const RECT& r,const std::wstring& text,
                     COLORREF color,HFONT font,UINT flags,bool scroll){
  const int w=TextWidth(dc,text,font);
  const int box=r.right-r.left;
  if(!scroll||w<=box){
    DrawTxt(dc,text,r,color,font,flags|DT_END_ELLIPSIS);
    return;
  }
  const int off=MarqueeOffset(w-box);
  const int saved=::SaveDC(dc);
  ::IntersectClipRect(dc,r.left,r.top,r.right,r.bottom);
  RECT a=g_rtl?RECT{r.right-w-S(4)+off,r.top,r.right+off,r.bottom}
              :RECT{r.left-off,r.top,r.left-off+w+S(4),r.bottom};
  DrawTxt(dc,text,a,color,font,flags,true);
  ::RestoreDC(dc,saved);
}
RECT NavLabelRect(const NavSpec& n){
  RECT r=g_rtl?RECT{n.r.left+S(6),n.r.top,n.r.right-S(46),n.r.bottom}
              :RECT{n.r.left+S(46),n.r.top,n.r.right-S(6),n.r.bottom};
  return r;
}
bool NeedMarquee(){
  if(!g_hwnd)return false;
  if(g_page==kPageAbout)return true;
  HDC dc=::GetDC(g_hwnd);
  bool need=false;
  for(std::size_t i=0;i<g_layout.nav.size();++i){
    const NavSpec& n=g_layout.nav[i];
    if(n.page!=g_page)continue;
    const RECT r=NavLabelRect(n);
    need=TextWidth(dc,T(n.key),g_fonts.bold)>r.right-r.left;
    break;
  }
  ::ReleaseDC(g_hwnd,dc);
  return need;
}
void SyncMarquee(){
  if(!g_hwnd)return;
  const bool need=NeedMarquee();
  if(need&&!g_marquee_running){
    ::SetTimer(g_hwnd,kMarqueeTimer,100,0);g_marquee_running=true;}
  else if(!need&&g_marquee_running){
    ::KillTimer(g_hwnd,kMarqueeTimer);g_marquee_running=false;}
  if(!need)g_marquee_phase=0;
}
void DrawNameHint(HDC dc,const Theme& t,int ox,int oy){
  if(!g_name_hint_target||g_page!=kPageSettings||!g_self||
     !g_self->config()->custom_file_name)return;
  const std::vector<std::wstring> lines=NameHintLines(g_name_hint_target);
  const int box_h=NameHintBoxHeight(g_name_hint_target);
  const Layout& L=g_layout;
  for(std::size_t i=0;i<L.controls.size();++i){
    const Control& c=L.controls[i];
    if(c.id!=g_name_hint_target||c.page!=g_page)continue;
    const int top=oy+c.y+c.h+S(6);
    RECT box={ox+S(24),top,ox+L.content_w-S(24),top+box_h};
    if(box.bottom<L.content_y||box.top>L.content_y+L.content_h)continue;
    FillRound(dc,box,6,t.edit,t.card_line);
    for(std::size_t k=0;k<lines.size();++k){
      RECT r={box.left+S(8),box.top+S(8)+static_cast<int>(k)*S(18),
              box.right-S(8),box.top+S(8)+(static_cast<int>(k)+1)*S(18)};
      DrawTxt(dc,lines[k],r,k==1?t.text:t.muted,g_fonts.small_ui,
              DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
    break;
  }
}
void Paint(HDC target,int cw,int ch){
  HDC dc=::CreateCompatibleDC(target);
  HBITMAP bmp=::CreateCompatibleBitmap(target,cw,ch);
  HBITMAP ob=reinterpret_cast<HBITMAP>(::SelectObject(dc,bmp));
  const Theme t=Palette(); const Layout& L=g_layout;
  RECT all={0,0,cw,ch}; FillRect2(dc,all,t.bg);
  RECT nav_rect=g_rtl
      ?RECT{L.content_x+L.content_w+S(kPad)/2,0,cw,ch-StatusHeight()}
      :RECT{0,0,L.content_x-S(kPad)/2,ch-StatusHeight()};
  FillRect2(dc,nav_rect,t.nav);
  if(g_nav_hot||g_nav_dragging){
    RECT edge=g_rtl
        ?RECT{nav_rect.left,nav_rect.top,nav_rect.left+S(3),nav_rect.bottom}
        :RECT{nav_rect.right-S(3),nav_rect.top,nav_rect.right,nav_rect.bottom};
    FillRect2(dc,edge,t.accent);
  }
  if(g_classic)::DrawEdge(dc,&nav_rect,EDGE_ETCHED,g_rtl?BF_LEFT:BF_RIGHT);
  for(std::size_t i=0;i<L.nav.size();++i){
    const NavSpec& n=L.nav[i];
    const bool sel=n.page==g_page, hover=static_cast<int>(i)==g_hover_nav;
    if(g_classic){
      RECT box=n.r;box.left+=S(2);box.right-=S(2);
      if(sel){FillRect2(dc,box,t.nav_sel);::DrawEdge(dc,&box,EDGE_SUNKEN,BF_RECT);}
      else if(hover)::DrawEdge(dc,&box,EDGE_RAISED,BF_RECT);
    } else {
      if(sel||hover){RECT box=n.r;box.left+=S(4);box.right-=S(4);
        FillRound(dc,box,6,sel?t.nav_sel:t.nav_hover,sel?t.nav_sel:t.nav_hover);}
      if(sel){RECT bar=g_rtl
          ?RECT{n.r.right-S(7),n.r.top+S(8),n.r.right-S(4),n.r.bottom-S(8)}
          :RECT{n.r.left+S(4),n.r.top+S(8),n.r.left+S(7),n.r.bottom-S(8)};
        FillRect2(dc,bar,t.accent);}
    }
    const int nav_icon=g_classic?S(20):S(17);
    const int nav_inset=(S(20)-nav_icon)/2;
    const int gx=g_rtl?n.r.right-S(16)-nav_inset-nav_icon
                      :n.r.left+S(16)+nav_inset;
    DrawGlyph(dc,gx,n.r.top+S(12)+nav_inset,nav_icon,n.glyph,
              sel?(g_classic?::GetSysColor(COLOR_HIGHLIGHTTEXT):t.accent)
                 :(g_classic?t.accent:t.muted));
    DrawMarqueeText(dc,NavLabelRect(n),T(n.key),
            g_classic&&sel?::GetSysColor(COLOR_HIGHLIGHTTEXT):t.nav_text,
            sel?g_fonts.bold:g_fonts.ui,DT_LEFT|DT_VCENTER|DT_SINGLELINE,sel);
  }
  ::IntersectClipRect(dc,L.content_x,0,L.content_x+L.content_w,
                      ch-StatusHeight());
  g_links.clear();
  const int ox=L.content_x, oy=L.content_y-g_scroll;
  if(kTitles[g_page]||kSubtitles[g_page]){
    RECT title={ox,oy,ox+L.content_w,oy+S(34)};
    const std::wstring heading=g_page==kPageHome?std::wstring(L"Crazy Error Asseter"):T(kTitles[g_page]);
    DrawTxt(dc,heading,title,t.text,g_fonts.title,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    RECT sub={ox,oy+S(36),ox+L.content_w,oy+S(60)};
    DrawTxt(dc,T(kSubtitles[g_page]),sub,t.muted,g_fonts.subtitle,
            DT_LEFT|DT_VCENTER|DT_SINGLELINE);
  }
  for(std::size_t i=0;i<L.cards.size();++i){
    const Card& c=L.cards[i]; if(c.page!=g_page)continue;
    RECT r={ox+c.x,oy+c.y,ox+c.x+c.w,oy+c.y+c.h};
    if(r.bottom<L.content_y||r.top>L.content_y+L.content_h)continue;
    if(g_classic){FillRect2(dc,r,t.card);::DrawEdge(dc,&r,EDGE_ETCHED,BF_RECT);}
    else FillRound(dc,r,8,t.card,t.card_line);
  }
  for(std::size_t i=0;i<L.glyphs.size();++i){
    const GlyphSpec& g=L.glyphs[i]; if(g.page==g_page)
      DrawGlyph(dc,ox+g.x,oy+g.y,g.size,g.kind,t.accent);
  }
  for(std::size_t i=0;i<L.labels.size();++i){
    const Label& l=L.labels[i]; if(l.page!=g_page)continue;
    RECT r={ox+l.x,oy+l.y,ox+l.x+l.w,oy+l.y+l.h};
    HFONT f=l.bold?(l.px>=20?g_fonts.title:g_fonts.bold):(l.px<=12?g_fonts.small_ui:g_fonts.ui);
    const std::wstring text=l.formatted
        ? Utf8ToWide(g_self->locale()->Format(
              l.key,g_self->locale()->Get(keys::kMetaTranslator)))
        : (l.key?T(l.key):l.literal);
    DrawTxt(dc,text,r,l.muted?t.muted:t.text,f,l.flags);
  }
  DrawNameHint(dc,t,ox,oy);
  if(g_page==kPageAbout){
    const int cx=ox+L.content_w/2;
    if (!DrawRgba(dc, cx-S(30), oy+S(40), S(60),
                  g_classic ? CEA_RES_RGBA_APP_RELIVE : CEA_RES_RGBA_APP_WIN32,
                  false))
      DrawGlyph(dc,cx-S(30),oy+S(40),S(60),kIconAbout,t.accent);
    RECT name={ox+S(40),oy+S(120),ox+L.content_w-S(40),oy+S(152)};
    DrawTxt(dc,L"Crazy Error Asseter",name,t.text,g_fonts.title,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    RECT intro={name.left,oy+S(156),name.right,oy+S(186)};
    DrawTxt(dc,T(keys::kAppDescription),intro,t.text,g_fonts.ui,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    RECT ver={name.left,oy+S(188),name.right,oy+S(210)};
    const std::string app_version=EmbeddedVersion();
    DrawTxt(dc,T(keys::kAboutVersion)+(app_version.empty()?std::wstring():
            std::wstring(L" ")+Utf8ToWide(app_version)),ver,t.muted,g_fonts.small_ui,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    int y=oy+S(240);
    const char* headers[4]={keys::kAboutAuthors,keys::kAboutTrailblazers,
                            keys::kAboutThanks,keys::kAboutContributors};
    const std::vector<CreditEntry>* lists[4]={&g_authors,&g_trailblazers,
                                              &g_thanks,&g_contributors};
    const std::string configured=g_self->config()->language;
    const std::string lang=configured=="auto"?SystemLanguageCode():configured;
    const int col_gap=S(24);
    const int columns=AboutCreditColumns(L.content_w);
    const int col_w=(L.content_w-S(80)-col_gap*(columns-1))/columns;
    const int text_off=S(44);
    for(int gi=0;gi<4;++gi){
      const std::vector<CreditEntry>& list=*lists[gi];
      if(list.empty())continue;
      RECT h={ox+S(40),y,ox+L.content_w-S(40),y+S(26)};
      DrawTxt(dc,T(headers[gi]),h,t.text,g_fonts.bold,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
      y+=S(32);
      const int rows=(static_cast<int>(list.size())+columns-1)/columns;
      for(int r=0;r<rows;++r){
        for(int c=0;c<columns;++c){
          const std::size_t e=static_cast<std::size_t>(r*columns+c);
          if(e>=list.size())break;
          const CreditEntry& en=list[e];
          const int x0=g_rtl
              ?ox+L.content_w-S(40)-col_w-c*(col_w+col_gap)
              :ox+S(40)+c*(col_w+col_gap);
          const int avatar_x=g_rtl?x0+col_w-S(34):x0;
          const int text_left=g_rtl?x0:x0+text_off;
          const int text_right=g_rtl?avatar_x-S(10):x0+col_w;
          const unsigned int avatar_id=AvatarAssetId(en.avatar);
          const int ay=y+(S(80)-S(34))/2;
          if(!avatar_id||!DrawRgba(dc,avatar_x,ay,S(34),avatar_id,true))
            DrawGlyph(dc,avatar_x,ay,S(34),kIconAbout,t.accent);
          /*
           A name row without "content" in the YAML has no description line.
           Collapse it to name + links and center those two lines on the avatar
           so both variants line up with the same image.
          */
          const std::wstring description=Utf8ToWide(CreditDisplayContent(en,lang));
          const bool has_description=!description.empty();
          const int name_h=S(22), desc_h=S(22), link_h=S(20);
          const int block_h=name_h+link_h+(has_description?desc_h:0);
          const int by=y+(S(80)-block_h)/2;
          RECT un={text_left,by,text_right,by+name_h};
          DrawMarqueeText(dc,un,Utf8ToWide(CreditDisplayName(en,lang)),t.text,
                  g_fonts.bold,DT_LEFT|DT_VCENTER|DT_SINGLELINE,true);
          if(has_description){
            RECT desc={text_left,by+name_h,text_right,by+name_h+desc_h};
            DrawMarqueeText(dc,desc,description,t.muted,
                    g_fonts.small_ui,DT_LEFT|DT_VCENTER|DT_SINGLELINE,true);
          }
          int lx=g_rtl?text_right:text_left;
          const int ly=by+name_h+(has_description?desc_h:0);
          const int link_gap=S(6), sep_w=S(8);
          for(std::size_t k=0;k<en.url_names.size()&&k<en.url_links.size();++k){
            if(k>0){
              if(g_rtl){
                lx-=link_gap;
                RECT sep={lx-sep_w,ly,lx,ly+S(20)};
                DrawTxt(dc,L"|",sep,t.muted,g_fonts.small_ui,
                        DT_CENTER|DT_VCENTER|DT_SINGLELINE);
                lx-=sep_w+link_gap;
              } else {
                lx+=link_gap;
                RECT sep={lx,ly,lx+sep_w,ly+S(20)};
                DrawTxt(dc,L"|",sep,t.muted,g_fonts.small_ui,
                        DT_CENTER|DT_VCENTER|DT_SINGLELINE);
                lx+=sep_w+link_gap;
              }
            }
            const std::wstring label=Utf8ToWide(en.url_names[k]);
            HFONT old=reinterpret_cast<HFONT>(::SelectObject(dc,g_fonts.small_ui));
            SIZE sz={0,0};
            ::GetTextExtentPoint32W(dc,label.c_str(),static_cast<int>(label.size()),&sz);
            ::SelectObject(dc,old);
            const int w=sz.cx;
            RECT lr=g_rtl?RECT{lx-w,ly,lx,ly+S(20)}
                         :RECT{lx,ly,lx+w,ly+S(20)};
            DrawTxt(dc,label,lr,t.accent,g_fonts.small_ui,
                    DT_LEFT|DT_VCENTER|DT_SINGLELINE);
            if(lr.top>=L.content_y&&lr.bottom<=L.content_y+L.content_h&&
               lr.left>=L.content_x&&lr.right<=L.content_x+L.content_w){
              LinkRect link; link.r=lr; link.url=en.url_links[k]; g_links.push_back(link);
            }
            lx+=g_rtl?-w:w;
          }
        }
        y+=S(80);
      }
      y+=S(12);
    }
  }
  ::SelectClipRgn(dc,0);
  if(StatusHeight()>0){
    const int bar_top=ch-StatusHeight();
    RECT bar={0,bar_top,cw,ch}; FillRect2(dc,bar,t.status_bg);
    RECT line={0,bar_top,cw,bar_top+1}; FillRect2(dc,line,t.line);
    RECT text={S(16),bar_top,cw-S(16),ch};
    DrawTxt(dc,g_status,text,t.muted,g_fonts.small_ui,
            DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
  }
  ::BitBlt(target,0,0,cw,ch,dc,0,0,SRCCOPY);
  ::SelectObject(dc,ob); ::DeleteObject(bmp); ::DeleteDC(dc);
}
LRESULT CALLBACK FrameOverlayProc(HWND hwnd,UINT message,WPARAM wparam,
                                  LPARAM lparam){
  if(message==WM_PAINT){
    PAINTSTRUCT ps; HDC dc=::BeginPaint(hwnd,&ps);
    RECT r; ::GetClientRect(hwnd,&r);
    const Theme t=Palette();
    const int sh=StatusHeight();
    const int bar_top=r.bottom-sh>0?r.bottom-sh:0;
    FillRect2(dc,r,t.bg);
    if(sh>0){
      RECT bar={0,bar_top,r.right,r.bottom}; FillRect2(dc,bar,t.status_bg);
      RECT line={0,bar_top,r.right,bar_top+1}; FillRect2(dc,line,t.line);
      RECT text={S(16),bar_top,r.right-S(16),r.bottom};
      DrawTxt(dc,g_status,text,t.muted,g_fonts.small_ui,
              DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
    ::EndPaint(hwnd,&ps); return 0;
  }
  if(message==WM_ERASEBKGND)return 1;
  return ::DefWindowProcW(hwnd,message,wparam,lparam);
}
void PlaceFrameOverlay(){
  if(!g_frame_overlay)return;
  const int h=StatusArea();
  if(h<=0){::ShowWindow(g_frame_overlay,SW_HIDE);return;}
  ::ShowWindow(g_frame_overlay,SW_SHOW);
  ::SetWindowPos(g_frame_overlay,HWND_TOP,0,g_layout.ch-h,g_layout.cw,h,
      SWP_NOACTIVATE|SWP_NOREDRAW);
  ::InvalidateRect(g_frame_overlay,0,FALSE);
}
typedef BOOL(WINAPI* FnShellNotifyIconW)(DWORD,PNOTIFYICONDATAW);
bool TrayNotify(DWORD action){
  DynamicLibrary shell;
  if(!shell.Open("shell32.dll"))return false;
  FnShellNotifyIconW fn=shell.ProcAs<FnShellNotifyIconW>("Shell_NotifyIconW");
  if(!fn)return false;
  NOTIFYICONDATAW nid; ZeroMemory(&nid,sizeof(nid));
  // Win2000 shell32 only accepts the V1 tray structure; try small to large for newer shells.
  const unsigned int sizes[3]={
      static_cast<unsigned int>(offsetof(NOTIFYICONDATAW,dwState)),
      static_cast<unsigned int>(offsetof(NOTIFYICONDATAW,dwInfoFlags)+sizeof(DWORD)),
      static_cast<unsigned int>(sizeof(nid))};
  nid.hWnd=g_hwnd; nid.uID=TrayUid();
  if(action==NIM_ADD){
    nid.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    nid.uCallbackMessage=TrayCallback();
    nid.hIcon=AppIcon(::GetSystemMetrics(SM_CXSMICON));
    if(!nid.hIcon)nid.hIcon=::LoadIconW(0,IDI_APPLICATION);
    const wchar_t* tip=L"Crazy Error Asseter";
    const unsigned int tip_max=sizeof(nid.szTip)/sizeof(nid.szTip[0])-1;
    for(unsigned int i=0;tip[i]&&i<tip_max;++i)nid.szTip[i]=tip[i];
  }
  for(int i=0;i<3;++i){
    nid.cbSize=sizes[i];
    if(fn(action,&nid)!=FALSE)return true;
  }
  return false;
}
void AddTrayIcon(){g_tray_added=TrayNotify(NIM_ADD);}
void RemoveTrayIcon(){if(g_tray_added){TrayNotify(NIM_DELETE);g_tray_added=false;}}
// The elevated replacement must never appear behind this window.
void ElevationHandoff(void*){
  RemoveTrayIcon();
  if(g_hwnd){::DestroyWindow(g_hwnd);g_hwnd=0;}
}
void RestoreMainWindow(){
  if(!g_hwnd)return;
  if(::IsIconic(g_hwnd))::ShowWindow(g_hwnd,SW_RESTORE);
  ::ShowWindow(g_hwnd,SW_SHOW);
  ::SetForegroundWindow(g_hwnd);
}
void ShowTrayMenu(){
  HMENU menu=::CreatePopupMenu(); if(!menu)return;
  ::AppendMenuW(menu,MF_STRING,kTrayMenuOpen,W(T(keys::kTrayOpen)));
  ::AppendMenuW(menu,MF_STRING,kTrayMenuExit,W(T(keys::kTrayExit)));
  POINT pt={0,0}; ::GetCursorPos(&pt);
  ::SetForegroundWindow(g_hwnd);
  ::TrackPopupMenu(menu,TPM_RIGHTBUTTON|TPM_LEFTALIGN,pt.x,pt.y,0,g_hwnd,0);
  ::PostMessageW(g_hwnd,WM_NULL,0,0);
  ::DestroyMenu(menu);
}
void ApplyUacSignState(const AppConfig* cfg){
  if(!cfg)return;
  /*
   Without elevation the UAC sample cannot be produced: keep the restart
   button active but disable every option, matching the WinUI front end.
  */
  const bool admin=!UacNeedsElevation();
  const bool sign=cfg->uac_signed&&!cfg->uac_blocked_prompt;
  /* The consent UI only paints a custom icon for the signed variant; every
     other custom field stays grey for unsigned and blocked prompts. */
  const int custom_ids[]={kIdEditUacName,kIdEditUacPublisher,
                          kIdEditUacIcon,kIdBtnBrowseUacIcon};
  for(std::size_t i=0;i<sizeof(custom_ids)/sizeof(custom_ids[0]);++i){
    HWND h=Ctl(custom_ids[i]);
    if(h)::EnableWindow(h,admin&&sign);
  }
  // The file name applies to every UAC variant, including signed prompts.
  HWND file=Ctl(kIdEditUacFileName);
  if(file)::EnableWindow(file,admin);
  // Command-line parameters apply to every UAC type; empty shows none.
  HWND params=Ctl(kIdEditUacParameters);
  if(params)::EnableWindow(params,admin);
  // The output folder applies to every UAC variant, not only blocked prompts.
  const int output_ids[]={kIdEditUacOutputDir,kIdBtnBrowseUacOutputDir};
  for(std::size_t i=0;i<sizeof(output_ids)/sizeof(output_ids[0]);++i){
    HWND h=Ctl(output_ids[i]);
    if(h)::EnableWindow(h,admin);
  }
  const int gated_ids[]={kIdComboUacSign,kIdBtnGenerateUac};
  for(std::size_t i=0;i<sizeof(gated_ids)/sizeof(gated_ids[0]);++i){
    HWND h=Ctl(gated_ids[i]);
    if(h)::EnableWindow(h,admin);
  }
}
void SetEnabled(int id,bool on){
  HWND h=Ctl(id); if(h)::EnableWindow(h,on);
}
void ApplyDynamicControlState(const AppConfig* cfg){
  if(!cfg)return;
  const bool custom_title=cfg->dialog_title_icon_kind=="custom";
  const bool custom_body=cfg->dialog_body_icon_kind=="custom";
  SetEnabled(kIdEditTitleIcon,custom_title);
  SetEnabled(kIdBtnBrowseTitleIcon,custom_title);
  SetEnabled(kIdEditBodyIcon,custom_body);
  SetEnabled(kIdBtnBrowseBodyIcon,custom_body);
  const bool custom_balloon=cfg->balloon_icon_kind=="custom";
  SetEnabled(kIdEditBalloonIcon,custom_balloon);
  SetEnabled(kIdBtnBrowseBalloonIcon,custom_balloon);
  const bool stopped=cfg->dialog_mode=="special"&&
      (cfg->special_type=="stopped"||cfg->special_type=="not_responding");
  // The "not responding" dialog has no in-window icon; grey out that field.
  const bool no_response=cfg->dialog_mode=="special"&&
      cfg->special_type=="not_responding";
  SetEnabled(kIdEditSpecialStopIcon,stopped&&!no_response);
  SetEnabled(kIdBtnBrowseSpecialStopIcon,stopped&&!no_response);
  SetEnabled(kIdComboSpecialStopCount,stopped);
  SetEnabled(kIdBtnSpecialAddOption,stopped);
  SetEnabled(kIdEditSpecialBsodColorValue,cfg->special_bsod_color=="custom");
  SetEnabled(kIdEditFileNamePattern,cfg->custom_file_name);
  SetEnabled(kIdEditDesktopNamePattern,cfg->custom_file_name);
  SetEnabled(kIdEditFileNameTimeFormat,cfg->custom_file_name);
  SetEnabled(kIdEditFileNameFocused,cfg->custom_file_name);
  SetEnabled(kIdEditFileNameUnfocused,cfg->custom_file_name);
  SetEnabled(kIdComboHotkeyKey,cfg->capture_mode=="hotkey");
  SetEnabled(kIdToggleCtrl,cfg->capture_mode=="hotkey");
  SetEnabled(kIdToggleAlt,cfg->capture_mode=="hotkey");
  SetEnabled(kIdToggleShift,cfg->capture_mode=="hotkey");
  SetEnabled(kIdToggleWin,cfg->capture_mode=="hotkey");
}
void LayoutControls(){
  const Layout& L=g_layout; if(!g_hwnd)return;
  const AppConfig* cfg=g_self->config();
  ApplyUacSignState(cfg);
  ApplyDynamicControlState(cfg);
  const bool instruction_ok=cfg->dialog_mode=="special"
      ?(cfg->special_type=="stopped"||cfg->special_type=="not_responding")
      :(cfg->dialog_type=="TaskDialog"||cfg->dialog_type=="TaskDialogIndirect");
  HWND instruction=Ctl(kIdEditDialogInstruction);
  if(instruction)::EnableWindow(instruction,instruction_ok);
  // narrowhost.exe owns narrow-titlebar dialogs and ignores font customization.
  const bool narrow=cfg->dialog_titlebar_width=="narrow";
  SetEnabled(kIdBtnPickFont,!narrow);
  SetEnabled(kIdBtnResetFont,!narrow);
  ::SendMessageW(g_hwnd,WM_SETREDRAW,FALSE,0);
  // A control dropped from the layout must not keep the HWND it had in an earlier layout.
  std::map<int,bool> active;
  for(std::size_t i=0;i<L.controls.size();++i)active[L.controls[i].id]=true;
  for(std::map<int,HWND>::const_iterator it=g_controls.begin();
      it!=g_controls.end();++it)
    if(active.find(it->first)==active.end())
      ::SetWindowPos(it->second,0,0,0,0,0,
          SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|
          SWP_NOREDRAW|SWP_NOCOPYBITS|SWP_HIDEWINDOW);
  for(std::size_t i=0;i<L.controls.size();++i){
    const Control& c=L.controls[i]; HWND h=Ctl(c.id); if(!h)continue;
    bool show=c.page==g_page;
    const int x=L.content_x+c.x, y=L.content_y+c.y-g_scroll;
    const int clip_top=0, clip_bottom=L.ch-StatusHeight();
    // Win9x SetWindowRgn on child edits is unreliable; only show controls that
    // fit entirely in the content area so no region clipping is needed.
    if(g_reliveex_line){
      if(y<clip_top||y+c.h>clip_bottom)show=false;
    } else if(y+c.h<=clip_top||y>=clip_bottom)show=false;
    if(x<L.content_x||x+c.w>L.content_x+L.content_w)show=false;
    if(!show){
      ::SetWindowPos(h,0,0,0,0,0,
          SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|
          SWP_NOREDRAW|SWP_NOCOPYBITS|SWP_HIDEWINDOW);
      continue;
    }
    const int win_h=c.kind==kCombo?S(180):c.h;
    ::SetWindowPos(h,0,x,y,c.w,win_h,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW|
        SWP_SHOWWINDOW);
    if(c.kind!=kCombo&&!g_reliveex_line){
      const int top=clip_top-y, bottom=clip_bottom-y;
      int mark=-1;
      if(top>0||bottom<c.h){
        const int a=top>0?top:0, b=bottom<c.h?bottom:c.h;
        mark=(a<<16)|(b&0xFFFF);
        if(mark<0)mark=-2;
      }
      int& state=g_control_clip[h];
      if(state!=mark){
        state=mark;
        if(mark<0)::SetWindowRgn(h,0,FALSE);
        else{
          const int a=mark>>16, b=mark&0xFFFF;
          HRGN rgn=::CreateRectRgn(0,a,c.w,b>a?b:a+1);
          if(rgn)::SetWindowRgn(h,rgn,FALSE);
        }
      }
    }
  }
  ::SendMessageW(g_hwnd,WM_SETREDRAW,TRUE,0);
  // Win9x keeps stale child paints after a page switch; force a full repaint.
  if(g_reliveex_line)
    ::RedrawWindow(g_hwnd,0,0,
        RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
  PlaceFrameOverlay();
}
HWND g_scrollbar=0;
void UpdateScrollBar(){
  if(!g_hwnd||!g_native_controls)return;
  SCROLLINFO si; ZeroMemory(&si,sizeof(si));
  si.cbSize=sizeof(si);
  si.fMask=SIF_RANGE|SIF_PAGE|SIF_POS|SIF_DISABLENOSCROLL;
  si.nMin=0;
  si.nMax=g_layout.virtual_h>0?g_layout.virtual_h-1:0;
  si.nPage=static_cast<UINT>(g_layout.content_h);
  si.nPos=g_scroll;
  if(!g_rtl){
    if(g_scrollbar){::DestroyWindow(g_scrollbar);g_scrollbar=0;}
    ::SetScrollInfo(g_hwnd,SB_VERT,&si,TRUE);
    return;
  }
  RECT rc; ZeroMemory(&rc,sizeof(rc));
  ::GetClientRect(g_hwnd,&rc);
  const int w=::GetSystemMetrics(SM_CXVSCROLL);
  if(!g_scrollbar)
    g_scrollbar=::CreateWindowExW(0,L"ScrollBar",L"",
        WS_CHILD|WS_VISIBLE|SBS_VERT,0,0,w,rc.bottom,g_hwnd,
        reinterpret_cast<HMENU>(9001),::GetModuleHandleW(0),0);
  if(!g_scrollbar)return;
  ::SetWindowPos(g_scrollbar,0,0,0,w,rc.bottom,
      SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
  ::SetScrollInfo(g_hwnd,SB_VERT,&si,FALSE);
  ::ShowScrollBar(g_hwnd,SB_VERT,FALSE);
  ::SetScrollInfo(g_scrollbar,SB_CTL,&si,TRUE);
}
LRESULT CALLBACK CeaWindowProc(HWND hwnd,UINT message,WPARAM wparam,LPARAM lparam);
bool g_wheel_dispatch=false;
/*
 Pre-Vista sends WM_MOUSEWHEEL to the focused child; route it through the
 main window so the same dropdown/page-scroll rules apply on every OS.
*/
LRESULT CALLBACK ChildWheelProc(HWND hwnd,UINT message,WPARAM wparam,
                                LPARAM lparam){
  if(message==WM_MOUSEWHEEL&&g_hwnd&&!g_wheel_dispatch&&
     hwnd!=Ctl(kIdEditLog))
    return CeaWindowProc(g_hwnd,message,wparam,lparam);
  std::map<HWND,WNDPROC>::const_iterator it=g_child_procs.find(hwnd);
  return ::CallWindowProcW(it==g_child_procs.end()?::DefWindowProcW:it->second,
                           hwnd,message,wparam,lparam);
}
void CreateLayoutControls(){
  for(std::size_t i=0;i<g_layout.controls.size();++i){
    const Control& c=g_layout.controls[i];
    if(g_controls.find(c.id)!=g_controls.end())continue;
    DWORD style=WS_CHILD|WS_TABSTOP|WS_CLIPSIBLINGS; const wchar_t* cls=L"Button";
    switch(c.kind){
      case kEdit: case kLog:
        cls=L"Edit"; style|=WS_BORDER;
        if(c.flags==1||c.kind==kLog){style|=ES_MULTILINE|ES_AUTOVSCROLL;
          if(c.kind==kLog)style|=ES_READONLY|WS_VSCROLL;}
        else style|=ES_AUTOHSCROLL;
        if(c.flags==2)style|=ES_READONLY; break;
      case kCombo:
        cls=L"ComboBox";
        style|=CBS_DROPDOWNLIST|CBS_HASSTRINGS|CBS_OWNERDRAWFIXED; break;
      default:
        if(c.kind==kToggle&&g_native_controls&&!g_classic)
          style|=BS_OWNERDRAW;
        else if(g_native_controls)
          style|=(c.kind==kToggle)?BS_AUTOCHECKBOX:BS_PUSHBUTTON;
        else style|=BS_OWNERDRAW;
        break;
    }
    const int initial_h=c.kind==kCombo?S(28)+S(26)*12:S(10);
    HWND child=::CreateWindowExW(RtlControlExStyle(cls),cls,L"",
        RtlControlStyle(style,cls),
        0,0,S(10),initial_h,g_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(c.id)),::GetModuleHandleW(0),0);
    if(child){
      ::SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(g_fonts.ui),TRUE);
      g_controls[c.id]=child;
      WNDPROC old=reinterpret_cast<WNDPROC>(::SetWindowLongPtrW(
          child,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(&ChildWheelProc)));
      if(old)g_child_procs[child]=old;
    }
  }
  UpdateComboDrawStyles();
  PlaceFrameOverlay();
}

void Rebuild(int cw,int ch){
  UpdateRtlState();
  BuildLayout(cw,ch);
  CreateLayoutControls();
  const int max_scroll=g_layout.virtual_h-g_layout.content_h;
  if(g_scroll>max_scroll)g_scroll=max_scroll>0?max_scroll:0;
  if(g_scroll<0)g_scroll=0;
  UpdateScrollBar();
  LayoutControls();
  ApplyControlLabels();
  SyncMarquee();
  ::RedrawWindow(g_hwnd,0,0,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}
std::string CreditLanguage(){
  const std::string configured=g_self&&g_self->config()?g_self->config()->language:std::string();
  return configured.empty()||configured=="auto"?SystemLanguageCode():configured;
}
void SortCredits(){
  const std::string lang=CreditLanguage();
  SortCreditList(&g_authors,lang);
  SortCreditList(&g_trailblazers,lang);
  SortCreditList(&g_thanks,lang);
  SortCreditList(&g_contributors,lang);
}
void LoadCredits(){
  std::string text;
  if(ReadEmbeddedTextByName("author.yaml",&text))g_authors=ParseCreditList(text);
  if(ReadEmbeddedTextByName("trailblazers.yaml",&text))g_trailblazers=ParseCreditList(text);
  if(ReadEmbeddedTextByName("specthanks.yaml",&text))g_thanks=ParseCreditList(text);
  if(ReadEmbeddedTextByName("contributors.yaml",&text))g_contributors=ParseCreditList(text);
  SortCredits();
}
typedef void*(WINAPI* FnOpenThemeData)(HWND,const wchar_t*);
typedef long(WINAPI* FnDrawThemeBackground)(void*,HDC,int,int,const RECT*,
                                            const RECT*);
typedef long(WINAPI* FnCloseThemeData)(void*);
void DrawNativeCheckBox(HDC dc,const RECT& box,bool checked,bool disabled){
  DynamicLibrary lib;
  if(lib.Open("uxtheme.dll")){
    FnOpenThemeData open=lib.ProcAs<FnOpenThemeData>("OpenThemeData");
    FnDrawThemeBackground draw=
        lib.ProcAs<FnDrawThemeBackground>("DrawThemeBackground");
    FnCloseThemeData close=lib.ProcAs<FnCloseThemeData>("CloseThemeData");
    if(open&&draw&&close){
      void* theme=open(g_hwnd,L"Button");
      if(theme){
        const int state=disabled?(checked?8:4):(checked?5:1);
        draw(theme,dc,3,state,&box,0);
        close(theme);
        return;
      }
    }
  }
  UINT style=DFC_BUTTON|DFCS_BUTTONCHECK|(checked?DFCS_CHECKED:0)|
             (disabled?DFCS_INACTIVE:0);
  ::DrawFrameControl(dc,const_cast<RECT*>(&box),DFC_BUTTON,style);
}
void ApplyStartupFocus(){
  if(g_startup_focus.empty()||!g_hwnd)return;
  const std::string focus=g_startup_focus;
  g_startup_focus.clear();
  if(focus=="language"){
    HWND combo=Ctl(kIdComboLanguage);
    if(!combo)return;
    ::SetFocus(combo);
    ::SendMessageW(combo,CB_SHOWDROPDOWN,TRUE,0);
    return;
  }
  if(focus!="layout")return;
  const int max_scroll=g_layout.virtual_h-g_layout.content_h;
  for(std::size_t i=0;i<g_layout.controls.size();++i){
    const Control& c=g_layout.controls[i];
    if(c.id!=kIdComboLayoutDirection||c.page!=kPageSettings)continue;
    int want=c.y+c.h-g_layout.content_h+S(40);
    if(want<0)want=0;
    if(want>max_scroll)want=max_scroll>0?max_scroll:0;
    g_scroll=want;
    RebuildCurrent();
    HWND h=Ctl(kIdComboLayoutDirection);
    if(!h)return;
    ::SetFocus(h);
    ::SendMessageW(h,CB_SHOWDROPDOWN,TRUE,0);
    return;
  }
}
void RestartForLayout(){
  if(!g_self||!g_hwnd)return;
  std::string error;
  SaveConfig(g_self->config_path(),*g_self->config(),&error);
  RelaxChildJobForElevation();
  wchar_t exe[MAX_PATH]={0};
  const DWORD exe_len=::GetModuleFileNameW(0,exe,MAX_PATH);
  if(exe_len==0||exe_len>=MAX_PATH)return;
  wchar_t pid_text[32]={0};
  ::wsprintfW(pid_text,L"%lu",
              static_cast<unsigned long>(::GetCurrentProcessId()));
  std::wstring params=L"--cea-elevated-restart=1 --cea-wait-pid=";
  params+=pid_text;
  params+=L" --cea-page=settings --cea-focus=";
  params+=Utf8ToWide(g_layout_restart_focus.empty()
      ?std::string("language"):g_layout_restart_focus);
  SHELLEXECUTEINFOW info; ZeroMemory(&info,sizeof(info));
  info.cbSize=sizeof(info);
  info.fMask=SEE_MASK_NOASYNC;
  info.lpFile=exe; info.lpParameters=params.c_str();
  info.nShow=SW_SHOWNORMAL;
  if(::ShellExecuteExW(&info)==FALSE)return;
  RequestAppExit(false);
}
LRESULT CALLBACK CeaWindowProc(HWND hwnd,UINT message,WPARAM wparam,LPARAM lparam){
  switch(message){
    case kMsgLayoutRestart: RestartForLayout(); return 0;
    case kMsgComboRows:
      CompactComboRows(reinterpret_cast<HWND>(lparam));
      return 0;
    case WM_PAINT:{
      PAINTSTRUCT ps; HDC dc=::BeginPaint(hwnd,&ps);
      RECT r; ::GetClientRect(hwnd,&r);
      Paint(dc,r.right,r.bottom);
      ::EndPaint(hwnd,&ps); return 0;
    }
    case WM_COMMAND:{
      const int id=LOWORD(wparam),code=HIWORD(wparam);
      if(code==0&&(id==kTrayMenuOpen||id==kTrayMenuExit)){
        if(id==kTrayMenuOpen)RestoreMainWindow();
        else RequestAppExit(false);
        return 0;
      }
      if(!g_self)break;
      if(code==EN_SETFOCUS&&(id==kIdEditFileNamePattern||
                             id==kIdEditDesktopNamePattern)){
        if(g_name_hint_target!=id&&!g_name_hint_rebuilding){
          g_name_hint_target=id; g_name_hint_rebuilding=true;
          RebuildCurrent(); g_name_hint_rebuilding=false;
          ::SetTimer(hwnd,kNameHintTimer,1000,0);}
      } else if(code==EN_KILLFOCUS&&g_name_hint_target==id&&
                !g_name_hint_rebuilding){
        ::KillTimer(hwnd,kNameHintTimer);
        g_name_hint_target=0; g_name_hint_rebuilding=true;
        RebuildCurrent(); g_name_hint_rebuilding=false;
      }
      if(code==EN_SETFOCUS&&id==kIdEditDelay)ApplyDelayPlaceholder(true);
      else if(code==EN_KILLFOCUS&&id==kIdEditDelay)ApplyDelayPlaceholder(false);
      else if(code==EN_SETFOCUS&&id==kIdEditToastIcon)ApplyIconPlaceholder(true);
      else if(code==EN_KILLFOCUS&&id==kIdEditToastIcon)ApplyIconPlaceholder(false);
      if(code==EN_CHANGE&&DefaultFontEditable(id))ApplyDefaultFont(id);
      if(code==EN_KILLFOCUS&&(id==kIdEditSpecialStopIcon||
                              id==kIdEditSpecialStopTitleIcon)){
        ReadControls(g_self->config());
        RefreshSpecialIconIndices();
        RebuildCurrent();
      }
      if(code==BN_CLICKED){
        Control* spec=0;
        for(std::size_t i=0;i<g_layout.controls.size();++i)
          if(g_layout.controls[i].id==id)spec=&g_layout.controls[i];
        if(spec&&spec->kind==kToggle){
          if(g_native_controls&&!OwnerDrawnToggle(id))g_toggles[id]=Checked(id);
          else SetChecked(id,!Checked(id));
          ReadControls(g_self->config());
          g_self->sink()->OnConfigEdited();
          RebuildCurrent(); SyncControls(); ApplyControlLabels();
          return 0;
        }
        HandleButton(id);
        RebuildCurrent();
        return 0;
      }
      if(code==CBN_SELCHANGE){
        if(id==kIdComboLanguage)g_layout_restart_focus="language";
        if(id==kIdComboLayoutDirection)g_layout_restart_focus="layout";
        if(id==kIdComboTemplateFormat)g_template_format=SelOf(kIdComboTemplateFormat);
        const bool app_list=(id==kIdComboToastAppList);
        const bool register_identity=app_list?ApplyToastAppListChoice():false;
        ReadControls(g_self->config());
        /* A desktop app needs its own AppUserModelId registration; a
           packaged identity is already declared by the package manifest. */
        if(register_identity)g_self->sink()->OnRegisterAppIdentity();
        if(app_list)ApplyIconPlaceholder(false);
        if(id==kIdComboLanguage){
          std::string error;
          if(g_self->sink()->OnLanguageChanged(g_self->config()->language,&error)){
            g_self->RefreshTexts(); SyncControls(); ApplyHotkey();
            RebuildCurrent();
            g_self->sink()->OnConfigEdited();
          } else g_self->SetStatus(g_self->locale()->Format(keys::kLogErrorLanguage,error));
        } else if(id==kIdComboHotkeyKey){
          g_self->sink()->OnConfigEdited();
          if(id==kIdComboHotkeyKey)ApplyHotkey();
        } else if(id==kIdComboUacSign){
          ApplyUacSignState(g_self->config());
          g_self->sink()->OnConfigEdited();
        }
        // Refilling the combos would reset the app list selection to "none".
        if(id!=kIdComboLanguage&&!app_list){
          FillCombos(); SyncControls(); ApplyControlLabels();
        }
        RebuildCurrent();
        g_self->sink()->OnConfigEdited();
        ::InvalidateRect(hwnd,0,FALSE); return 0;
      }
      return 0;
    }
    case WM_MEASUREITEM:{
      MEASUREITEMSTRUCT* m=reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
      if(m&&m->CtlType==ODT_COMBOBOX)m->itemHeight=S(26);
      return TRUE;
    }
    case WM_DRAWITEM:{
      DRAWITEMSTRUCT* item=reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
      if(!item)break;
      if(item->CtlType==ODT_BUTTON){DrawButtonItem(item);return TRUE;}
      if(item->CtlType==ODT_COMBOBOX&&ComboOwnerDrawn(item->hwndItem)){
        DrawComboItem(item);return TRUE;}
      break;
    }
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN:{
      if(message==WM_CTLCOLORLISTBOX)
        ::PostMessageW(hwnd,kMsgComboRows,0,lparam);
      if(g_native_controls){
        if(message==WM_CTLCOLORBTN){
          const Theme t=Palette();
          HDC cdc=reinterpret_cast<HDC>(wparam);
          ::SetTextColor(cdc,t.text); ::SetBkColor(cdc,t.card);
          static HBRUSH native_btn_brush=0;
          static COLORREF native_btn_color=0xFFFFFFFFu;
          if(!native_btn_brush||native_btn_color!=t.card){
            if(native_btn_brush)::DeleteObject(native_btn_brush);
            native_btn_brush=::CreateSolidBrush(t.card);
            native_btn_color=t.card;
          }
          return reinterpret_cast<LRESULT>(native_btn_brush);
        }
        if(message==WM_CTLCOLORSTATIC)break;
        HDC ndc=reinterpret_cast<HDC>(wparam);
        ::SetTextColor(ndc,::GetSysColor(COLOR_WINDOWTEXT));
        ::SetBkColor(ndc,::GetSysColor(COLOR_WINDOW));
        return reinterpret_cast<LRESULT>(::GetSysColorBrush(COLOR_WINDOW));
      }
      const Theme t=Palette(); HDC dc=reinterpret_cast<HDC>(wparam);
      const int id=::GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
      const bool grey=(id==kIdEditDelay&&g_delay_placeholder)||
                      (id==kIdEditToastIcon&&g_icon_placeholder);
      ::SetTextColor(dc,grey?t.muted:t.text); ::SetBkColor(dc,t.edit);
      static HBRUSH brush=0; if(brush)::DeleteObject(brush);
      brush=::CreateSolidBrush(t.edit);
      return reinterpret_cast<LRESULT>(brush);
    }
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
      if(wparam){g_end_session=true;RequestAppExit(false);}
      return 0;
    case WM_CLOSE:
      if(!g_exiting&&!g_end_session&&g_self&&g_self->config()&&
         g_self->config()->close_action!="exit")
        HideMainWindowToTray();
      else
        RequestAppExit(!g_exiting&&!g_end_session&&g_self&&g_self->config()&&
                       g_self->config()->confirm_exit);
      return 0;
    case kTrayCallbackWin32: case kTrayCallbackRelive:{
      if(message!=TrayCallback())break;
      const unsigned int event=LOWORD(lparam);
      if(event==WM_LBUTTONDBLCLK||event==WM_LBUTTONUP)RestoreMainWindow();
      else if(event==WM_RBUTTONUP||event==WM_CONTEXTMENU)ShowTrayMenu();
      return 0;
    }
    case WM_MOUSEACTIVATE:
      return MA_ACTIVATE;
    case WM_NCLBUTTONDOWN:
      if(wparam==HTCLOSE){::PostMessageW(hwnd,WM_CLOSE,0,0);return 0;}
      break;
    case WM_NCLBUTTONUP:
      if(wparam==HTCLOSE){::PostMessageW(hwnd,WM_CLOSE,0,0);return 0;}
      break;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: if(g_self)Rebuild(LOWORD(lparam),HIWORD(lparam)); return 0;
    case WM_GETMINMAXINFO:{
      MINMAXINFO* mm=reinterpret_cast<MINMAXINFO*>(lparam);
      if(mm){
        int fw=0,fh=0; WindowSize(&fw,&fh);
        RECT frame={0,0,fw,fh};
        const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|
                          WS_MAXIMIZEBOX|WS_THICKFRAME|WS_CLIPCHILDREN|
                          (g_native_controls?WS_VSCROLL:0);
        const bool adjusted=::AdjustWindowRectEx(&frame,style,FALSE,0)!=FALSE;
        const int chrome_x=adjusted?(frame.right-frame.left)-fw:0;
        const int chrome_y=adjusted?(frame.bottom-frame.top)-fh:0;
        mm->ptMinTrackSize.x=fw*70/100+chrome_x;
        mm->ptMinTrackSize.y=fh*80/100+chrome_y;
        RECT work={0,0,0,0};
        if(::SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0)){
          if(work.right>work.left)
            mm->ptMaxTrackSize.x=work.right-work.left+chrome_x;
          if(work.bottom>work.top)
            mm->ptMaxTrackSize.y=work.bottom-work.top;
        }
      }
      return 0;
    }
    case WM_EXITSIZEMOVE:{
      if(!g_self||!g_self->config())break;
      RECT rc={0,0,0,0};
      if(!::GetClientRect(hwnd,&rc)||rc.right<=0)break;
      int base_w=0,base_h=0; WindowSize(&base_w,&base_h);
      if(base_w>0){
        int pct=rc.right*100/base_w;
        if(pct<70)pct=70;
        if(pct>150)pct=150;
        g_self->config()->window_scale=pct;
      }
      g_self->config()->window_height=rc.bottom;
      PersistWindowGeometry();
      break;
    }
    case WM_MOUSEWHEEL:{
      HWND focus=::GetFocus();
      if(focus&&focus!=hwnd&&OpenComboAtCursor(focus)){
        g_wheel_dispatch=true;
        ::SendMessageW(focus,WM_MOUSEWHEEL,wparam,lparam);
        g_wheel_dispatch=false;
        return 0;}
      HWND target=::GetCapture();
      if(target&&target!=hwnd){
        if(OpenComboAtCursor(target)){
          g_wheel_dispatch=true;
          ::SendMessageW(target,WM_MOUSEWHEEL,wparam,lparam);
          g_wheel_dispatch=false;}
        return 0;}
      if(focus&&focus!=hwnd&&OpenComboDropped(focus))return 0;
      const int delta=GET_WHEEL_DELTA_WPARAM(wparam);
      const int max_scroll=g_layout.virtual_h-g_layout.content_h;
      g_scroll-=delta/WHEEL_DELTA*S(48);
      if(g_scroll<0)g_scroll=0;
      if(g_scroll>max_scroll)g_scroll=max_scroll>0?max_scroll:0;
      UpdateScrollBar();
      LayoutControls();
      ::RedrawWindow(hwnd,0,0,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW); return 0;
    }
    case WM_VSCROLL:{
      HWND bar=reinterpret_cast<HWND>(lparam);
      if(bar&&bar!=g_scrollbar)return ::DefWindowProcW(hwnd,message,wparam,lparam);
      if(!g_native_controls)return 0;
      const int code=LOWORD(wparam);
      int pos=g_scroll;
      const int max_scroll=g_layout.virtual_h-g_layout.content_h;
      switch(code){
        case SB_LINEUP: pos-=S(24); break;
        case SB_LINEDOWN: pos+=S(24); break;
        case SB_PAGEUP: pos-=g_layout.content_h; break;
        case SB_PAGEDOWN: pos+=g_layout.content_h; break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK:{
          SCROLLINFO si; ZeroMemory(&si,sizeof(si));
          si.cbSize=sizeof(si); si.fMask=SIF_TRACKPOS;
          if(::GetScrollInfo(bar?bar:hwnd,bar?SB_CTL:SB_VERT,&si))
            pos=si.nTrackPos;
          break;}
        case SB_TOP: pos=0; break;
        case SB_BOTTOM: pos=max_scroll; break;
        default: return 0;
      }
      if(pos<0)pos=0;
      if(pos>max_scroll)pos=max_scroll>0?max_scroll:0;
      g_scroll=pos;
      UpdateScrollBar(); LayoutControls();
      ::RedrawWindow(hwnd,0,0,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
      return 0;
    }
    case WM_LBUTTONUP:{
      if(g_nav_dragging){
        g_nav_dragging=false;
        ::ReleaseCapture();
        PersistWindowGeometry();
        ::InvalidateRect(hwnd,0,FALSE);
        return 0;
      }
      break;
    }
    case WM_CAPTURECHANGED:
      if(g_nav_dragging){g_nav_dragging=false;::InvalidateRect(hwnd,0,FALSE);}
      break;
    case WM_SETCURSOR:
      if(g_nav_hot||g_nav_dragging){
        ::SetCursor(::LoadCursorW(0,IDC_SIZEWE));
        return TRUE;
      }
      break;
    case WM_MOUSEMOVE:{
      const int x=LOWORD(lparam),y=HIWORD(lparam); int hover=-1;
      if(g_nav_dragging){
        const int cw=g_layout.cw>0?g_layout.cw:1;
        int pct=g_rtl?(cw-x)*100/cw:x*100/cw;
        if(pct<16)pct=16;
        if(pct>30)pct=30;
        if(g_self&&g_self->config()&&
           pct!=g_self->config()->nav_width_percent){
          g_self->config()->nav_width_percent=pct;
          RebuildCurrent();
        }
        return 0;
      }
      const int edge=NavEdgeX();
      const bool hot=x>=edge-S(6)&&x<=edge+S(6)&&y>=0&&
          y<g_layout.ch-StatusHeight();
      if(hot!=g_nav_hot){g_nav_hot=hot;::InvalidateRect(hwnd,0,FALSE);}
      for(std::size_t i=0;i<g_layout.nav.size();++i){
        const RECT& r=g_layout.nav[i].r;
        if(x>=r.left&&x<=r.right&&y>=r.top&&y<=r.bottom){hover=static_cast<int>(i);break;}
      }
      if(hover!=g_hover_nav){g_hover_nav=hover;::InvalidateRect(hwnd,0,FALSE);}
      break;
    }
    case WM_LBUTTONDOWN:{
      CloseStrayDropdown();
      const int x=LOWORD(lparam),y=HIWORD(lparam);
      if(g_nav_hot){g_nav_dragging=true;::SetCapture(hwnd);return 0;}
      for(std::size_t i=0;i<g_layout.nav.size();++i){
        const RECT& r=g_layout.nav[i].r;
        if(x>=r.left&&x<=r.right&&y>=r.top&&y<=r.bottom){
          if(g_layout.nav[i].page==kPageHidden){
            RequestAppExit(g_self&&g_self->config()&&
                           g_self->config()->confirm_exit);
            return 0;}
          SetPage(g_layout.nav[i].page);return 0;}
      }
      if(g_page==kPageAbout){
        for(std::size_t i=0;i<g_links.size();++i){
          const RECT& r=g_links[i].r;
          if(x>=r.left&&x<=r.right&&y>=r.top&&y<=r.bottom){
            ::ShellExecuteW(hwnd,L"open",Utf8ToWide(g_links[i].url).c_str(),0,0,SW_SHOWNORMAL);
            return 0;}
        }
      }
      break;
    }
    case WM_HOTKEY:
      if(wparam==kHotkeyId&&g_self){
        g_self->SetStatus(g_self->locale()->Get(keys::kLogCapturing));
        ReadControls(g_self->config()); g_self->sink()->OnCaptureNow();
      }
      return 0;
    case 0x0320: case WM_SETTINGCHANGE:
      ResetThemeAccent(); ::InvalidateRect(hwnd,0,FALSE); break;
    case WM_TIMER:
      if(wparam==kNameHintTimer){InvalidateNameHint();return 0;}
      if(wparam==kLayoutRestartTimer){
        // Win9x posts WM_TIMER into the queue; KillTimer cannot remove a pending one.
        if(!g_layout_restart_pending){
          ::KillTimer(hwnd,kLayoutRestartTimer);
          g_layout_restart_seconds=0;
          return 0;
        }
        --g_layout_restart_seconds;
        if(g_layout_restart_seconds<=0){
          ::KillTimer(hwnd,kLayoutRestartTimer);
          g_layout_restart_pending=false;
          RestartForLayout();
          return 0;
        }
        if(g_self&&g_self->locale())
          g_self->SetStatus(g_self->locale()->Format(keys::kLogLayoutRestart,
              std::to_string(g_layout_restart_seconds)));
        return 0;}
      if(wparam==kMarqueeTimer){
        ++g_marquee_phase;
        ::InvalidateRect(hwnd,0,FALSE);
        return 0;}
      break;
    case WM_DESTROY:
      ::KillTimer(hwnd,kNameHintTimer);
      ::KillTimer(hwnd,kMarqueeTimer);
      ::KillTimer(hwnd,kLayoutRestartTimer);
      g_layout_restart_pending=false;
      RemoveTrayIcon();
      if(g_hotkey_registered){::UnregisterHotKey(hwnd,kHotkeyId);g_hotkey_registered=false;}
      ::PostQuitMessage(0); return 0;
    default: break;
  }
  return ::DefWindowProcW(hwnd,message,wparam,lparam);
}

}

void SetReliveExMainWindow() { g_reliveex_line = true; }

MainWindow::MainWindow(AppConfig* config,const LocaleTable* table,
                       MainWindowSink* sink,const std::string& config_path,
                       const OsVersion& version,bool classic_mode)
    : config_(config),table_(table),sink_(sink),config_path_(config_path),
      version_(version),classic_mode_(classic_mode),
      hwnd_(0),log_hwnd_(0),scale_percent_(100),hotkey_registered_(false) {}

MainWindow::~MainWindow(){
  for(std::map<int,HWND>::const_iterator it=g_controls.begin();it!=g_controls.end();++it)
    if(it->second)::DestroyWindow(it->second);
  g_controls.clear(); g_self=0; g_hwnd=0; g_frame_overlay=0;
}
void MainWindow::SetStatus(const std::string& text){
  g_status=Utf8ToWide(text);
  HWND log=Ctl(kIdEditLog);
  if(log){
    SYSTEMTIME now; ::GetLocalTime(&now);
    wchar_t stamp[64];
    ::wsprintfW(stamp,L"[%02d:%02d:%02d] ",now.wHour,now.wMinute,now.wSecond);
    /* MSLU's GetWindowTextLengthW returns a wide-char count on Win9x, while
       EM_SETSEL on an ANSI edit uses byte offsets. WM_GETTEXTLENGTH is a
       string-free message, so it reports the control's real TCHAR length. */
    const int length=static_cast<int>(
        ::SendMessageW(log,WM_GETTEXTLENGTH,0,0));
    ::SendMessageW(log,EM_SETSEL,length,length);
    std::wstring line=std::wstring(stamp)+g_status;
    if(length>0)line=L"\r\n"+line;
    ::SendMessageW(log,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(line.c_str()));
    if(g_reliveex_line){
      ::InvalidateRect(log,0,TRUE);
      ::UpdateWindow(log);
    }
  }
  if(g_hwnd)::InvalidateRect(g_hwnd,0,FALSE);
  if(g_frame_overlay)::InvalidateRect(g_frame_overlay,0,FALSE);
}
void MainWindow::RefreshTexts(){
  if(!g_hwnd)return;
  // ASCII caption goes straight through the ANSI API, so MSLU cannot mangle it
  // into a one-character title on Win9x; NT thunks it to the Unicode window.
  ::SetWindowTextA(g_hwnd,"Crazy Error Asseter");
  RebuildUiFonts();
  SortCredits();
  FillCombos(); SyncControls(); ApplyControlLabels();
  ::InvalidateRect(g_hwnd,0,FALSE);
}
std::string MainWindow::CurrentPageName() const {
  if(g_page==kPageUac)return "uac";
  if(g_page==kPageSettings)return "settings";
  return "home";
}
void MainWindow::ApplyElevationResumePage(){
  const wchar_t* cmd=::GetCommandLineW();
  const wchar_t* focus=cmd?::wcsstr(cmd,L"--cea-focus="):0;
  if(focus){
    focus+=12;
    std::wstring name;
    for(int i=0;i<32&&focus[i]&&focus[i]!=L' '&&focus[i]!=L'"';++i)
      name+=focus[i];
    g_startup_focus=WideToUtf8(name);
  }
  const wchar_t* at=cmd?::wcsstr(cmd,L"--cea-page="):0;
  if(!at)return;
  at+=11;
  if(::wcsncmp(at,L"uac",3)==0)g_page=kPageUac;
  else if(::wcsncmp(at,L"settings",8)==0)g_page=kPageSettings;
  else return;
  g_scroll=0;
}
int MainWindow::Show(std::string* diagnostic){
  if(diagnostic)diagnostic->clear();
  g_self=this; g_classic=classic_mode_;
  UpdateRtlState();
  SetElevationHandoffHook(&ElevationHandoff);
  g_toast_capable=caps::MayHaveWinRtToast(version_);
  HDC dc=::GetDC(0);
  if(dc){const int dpi=::GetDeviceCaps(dc,LOGPIXELSX);
    if(dpi>0)g_scale=dpi*100/96; ::ReleaseDC(0,dc);}
  if(!g_classic)g_scale=g_scale*Win32ScreenFitPercent()/100;
  scale_percent_=g_scale;
  g_icon_font_ready=LoadIconFont();
  MakeFonts(); LanguageCodes(); LoadCredits();
  WNDCLASSEXW wc; ZeroMemory(&wc,sizeof(wc));
  wc.cbSize=sizeof(wc); wc.style=CS_HREDRAW|CS_VREDRAW;
  wc.lpfnWndProc=&CeaWindowProc; wc.hInstance=::GetModuleHandleW(0);
  wc.hIcon=AppIcon(::GetSystemMetrics(SM_CXICON)); wc.hCursor=::LoadCursorW(0,IDC_ARROW);
  if(!wc.hIcon)wc.hIcon=::LoadIconW(0,IDI_APPLICATION);
  wc.hbrBackground=reinterpret_cast<HBRUSH>(
      (g_classic?COLOR_3DFACE:COLOR_WINDOW)+1);
  wc.lpszClassName=WindowClass();
  if(!::RegisterClassExW(&wc)){
    if(::GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){
      if(diagnostic)diagnostic->append("RegisterClassExW failed");return 1;}
  }
  int w=0,h=0; WindowSize(&w,&h);
  int x=CW_USEDEFAULT,y=CW_USEDEFAULT;
  if(g_classic){
    const int sw=::GetSystemMetrics(SM_CXSCREEN),sh=::GetSystemMetrics(SM_CYSCREEN);
    x=(sw-w)/2; y=(sh-h)/2; if(x<0)x=0; if(y<0)y=0;
  }
  HWND hwnd=::CreateWindowExW(0,WindowClass(),L"Crazy Error Asseter",
  WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|
      WS_CLIPCHILDREN|WS_THICKFRAME|(g_native_controls?WS_VSCROLL:0),
      x,y,w,h,
      0,0,::GetModuleHandleW(0),0);
  if(!hwnd){if(diagnostic)diagnostic->append("CreateWindowExW failed");return 1;}
  if(g_reliveex_line)::SetWindowTextA(hwnd,"Crazy Error Asseter");
  hwnd_=hwnd; g_hwnd=hwnd;
  const wchar_t* overlay_class=g_classic?L"CEA_FrameOverlay_R":L"CEA_FrameOverlay_W";
  WNDCLASSEXW owc; ZeroMemory(&owc,sizeof(owc));
  owc.cbSize=sizeof(owc); owc.style=CS_HREDRAW|CS_VREDRAW;
  owc.lpfnWndProc=&FrameOverlayProc; owc.hInstance=::GetModuleHandleW(0);
  owc.hbrBackground=reinterpret_cast<HBRUSH>(
      (g_classic?COLOR_3DFACE:COLOR_WINDOW)+1);
  owc.lpszClassName=overlay_class;
  if(::RegisterClassExW(&owc)||::GetLastError()==ERROR_CLASS_ALREADY_EXISTS)
    g_frame_overlay=::CreateWindowExW(0,overlay_class,L"",
        WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_DISABLED,
        0,0,S(10),S(10),hwnd,0,::GetModuleHandleW(0),0);
  HICON small_icon=AppIcon(::GetSystemMetrics(SM_CXSMICON));
  if(small_icon)::SendMessageW(hwnd,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(small_icon));
  HICON big_icon=AppIcon(::GetSystemMetrics(SM_CXICON));
  if(big_icon)::SendMessageW(hwnd,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(big_icon));
  BuildLayout(w,h);
  ApplyElevationResumePage();
  CreateLayoutControls();
  FillCombos(); SyncControls(); ApplyControlLabels();
  ApplyDelayPlaceholder(false); ApplyIconPlaceholder(false);
  Rebuild(w,h);
  AddTrayIcon();
  ::ShowWindow(hwnd,SW_SHOWNORMAL); ::UpdateWindow(hwnd);
  {
    HWND fg=::GetForegroundWindow();
    const DWORD fg_thread=fg?::GetWindowThreadProcessId(fg,0):0;
    const DWORD our_thread=::GetCurrentThreadId();
    const bool attached=fg_thread&&fg_thread!=our_thread&&
        ::AttachThreadInput(our_thread,fg_thread,TRUE)!=FALSE;
    ::ShowWindow(hwnd,SW_SHOWNORMAL);
    ::BringWindowToTop(hwnd);
    ::SetForegroundWindow(hwnd);
    if(attached)::AttachThreadInput(our_thread,fg_thread,FALSE);
  }
  const OsIdentity os=DetectOsIdentity();
  SetStatus(table_->Format(keys::kLogOsBranch,os.name,
      g_reliveex_line?"ReliveEX":
      caps::RuntimeLineLabel(g_classic?caps::RuntimeLine::kRelive:
                                       caps::RuntimeLine::kWin32)));
  if(os.prerelease)SetStatus(table_->Get(keys::kLogOsPrerelease));
  if(os.server)SetStatus(table_->Get(keys::kLogOsServer));
  ApplyHotkey(); sink_->OnConfigEdited();
  SetStatus(table_->Get(keys::kLogReady));
  ApplyWindowGeometry();
  ApplyStartupFocus();
  MSG msg; ZeroMemory(&msg,sizeof(msg)); BOOL result;
  while((result=::GetMessageW(&msg,0,0,0))!=0){
    if(result==-1){if(diagnostic)diagnostic->append("GetMessageW failed");return 1;}
    ::TranslateMessage(&msg); ::DispatchMessageW(&msg);
  }
  RemoveTrayIcon();
  SetElevationHandoffHook(0);
  hwnd_=0; log_hwnd_=0;
  return 0;
}

}
