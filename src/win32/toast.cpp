#include "toast.h"

#include "../core/aumid_registry.h"
#include "../core/dynamic_library.h"
#include "../core/os_version.h"
#include "../core/toast_xml.h"
#include "../core/ui_keys.h"
#include "../core/win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <cstdint>
#include <cstdlib>
#include <string>

namespace cea {
namespace win32 {
namespace {

// Raw-ABI WinRT toast via combase.dll loaded dynamically: no windowsapp.lib, no C++/WinRT projection, safe Win7 fallback.
// IIDs and vtable slots match Windows SDK 10.0.26100.0 headers.

struct CeaHString__ {
  int unused;
};
typedef CeaHString__* CeaHString;

struct CeaIInspectable;

typedef HRESULT(WINAPI* FnRoInitialize)(int init_type);
typedef void(WINAPI* FnRoUninitialize)();
typedef HRESULT(WINAPI* FnRoActivateInstance)(CeaHString class_id,
                                              CeaIInspectable** instance);
typedef HRESULT(WINAPI* FnRoGetActivationFactory)(CeaHString class_id,
                                                  REFIID iid, void** factory);
typedef HRESULT(WINAPI* FnWindowsCreateString)(const wchar_t* source,
                                               UINT32 length,
                                               CeaHString* string);
typedef HRESULT(WINAPI* FnWindowsDeleteString)(CeaHString string);

struct CeaIUnknownVtbl {
  HRESULT(STDMETHODCALLTYPE* QueryInterface)(void* self, REFIID riid,
                                             void** ppv_object);
  ULONG(STDMETHODCALLTYPE* AddRef)(void* self);
  ULONG(STDMETHODCALLTYPE* Release)(void* self);
};

struct CeaIInspectableVtbl : CeaIUnknownVtbl {
  HRESULT(STDMETHODCALLTYPE* GetIids)(void* self, ULONG* iid_count,
                                      IID** iids);
  HRESULT(STDMETHODCALLTYPE* GetRuntimeClassName)(void* self,
                                                  CeaHString* class_name);
  HRESULT(STDMETHODCALLTYPE* GetTrustLevel)(void* self, int* trust_level);
};

struct CeaIInspectable {
  CeaIInspectableVtbl* vtbl;
};

struct CeaIXmlDocumentIOVtbl : CeaIInspectableVtbl {
  HRESULT(STDMETHODCALLTYPE* LoadXml)(void* self, CeaHString xml);
};
struct CeaIXmlDocumentIO {
  CeaIXmlDocumentIOVtbl* vtbl;
};

struct CeaIToastNotificationFactoryVtbl : CeaIInspectableVtbl {
  HRESULT(STDMETHODCALLTYPE* CreateToastNotification)(void* self,
                                                      CeaIInspectable* content,
                                                      CeaIInspectable** value);
};
struct CeaIToastNotificationFactory {
  CeaIToastNotificationFactoryVtbl* vtbl;
};

struct CeaIToastNotificationManagerStaticsVtbl : CeaIInspectableVtbl {
  HRESULT(STDMETHODCALLTYPE* CreateToastNotifier)(void* self,
                                                  CeaIInspectable** value);
  HRESULT(STDMETHODCALLTYPE* CreateToastNotifierWithId)(
      void* self, CeaHString application_id, CeaIInspectable** value);
};
struct CeaIToastNotificationManagerStatics {
  CeaIToastNotificationManagerStaticsVtbl* vtbl;
};

struct CeaIToastNotifierVtbl : CeaIInspectableVtbl {
  HRESULT(STDMETHODCALLTYPE* Show)(void* self, CeaIInspectable* notification);
};
struct CeaIToastNotifier {
  CeaIToastNotifierVtbl* vtbl;
};

const IID kIidIXmlDocumentIO = {
    0x6CD0E74E, 0xEE65, 0x4489, {0x9E, 0xBF, 0xCA, 0x43, 0xE8, 0x7B, 0xA6, 0x37}};
const IID kIidIToastNotificationFactory = {
    0x04124B20, 0x82C6, 0x4229, {0xB1, 0x09, 0xFD, 0x9E, 0xD4, 0x66, 0x2B, 0x53}};
const IID kIidIToastNotificationManagerStatics = {
    0x50AC103F, 0xD235, 0x4598, {0xBB, 0xEF, 0x98, 0xFE, 0x4D, 0x1A, 0x3A, 0xD4}};
const IID kIidIToastNotifier = {
    0x75927B93, 0x03F3, 0x41EC, {0x91, 0xD3, 0x6E, 0x5B, 0xAC, 0x1B, 0x38, 0xE7}};

const int kRoInitMultithreaded = 1;

struct CombaseApi {
  DynamicLibrary lib;
  FnRoInitialize ro_init;
  FnRoUninitialize ro_uninit;
  FnRoActivateInstance ro_activate;
  FnRoGetActivationFactory ro_get_factory;
  FnWindowsCreateString create_string;
  FnWindowsDeleteString delete_string;

