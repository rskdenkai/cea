#include "aumid_registry.h"

#include "icon_picker_win.h"
#include "ui_keys.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <shobjidl.h>

#include <cstdio>
#include <cwctype>
#include <string>
#include <vector>

namespace cea {

/*
 Public: Modern calls this after writing a registration to nudge the shell
 before creating the toast notifier.
*/
void NotifyIdentityChanged() {
  /*
   The notification platform reads AppUserModelId registrations asynchronously;
   SHChangeNotify plus a short settle time makes a new id usable on first show.
  */
  ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  ::Sleep(250);
  ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
}

namespace {

bool SetStringValue(HKEY key, const wchar_t* name, const std::wstring& value) {
  if (value.empty()) {
    const LONG removed = ::RegDeleteValueW(key, name);
    return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND;
  }
  const LONG result = ::RegSetValueExW(
      key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
      static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  return result == ERROR_SUCCESS;
}

std::wstring g_last_identity_signature;

// Windows caches AppUserModelId display names/icons; nudge the shell and wait once when they change.
void RefreshIdentityCache(const std::wstring& signature) {
  if (signature == g_last_identity_signature) return;
  g_last_identity_signature = signature;
  NotifyIdentityChanged();
}

bool FileExists(const std::wstring& path) {
  const DWORD attr = ::GetFileAttributesW(path.c_str());
  return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring NormalizePath(const std::wstring& path) {
  if (path.empty()) return path;
  DWORD needed = ::GetFullPathNameW(path.c_str(), 0, 0, 0);
  if (needed == 0) return path;
  std::vector<wchar_t> buffer(needed + 1, L'\0');
  DWORD len = ::GetFullPathNameW(path.c_str(), needed + 1, &buffer[0], 0);
  if (len == 0 || len > needed) return path;
  return std::wstring(&buffer[0], len);
}

std::wstring LowerExtension(const std::wstring& path) {
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  const std::wstring::size_type dot = path.rfind(L'.');
  if (dot == std::wstring::npos ||
      (slash != std::wstring::npos && dot < slash)) {
    return std::wstring();
  }
  std::wstring ext = path.substr(dot);
  for (std::size_t i = 0; i < ext.size(); ++i) {
    ext[i] = static_cast<wchar_t>(std::towlower(ext[i]));
  }
  return ext;
}

std::wstring EnvDir(const wchar_t* name) {
  wchar_t buffer[MAX_PATH];
  const DWORD len = ::GetEnvironmentVariableW(name, buffer, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) return std::wstring();
  return std::wstring(buffer, len);
}

bool EnsureDirectory(const std::wstring& path) {
  if (path.empty()) return false;
  const DWORD attr = ::GetFileAttributesW(path.c_str());
  if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
    return true;
  }
  return ::CreateDirectoryW(path.c_str(), 0) != 0 ||
         ::GetLastError() == ERROR_ALREADY_EXISTS;
}

std::wstring IconCacheDirectory() {
  std::wstring base = EnvDir(L"LOCALAPPDATA");
  if (base.empty()) base = EnvDir(L"TEMP");
  if (base.empty()) return std::wstring();
  const std::wstring app_dir = base + L"\\CrazyErrorAsseter";
  const std::wstring icon_dir = app_dir + L"\\icons";
  if (!EnsureDirectory(app_dir) || !EnsureDirectory(icon_dir)) {
    return std::wstring();
  }
  return icon_dir;
}

std::wstring HashPathHex(const std::wstring& text) {
  unsigned long long hash = 14695981039346656037ULL;
  for (std::size_t i = 0; i < text.size(); ++i) {
    hash ^= static_cast<unsigned long long>(text[i]);
    hash *= 1099511628211ULL;
  }
  wchar_t buf[32];
  ::wsprintfW(buf, L"%08lX%08lX",
              static_cast<unsigned long>((hash >> 32) & 0xFFFFFFFFUL),
              static_cast<unsigned long>(hash & 0xFFFFFFFFUL));
  return std::wstring(buf);
}

#pragma pack(push, 1)
struct IcoDir {
  WORD reserved;
  WORD type;
  WORD count;
};

struct IcoDirEntry {
  BYTE width;
  BYTE height;
  BYTE color_count;
  BYTE reserved;
  WORD planes;
  WORD bit_count;
  DWORD bytes_in_res;
  DWORD image_offset;
};
#pragma pack(pop)

bool ExtractExeIconToIco(const std::wstring& exe_path, int icon_index,
                         std::wstring* out_ico_path) {
  const std::wstring cache_dir = IconCacheDirectory();
  if (cache_dir.empty()) return false;

  const std::wstring ico_path =
      cache_dir + L"\\" + HashPathHex(exe_path + L"|" +
          std::to_wstring(static_cast<long long>(icon_index))) + L".ico";

  HICON icon = 0;
  if (::ExtractIconExW(exe_path.c_str(), icon_index, &icon, 0, 1) == 0 || !icon) {
    return false;
  }

  ICONINFO info;
  ZeroMemory(&info, sizeof(info));
  if (!::GetIconInfo(icon, &info)) {
    ::DestroyIcon(icon);
    return false;
  }

  BITMAP color_bm;
  ZeroMemory(&color_bm, sizeof(color_bm));
  bool ok = false;
  if (info.hbmColor &&
      ::GetObjectW(info.hbmColor, sizeof(color_bm), &color_bm) != 0 &&
      color_bm.bmWidth > 0 && color_bm.bmHeight > 0 &&
      color_bm.bmWidth <= 256 && color_bm.bmHeight <= 256) {
    const int width = color_bm.bmWidth;
    const int height = color_bm.bmHeight;
    const DWORD color_size = static_cast<DWORD>(width * height * 4);
    const DWORD mask_stride = static_cast<DWORD>(((width + 31) / 32) * 4);
    const DWORD mask_size = mask_stride * static_cast<DWORD>(height);

    std::vector<BYTE> color_bits(color_size, 0);
    std::vector<BYTE> mask_bits(mask_size, 0);

    HDC dc = ::GetDC(0);
    if (dc) {
      BITMAPINFO color_bi;
      ZeroMemory(&color_bi, sizeof(color_bi));
      color_bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      color_bi.bmiHeader.biWidth = width;
      color_bi.bmiHeader.biHeight = height;
      color_bi.bmiHeader.biPlanes = 1;
      color_bi.bmiHeader.biBitCount = 32;
      color_bi.bmiHeader.biCompression = BI_RGB;

      const int color_rows = ::GetDIBits(dc, info.hbmColor, 0,
                                         static_cast<UINT>(height),
                                         &color_bits[0], &color_bi,
                                         DIB_RGB_COLORS);

      int mask_rows = height;
      if (info.hbmMask) {
        struct {
          BITMAPINFOHEADER header;
          RGBQUAD colors[2];
        } mask_bi;
        ZeroMemory(&mask_bi, sizeof(mask_bi));
        mask_bi.header.biSize = sizeof(BITMAPINFOHEADER);
        mask_bi.header.biWidth = width;
        mask_bi.header.biHeight = height;
        mask_bi.header.biPlanes = 1;
        mask_bi.header.biBitCount = 1;
        mask_bi.header.biCompression = BI_RGB;
        mask_rows = ::GetDIBits(
            dc, info.hbmMask, 0, static_cast<UINT>(height), &mask_bits[0],
            reinterpret_cast<BITMAPINFO*>(&mask_bi), DIB_RGB_COLORS);
      }
      ::ReleaseDC(0, dc);

      if (color_rows == height && mask_rows == height) {
        BITMAPINFOHEADER ico_header;
        ZeroMemory(&ico_header, sizeof(ico_header));
        ico_header.biSize = sizeof(BITMAPINFOHEADER);
        ico_header.biWidth = width;
        ico_header.biHeight = height * 2;
        ico_header.biPlanes = 1;
        ico_header.biBitCount = 32;
        ico_header.biCompression = BI_RGB;
        ico_header.biSizeImage = color_size + mask_size;

        IcoDir dir;
        dir.reserved = 0;
        dir.type = 1;
        dir.count = 1;

        IcoDirEntry entry;
        entry.width = static_cast<BYTE>(width >= 256 ? 0 : width);
        entry.height = static_cast<BYTE>(height >= 256 ? 0 : height);
        entry.color_count = 0;
        entry.reserved = 0;
        entry.planes = 1;
        entry.bit_count = 32;
        entry.bytes_in_res =
            static_cast<DWORD>(sizeof(BITMAPINFOHEADER)) + color_size +
            mask_size;
        entry.image_offset =
            static_cast<DWORD>(sizeof(IcoDir) + sizeof(IcoDirEntry));

        HANDLE file = ::CreateFileW(ico_path.c_str(), GENERIC_WRITE, 0, 0,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (file != INVALID_HANDLE_VALUE) {
          DWORD written = 0;
          ok = ::WriteFile(file, &dir, sizeof(dir), &written, 0) != 0 &&
               ::WriteFile(file, &entry, sizeof(entry), &written, 0) != 0 &&
               ::WriteFile(file, &ico_header, sizeof(ico_header), &written,
                           0) != 0 &&
               ::WriteFile(file, &color_bits[0], color_size, &written, 0) !=
                   0 &&
               ::WriteFile(file, &mask_bits[0], mask_size, &written, 0) != 0;
          ::CloseHandle(file);
        }
      }
    }
  }

  if (info.hbmColor) ::DeleteObject(info.hbmColor);
  if (info.hbmMask) ::DeleteObject(info.hbmMask);
  ::DestroyIcon(icon);

  if (ok && out_ico_path) *out_ico_path = ico_path;
  return ok;
}

// Vista+ accepts PNG-compressed ICO entries; Appx logos ship as PNG files.
bool WrapPngAsIco(const std::wstring& png_path, std::wstring* out_ico_path) {
  const std::wstring cache_dir = IconCacheDirectory();
  if (cache_dir.empty()) return false;
  const std::wstring ico_path =
      cache_dir + L"\\" + HashPathHex(png_path) + L".ico";
  HANDLE source = ::CreateFileW(png_path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (source == INVALID_HANDLE_VALUE) return false;
  const DWORD size = ::GetFileSize(source, 0);
  if (size < 32 || size > 4 * 1024 * 1024) {
    ::CloseHandle(source);
    return false;
  }
  std::vector<BYTE> png(size, 0);
  DWORD read = 0;
  const bool loaded = ::ReadFile(source, &png[0], size, &read, 0) != FALSE &&
                      read == size;
  ::CloseHandle(source);
  if (!loaded || png[0] != 0x89 || png[1] != 'P' || png[2] != 'N' ||
      png[3] != 'G') return false;
  const DWORD width = (static_cast<DWORD>(png[16]) << 24) |
                      (static_cast<DWORD>(png[17]) << 16) |
                      (static_cast<DWORD>(png[18]) << 8) | png[19];
  const DWORD height = (static_cast<DWORD>(png[20]) << 24) |
                       (static_cast<DWORD>(png[21]) << 16) |
                       (static_cast<DWORD>(png[22]) << 8) | png[23];
  IcoDir dir;
  dir.reserved = 0;
  dir.type = 1;
  dir.count = 1;
  IcoDirEntry entry;
  ZeroMemory(&entry, sizeof(entry));
  entry.width = static_cast<BYTE>(width >= 256 ? 0 : width);
  entry.height = static_cast<BYTE>(height >= 256 ? 0 : height);
  entry.planes = 1;
  entry.bit_count = 32;
  entry.bytes_in_res = size;
  entry.image_offset = sizeof(IcoDir) + sizeof(IcoDirEntry);
  HANDLE file = ::CreateFileW(ico_path.c_str(), GENERIC_WRITE, 0, 0,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  bool ok = ::WriteFile(file, &dir, sizeof(dir), &written, 0) != 0 &&
            ::WriteFile(file, &entry, sizeof(entry), &written, 0) != 0 &&
            ::WriteFile(file, &png[0], size, &written, 0) != 0;
  ::CloseHandle(file);
  if (ok && out_ico_path) *out_ico_path = ico_path;
  return ok;
}

std::wstring ResolveIconUri(const std::wstring& raw_path) {
  if (raw_path.empty()) return std::wstring();
  std::string spec;
  int index = 0;
  ParseIconSpec(WideToUtf8(raw_path), &spec, &index);
  const std::wstring full = NormalizePath(Utf8ToWide(spec));
  const std::wstring ext = LowerExtension(full);
  if (FileExists(full)) {
    std::wstring extracted;
    if ((ext == L".exe" || ext == L".dll") &&
        ExtractExeIconToIco(full, index, &extracted)) return extracted;
    if (ext == L".png" && WrapPngAsIco(full, &extracted)) return extracted;
  }
  return full;
}

}

const char* const kCaptureNotificationAumid = "CrazyErrorAsseterReg.Notify";
const char* const kUserAumidPrefix = "CrazyErrorAsseter.";

std::string ClampAumid(const std::string& value) {
  std::string id = value;
  if (id.size() > kMaxAumidLength) id.resize(kMaxAumidLength);
  for (std::size_t i = 0; i < id.size(); ++i) {
    if (id[i] == ' ' || id[i] == '\t' || id[i] == '\r' || id[i] == '\n')
      id[i] = '_';
  }
  return id;
}

std::string NormalizeUserAumid(const std::string& value) {
  std::string id = value;
  const std::string::size_type start = id.find_first_not_of(" \t\r\n");
  if (start != std::string::npos) id = id.substr(start);
  while (!id.empty() && (id[id.size() - 1] == ' ' ||
                         id[id.size() - 1] == '\t' ||
                         id[id.size() - 1] == '\r' ||
                         id[id.size() - 1] == '\n')) id.erase(id.size() - 1);
  if (id.compare(0, 18, kUserAumidPrefix) == 0) {
    const std::string leaf = id.substr(18);
    return ClampAumid(leaf.empty() ? std::string(kUserAumidPrefix) + "App" : id);
  }
  if (id.compare(0, 4, "CEA.") == 0) {
    const std::string leaf = id.substr(4);
    return ClampAumid(std::string(kUserAumidPrefix) +
                      (leaf.empty() ? "App" : leaf));
  }
  if (id.empty()) return std::string();
  /*
   Packaged apps own their "FamilyName!App" identity; the shell resolves their
   icon from the package manifest, so do not rename it into CEA's namespace.
  */
  if (id.find('!') != std::string::npos &&
      id.compare(0, std::string(kCaptureNotificationAumid).size(),
                 kCaptureNotificationAumid) != 0) return ClampAumid(id);
  return ClampAumid(std::string(kUserAumidPrefix) + id);
}

std::string NormalizeAumid(const std::string& value) {
  std::string id = value;
  const std::string::size_type start = id.find_first_not_of(" \t\r\n");
  if (start != std::string::npos) id = id.substr(start);
  if (id == kCaptureNotificationAumid) return id;
  return NormalizeUserAumid(id);
}

unsigned int UnregisterUserAppIdentities(std::string* diagnostic) {
  HKEY root = 0;
  const LONG opened = ::RegOpenKeyExW(
      HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId", 0,
      KEY_READ | KEY_WRITE, &root);
  if (opened != ERROR_SUCCESS) return 0;
  std::vector<std::wstring> stale;
  DWORD index = 0;
  for (;;) {
    wchar_t name[256] = {0};
    DWORD size = 256;
    const LONG result = ::RegEnumKeyExW(root, index++, name, &size, 0, 0, 0, 0);
    if (result == ERROR_NO_MORE_ITEMS) break;
    if (result != ERROR_SUCCESS) break;
    if (::_wcsnicmp(name, L"CrazyErrorAsseter.", 18) == 0 ||
        ::_wcsnicmp(name, L"CEA.", 4) == 0) {
      stale.push_back(name);
    }
  }
  unsigned int removed = 0;
  for (std::size_t i = 0; i < stale.size(); ++i) {
    if (::RegDeleteKeyW(root, stale[i].c_str()) == ERROR_SUCCESS) ++removed;
  }
  ::RegCloseKey(root);
  g_last_identity_signature.clear();
  if (removed) ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  if (diagnostic) {
    *diagnostic = "removed " + std::to_string(removed) +
                  " CrazyErrorAsseter.* ids";
  }
  return removed;
}

std::string NextUserToastAumid() {
  static unsigned int sequence = 0;
  HKEY root = 0;
  const bool have_root = ::RegOpenKeyExW(
      HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId", 0,
      KEY_READ, &root) == ERROR_SUCCESS;
  std::string id;
  for (unsigned int attempt = 0; attempt < 256; ++attempt) {
    ++sequence;
    id = std::string(kUserAumidPrefix) + "toast" + std::to_string(sequence);
    if (!have_root) break;
    HKEY probe = 0;
    const LONG opened = ::RegOpenKeyExW(root, Utf8ToWide(id).c_str(), 0,
                                        KEY_READ, &probe);
    if (opened == ERROR_SUCCESS) {
      ::RegCloseKey(probe);
      continue;
    }
    break;
  }
  if (have_root) ::RegCloseKey(root);
  return id;
}

DWORD WINAPI IdentityCleanupThread(void*) {
  ::Sleep(5000);
  UnregisterUserAppIdentities(0);
  ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, 0, 0);
  return 0;
}

void ScheduleUserIdentityCleanup() {
  HANDLE thread = ::CreateThread(0, 0, IdentityCleanupThread, 0, 0, 0);
  if (thread) ::CloseHandle(thread);
}

// Win8.x desktop toasts need a Start shortcut carrying PKEY_AppUserModel_ID; GUIDs are local to avoid uuid.lib.
const GUID kClsidShellLink = {
    0x00021401, 0x0000, 0x0000,
    {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
const IID kIidShellLinkW = {
    0x000214F9, 0x0000, 0x0000,
    {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
const IID kIidPersistFile = {
    0x0000010B, 0x0000, 0x0000,
    {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
// GUIDs are defined locally to avoid a uuid.lib / libuuid dependency.
const IID kIidPropertyStore = {
    0x886D8EEB, 0x8CF2, 0x4446,
    {0x8D, 0x02, 0xCD, 0xBA, 0x1D, 0xBD, 0xCF, 0x99}};
struct CeaPropertyKey {
  GUID fmtid;
  DWORD pid;
};
// PKEY_AppUserModel_ID = {9F4C2855-...}, pid 5.
const CeaPropertyKey kKeyAppUserId = {
    {0x9F4C2855, 0x9F79, 0x4B39,
     {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

Status RegisterIdentityAt(const std::string& aumid,
                          const ToastRegions& regions,
                          std::string* diagnostic);

Status RegisterAppIdentity(const ToastRegions& regions,
                           std::string* diagnostic) {
  return RegisterIdentityAt(NormalizeUserAumid(regions.aumid), regions,
                            diagnostic);
}

Status RegisterCaptureNotificationIdentity(const ToastRegions& regions,
                                           std::string* diagnostic) {
  return RegisterIdentityAt(kCaptureNotificationAumid, regions, diagnostic);
}

Status RegisterIdentityAt(const std::string& aumid,
                          const ToastRegions& regions,
                          std::string* diagnostic) {
  if (aumid.empty()) {
    if (diagnostic) *diagnostic = "empty app identity";
    return Status::Error(keys::kLogErrorAumid, std::string("app identity"));
  }
  /*
   A packaged app identity already resolves its icon and display name from the
   package manifest; writing an HKCU override would replace it with CEA's icon.
  */
  if (aumid.find('!') != std::string::npos) return Status::Ok();
  const std::wstring key_path =
      L"Software\\Classes\\AppUserModelId\\" + Utf8ToWide(aumid);
  HKEY key = 0;
  DWORD disposition = 0;
  const LONG opened = ::RegCreateKeyExW(HKEY_CURRENT_USER, key_path.c_str(), 0,
                                        0, REG_OPTION_NON_VOLATILE, KEY_WRITE,
                                        0, &key, &disposition);
  if (opened != ERROR_SUCCESS) {
    if (diagnostic) *diagnostic = "RegCreateKeyExW failed";
    return Status::Error(keys::kLogErrorAumid, WideToUtf8(key_path));
  }
  const std::wstring icon_uri = ResolveIconUri(Utf8ToWide(regions.app_icon));
  const std::wstring display = Utf8ToWide(regions.source);
  bool ok = SetStringValue(key, L"DisplayName", display);
  ok = SetStringValue(key, L"IconUri", icon_uri) && ok;
  ::RegCloseKey(key);
  if (!ok) {
    if (diagnostic) *diagnostic = "RegSetValueExW failed";
    return Status::Error(keys::kLogErrorAumid, WideToUtf8(key_path));
  }
  RefreshIdentityCache(key_path + L"|" + display + L"|" + icon_uri);
  return Status::Ok();
}


std::string ResolveToastIconPath(const std::string& raw_path) {
  return WideToUtf8(ResolveIconUri(Utf8ToWide(raw_path)));
}

Status RegisterToastShortcut(const std::string& aumid,
                             const std::string& display_name,
                             const std::string& icon_path,
                             std::string* diagnostic) {
  if (diagnostic) diagnostic->clear();
  const std::wstring id = Utf8ToWide(NormalizeUserAumid(aumid));
  if (id.empty()) {
    if (diagnostic) *diagnostic = "empty AppUserModelID";
    return Status::Error(keys::kLogErrorAumid, std::string("AppUserModelID"));
  }
  wchar_t programs[MAX_PATH] = {0};
  if (FAILED(::SHGetFolderPathW(0, CSIDL_PROGRAMS, 0, SHGFP_TYPE_CURRENT,
                                programs))) {
    if (diagnostic) *diagnostic = "SHGetFolderPathW(CSIDL_PROGRAMS) failed";
    return Status::Error(keys::kLogErrorAumid, std::string("Start Menu"));
  }
  const std::wstring name = Utf8ToWide(
      display_name.empty() ? std::string(keys::kAppBrand) : display_name);
  const std::wstring link = std::wstring(programs) + L"\\" + name + L".lnk";
  wchar_t module[MAX_PATH] = {0};
  const DWORD length = ::GetModuleFileNameW(0, module, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    if (diagnostic) *diagnostic = "GetModuleFileNameW failed";
    return Status::Error(keys::kLogErrorAumid, std::string("exe path"));
  }
  const HRESULT co = ::CoInitializeEx(0, COINIT_APARTMENTTHREADED);
  const bool need_uninit = SUCCEEDED(co);
  if (FAILED(co) && co != RPC_E_CHANGED_MODE) {
    if (diagnostic) *diagnostic = "CoInitializeEx failed";
    return Status::Error(keys::kLogErrorAumid, std::string("COM"));
  }
  Status result = Status::Ok();
  IShellLinkW* shell = 0;
  HRESULT hr = ::CoCreateInstance(kClsidShellLink, 0, CLSCTX_INPROC_SERVER,
                                  kIidShellLinkW,
                                  reinterpret_cast<void**>(&shell));
  if (FAILED(hr) || !shell) {
    if (diagnostic) *diagnostic = "CoCreateInstance(ShellLink) failed";
    result = Status::Error(keys::kLogErrorAumid, std::string("ShellLink"));
  } else {
    shell->SetPath(module);
    shell->SetDescription(name.c_str());
    if (!icon_path.empty()) {
      shell->SetIconLocation(Utf8ToWide(icon_path).c_str(), 0);
    }
    IPersistFile* persist = 0;
    IPropertyStore* store = 0;
    hr = shell->QueryInterface(kIidPropertyStore,
                               reinterpret_cast<void**>(&store));
    if (SUCCEEDED(hr) && store) {
      PROPVARIANT value;
      ZeroMemory(&value, sizeof(value));
      value.vt = VT_LPWSTR;
      value.pwszVal = const_cast<wchar_t*>(id.c_str());
      hr = store->SetValue(reinterpret_cast<const PROPERTYKEY&>(kKeyAppUserId),
                           value);
      if (SUCCEEDED(hr)) hr = store->Commit();
      if (FAILED(hr)) {
        if (diagnostic) *diagnostic = "IPropertyStore(AppUserModel_ID) failed";
        result = Status::Error(keys::kLogErrorAumid,
                               std::string("AppUserModel_ID"));
      }
      store->Release();
    } else {
      if (diagnostic) *diagnostic = "IPropertyStore unavailable";
      result = Status::Error(keys::kLogErrorAumid,
                             std::string("IPropertyStore"));
    }
    if (result.ok) {
      hr = shell->QueryInterface(kIidPersistFile,
                                 reinterpret_cast<void**>(&persist));
      if (SUCCEEDED(hr) && persist) {
        hr = persist->Save(link.c_str(), TRUE);
        persist->Release();
      }
      if (FAILED(hr) || !persist) {
        if (diagnostic) *diagnostic = "IPersistFile::Save failed";
        result = Status::Error(keys::kLogErrorAumid, WideToUtf8(link));
      }
    }
    shell->Release();
  }
  if (need_uninit) ::CoUninitialize();
  return result;
}

}