  CombaseApi()
      : ro_init(0), ro_uninit(0), ro_activate(0), ro_get_factory(0),
        create_string(0), delete_string(0) {}

  bool Load() {
    if (!lib.Open("combase.dll")) return false;
    ro_init = lib.ProcAs<FnRoInitialize>("RoInitialize");
    ro_uninit = lib.ProcAs<FnRoUninitialize>("RoUninitialize");
    ro_activate = lib.ProcAs<FnRoActivateInstance>("RoActivateInstance");
    ro_get_factory =
        lib.ProcAs<FnRoGetActivationFactory>("RoGetActivationFactory");
    create_string = lib.ProcAs<FnWindowsCreateString>("WindowsCreateString");
    delete_string = lib.ProcAs<FnWindowsDeleteString>("WindowsDeleteString");
    return ro_init && ro_uninit && ro_activate && ro_get_factory &&
           create_string && delete_string;
  }
};

template <typename T>
class ComPtr {
 public:
  ComPtr() : ptr_(0) {}
  ~ComPtr() { Reset(); }
  ComPtr(const ComPtr&) = delete;
  ComPtr& operator=(const ComPtr&) = delete;

  T* Get() const { return ptr_; }
  T* operator->() const { return ptr_; }
  T** AddressOf() {
    Reset();
    return &ptr_;
  }
  void Reset() {
    if (ptr_) {
      ptr_->vtbl->Release(ptr_);
      ptr_ = 0;
    }
  }

 private:
  T* ptr_;
};

class ScopedHString {
 public:
  explicit ScopedHString(FnWindowsDeleteString deleter)
      : deleter_(deleter), value_(0) {}
  ~ScopedHString() {
    if (value_ && deleter_) deleter_(value_);
  }
  ScopedHString(const ScopedHString&) = delete;
  ScopedHString& operator=(const ScopedHString&) = delete;

  HRESULT Assign(FnWindowsCreateString creator, const std::wstring& text) {
    if (value_ && deleter_) {
      deleter_(value_);
      value_ = 0;
    }
    return creator(text.c_str(), static_cast<UINT32>(text.size()), &value_);
  }
  CeaHString Get() const { return value_; }

 private:
  FnWindowsDeleteString deleter_;
  CeaHString value_;
};

std::string HrDetail(const char* step, HRESULT hr) {
  char buf[64];
  ::wsprintfA(buf, "%s (0x%08lX)", step, static_cast<unsigned long>(hr));
  return std::string(buf);
}

ToastRegions BuildRegions(const ToastContent& content, const LocaleTable& table,
                          const AppConfig& config) {
  ToastRegions regions = config.toast;
  if (regions.title.empty()) regions.title = content.title.Resolve(table);
  if (regions.body.empty()) regions.body = content.body.Resolve(table);
  if (regions.source.empty()) regions.source = content.source.Resolve(table);
  if (regions.aumid.empty()) regions.aumid = config.aumid;
  // A fresh id bypasses the shell's cached DisplayName / IconUri.
  if (regions.aumid.empty()) regions.aumid = NextUserToastAumid();
  return regions;
}

// Accept "#RRGGBB" or "RRGGBB"; anything else falls back to the system accent.
unsigned long ParseColor(const std::string& text) {
  std::string hex;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '#') { if (!hex.empty()) break; continue; }
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
          (c >= 'A' && c <= 'F'))) return 0xFFFFFFFFUL;
    hex.push_back(c);
    if (hex.size() > 6) return 0xFFFFFFFFUL;
  }
  if (hex.size() != 6) return 0xFFFFFFFFUL;
  return std::strtoul(hex.c_str(), 0, 16);
}

// Win8.x reads the toast background from <exe>.VisualElementsManifest.xml.
bool WriteColorManifest(const std::string& color) {
  wchar_t path[MAX_PATH + 40] = {0};
  if (::GetModuleFileNameW(0, path, MAX_PATH) == 0) return false;
  wchar_t* ext = wcsrchr(path, L'.');
  if (!ext) return false;
  wcscpy(ext, L".VisualElementsManifest.xml");
  const unsigned long rgb = ParseColor(color);
  if (rgb == 0xFFFFFFFFUL || color.empty()) {
    ::DeleteFileW(path);
    return true;
  }
  const int lightness =
      (static_cast<int>((rgb >> 16) & 255) * 299 +
       static_cast<int>((rgb >> 8) & 255) * 587 +
       static_cast<int>(rgb & 255) * 114) / 1000;
  char xml[400];
  const int len = ::wsprintfA(xml,
      "<Application xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\r\n"
      "  <VisualElements BackgroundColor=\"#%06lX\" "
      "ShowNameOnSquare150x150Logo=\"on\" ForegroundText=\"%s\"/>\r\n"
      "</Application>\r\n",
      rgb, lightness > 150 ? "dark" : "light");
  HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool ok = ::WriteFile(file, xml, static_cast<DWORD>(len),
                              &written, 0) != FALSE && written == static_cast<DWORD>(len);
  ::CloseHandle(file);
  return ok;
}

std::string ColorHash(const std::string& color) {
  unsigned int hash = 2166136261u;
  for (std::size_t i = 0; i < color.size(); ++i) {
    hash ^= static_cast<unsigned char>(color[i]);
    hash *= 16777619u;
  }
  char buf[16];
  ::wsprintfA(buf, "%08lX", static_cast<unsigned long>(hash));
  return std::string(buf);
}

}

Status NullToastBackend::Show(const ToastContent&, const LocaleTable&,
                              const AppConfig&) {
  return Status::Error(keys::kLogErrorToastUnavailable);
}

WinRtToastBackend::WinRtToastBackend(const OsVersion& version)
    : version_(version), probed_(false), available_(false) {}

bool WinRtToastBackend::IsAvailable() const {
  return const_cast<WinRtToastBackend*>(this)->ProbeWinRt();
}

bool WinRtToastBackend::ProbeWinRt() {
  if (probed_) return available_;
  probed_ = true;
  available_ = false;
  if (!caps::MayHaveWinRtToast(version_)) return false;

  CombaseApi api;
  if (!api.Load()) return false;
  available_ = true;
  return true;
}

Status WinRtToastBackend::Show(const ToastContent& content,
                               const LocaleTable& table,
                               const AppConfig& config) {
  if (!ProbeWinRt()) return Status::Error(keys::kLogErrorToastUnavailable);

  CombaseApi api;
  if (!api.Load()) {
    return Status::Error(keys::kLogErrorToastUnavailable,
                         std::string("combase.dll load failed"));
  }

  ToastRegions regions = BuildRegions(content, table, config);
  // The notifier MUST use the normalized id that RegisterAppIdentity wrote to the registry.
  regions.aumid = NormalizeUserAumid(regions.aumid);
  if (regions.source.empty()) regions.source = keys::kAppBrand;
  const bool win8 = !version_.IsAtLeast(10, 0);
  if (win8) {
    // Windows caches toast appearance per AppUserModelID; vary it with the background color.
    const unsigned long rgb = ParseColor(regions.background_color);
    const std::string color = (rgb == 0xFFFFFFFFUL || regions.background_color.empty())
        ? std::string() : regions.background_color;
    WriteColorManifest(color);
    regions.aumid += ".C" + ColorHash(color);
    static std::string last_color = "\x01";
    if (last_color != color) {
      last_color = color;
      // The shell keeps a per-AUMID appearance cache; tell it the shortcut
      // changed before the first Show instead of waiting for a second click.
      ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
      ::Sleep(900);
    }
  }
  std::string reg_diag;
  RegisterAppIdentity(regions, &reg_diag);
  if (win8) {
    // Win8.x-only: the toast app icon comes from the Start shortcut (SetIconLocation), not the Win10+ registry IconUri.
    std::string icon_path = regions.app_icon;
    if (icon_path.empty()) {
      wchar_t module[MAX_PATH] = {0};
      const DWORD length = ::GetModuleFileNameW(0, module, MAX_PATH);
      if (length > 0 && length < MAX_PATH) {
        icon_path = WideToUtf8(std::wstring(module, length));
      }
    }
    RegisterToastShortcut(regions.aumid, regions.source,
                          ResolveToastIconPath(icon_path), &reg_diag);
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  }
  const ToastXmlFlavor flavor = version_.IsAtLeast(10, 0)
      ? ToastXmlFlavor::kGeneric : ToastXmlFlavor::kLegacy;
  std::string xml_utf8;
  std::string xml_err;
  if (!config.toast_xml.empty()) {
    xml_utf8 = config.toast_xml;
  } else if (!BuildToastXml(regions, &xml_utf8, &xml_err, flavor)) {
    return Status::Error(keys::kLogErrorToastUnavailable, xml_err);
  }

  const HRESULT init_hr = api.ro_init(kRoInitMultithreaded);
  const bool need_uninit = SUCCEEDED(init_hr);
  if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) {
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("RoInitialize", init_hr));
  }

  auto cleanup_init = [&]() {
    if (need_uninit) api.ro_uninit();
  };

  ScopedHString h_xml_class(api.delete_string);
  ScopedHString h_xml_body(api.delete_string);
  ScopedHString h_toast_class(api.delete_string);
  ScopedHString h_mgr_class(api.delete_string);
  ScopedHString h_aumid(api.delete_string);

  if (FAILED(h_xml_class.Assign(api.create_string,
                                L"Windows.Data.Xml.Dom.XmlDocument")) ||
      FAILED(h_xml_body.Assign(api.create_string, Utf8ToWide(xml_utf8))) ||
      FAILED(h_toast_class.Assign(
          api.create_string, L"Windows.UI.Notifications.ToastNotification")) ||
      FAILED(h_mgr_class.Assign(
          api.create_string,
          L"Windows.UI.Notifications.ToastNotificationManager")) ||
      FAILED(h_aumid.Assign(api.create_string, Utf8ToWide(regions.aumid)))) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         std::string("WindowsCreateString failed"));
  }

  ComPtr<CeaIInspectable> xml_doc;
  HRESULT hr = api.ro_activate(h_xml_class.Get(), xml_doc.AddressOf());
  if (FAILED(hr) || !xml_doc.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("RoActivateInstance(XmlDocument)", hr));
  }

  ComPtr<CeaIXmlDocumentIO> xml_io;
  hr = xml_doc->vtbl->QueryInterface(
      xml_doc.Get(), kIidIXmlDocumentIO,
      reinterpret_cast<void**>(xml_io.AddressOf()));
  if (FAILED(hr) || !xml_io.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("QI(IXmlDocumentIO)", hr));
  }

  hr = xml_io->vtbl->LoadXml(xml_io.Get(), h_xml_body.Get());
  if (FAILED(hr)) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("LoadXml", hr));
  }

  ComPtr<CeaIToastNotificationFactory> toast_factory;
  hr = api.ro_get_factory(
      h_toast_class.Get(), kIidIToastNotificationFactory,
      reinterpret_cast<void**>(toast_factory.AddressOf()));
  if (FAILED(hr) || !toast_factory.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("GetFactory(ToastNotification)", hr));
  }

  ComPtr<CeaIInspectable> toast;
  hr = toast_factory->vtbl->CreateToastNotification(
      toast_factory.Get(), xml_doc.Get(), toast.AddressOf());
  if (FAILED(hr) || !toast.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("CreateToastNotification", hr));
  }

  ComPtr<CeaIToastNotificationManagerStatics> mgr;
  hr = api.ro_get_factory(
      h_mgr_class.Get(), kIidIToastNotificationManagerStatics,
      reinterpret_cast<void**>(mgr.AddressOf()));
  if (FAILED(hr) || !mgr.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("GetFactory(ToastNotificationManager)", hr));
  }

  ComPtr<CeaIInspectable> notifier_raw;
  hr = mgr->vtbl->CreateToastNotifierWithId(
      mgr.Get(), h_aumid.Get(), notifier_raw.AddressOf());
  if (FAILED(hr) || !notifier_raw.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("CreateToastNotifierWithId", hr));
  }

  ComPtr<CeaIToastNotifier> notifier;
  hr = notifier_raw->vtbl->QueryInterface(
      notifier_raw.Get(), kIidIToastNotifier,
      reinterpret_cast<void**>(notifier.AddressOf()));
  if (FAILED(hr) || !notifier.Get()) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("QI(IToastNotifier)", hr));
  }

  hr = notifier->vtbl->Show(notifier.Get(), toast.Get());
  for (int attempt = 0; FAILED(hr) && attempt < 3; ++attempt) {
    // A newly registered AUMID can reject the first Show until the shell has
    // indexed the shortcut; rebuild the notifier after each shell refresh.
    ::Sleep(250 * (attempt + 1));
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
    notifier.Reset();
    notifier_raw.Reset();
    hr = mgr->vtbl->CreateToastNotifierWithId(
        mgr.Get(), h_aumid.Get(), notifier_raw.AddressOf());
    if (FAILED(hr) || !notifier_raw.Get()) break;
    hr = notifier_raw->vtbl->QueryInterface(
        notifier_raw.Get(), kIidIToastNotifier,
        reinterpret_cast<void**>(notifier.AddressOf()));
    if (FAILED(hr) || !notifier.Get()) break;
    hr = notifier->vtbl->Show(notifier.Get(), toast.Get());
  }
  if (FAILED(hr)) {
    cleanup_init();
    return Status::Error(keys::kLogErrorToastUnavailable,
                         HrDetail("ToastNotifier.Show", hr));
  }

  notifier.Reset();
  notifier_raw.Reset();
  mgr.Reset();
  toast.Reset();
  toast_factory.Reset();
  xml_io.Reset();
  xml_doc.Reset();
  cleanup_init();
  ScheduleUserIdentityCleanup();
  return Status::Ok();
}

Status ShowToast(const ToastContent& content, const LocaleTable& table,
                 const AppConfig& config, const OsVersion& version,
                 std::string* diagnostic) {
  WinRtToastBackend backend(version);
  if (!backend.IsAvailable()) {
    if (diagnostic) *diagnostic = "WinRT toast unavailable";
    return Status::Error(keys::kLogErrorToastUnavailable);
  }
  Status s = backend.Show(content, table, config);
  if (!s.ok && diagnostic) {
    *diagnostic = s.detail.empty() ? "WinRT toast failed" : s.detail;
  }
  return s;
}

}
}
