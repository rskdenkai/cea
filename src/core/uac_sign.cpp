#include "uac_sign.h"

#include "app_paths.h"
#include "diag_log.h"
#include "dynamic_library.h"
#include "embedded_assets.h"
#include "icon_picker_win.h"
#include "single_instance.h"
#include "text_io.h"
#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <string>
#include <vector>

namespace cea {

void CleanupUacCertificates();

namespace {

/* A blocked prompt owns the signing certificate until consent.exe closes.
   The deferred cleanup thread must not pull it out from under AppInfo. */
volatile long g_uac_prompt_active = 0;

const wchar_t kProvider[] = L"Microsoft Enhanced RSA and AES Cryptographic Provider";
const DWORD kRtVersion = 16;
const DWORD kRtManifest = 24;
/*
 Vista/7/10/11 read the embedded manifest and show the consent UI with the
 custom FileDescription, icon and Authenticode publisher. Keep the original
 resource size: some loaders resolve the SxS context from that size.
*/
const char* const kRequireAdminManifest =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n"
    "  <assemblyIdentity version=\"1.0.0.0\" name=\"CEA.UAC.Sample\"/>\r\n"
    "  <compatibility xmlns=\"urn:schemas-microsoft-com:compatibility.v1\">\r\n"
    "    <application>\r\n"
    "      <supportedOS Id=\"{e2011457-1546-43c5-a5fe-008deee3d3f0}\"/>\r\n"
    "      <supportedOS Id=\"{35138b9a-5d96-4fbd-8e2d-a2440225f93a}\"/>\r\n"
    "      <supportedOS Id=\"{4a2f28e3-53b9-4441-ba9c-d69d4a4a6e38}\"/>\r\n"
    "      <supportedOS Id=\"{1f676c76-80e1-4239-95bb-83d0f6d0da78}\"/>\r\n"
    "      <supportedOS Id=\"{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}\"/>\r\n"
    "    </application>\r\n"
    "  </compatibility>\r\n"
    "  <trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\">\r\n"
    "    <security>\r\n"
    "      <requestedPrivileges>\r\n"
    "        <requestedExecutionLevel level=\"requireAdministrator\" uiAccess=\"false\"/>\r\n"
    "      </requestedPrivileges>\r\n"
    "    </security>\r\n"
    "  </trustInfo>\r\n"
    "  <dependency>\r\n"
    "    <dependentAssembly>\r\n"
    "      <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\r\n"
    "    </dependentAssembly>\r\n"
    "  </dependency>\r\n"
    "</assembly>\r\n";
// Guarded by _WIN32_WINNT in wincrypt.h; core targets the Win2000 API level.
const DWORD kProvRsaAes = 24;
const ALG_ID kCalgSha256 = 0x800C;
const DWORD kRtIcon = 3;
const DWORD kRtGroupIcon = 14;
const wchar_t kCertMarker[] = L"CEA UAC Temporary Signing";
const wchar_t kCertContainer[] = L"CEA-UAC-Signing";

struct SignerFileInfo { DWORD cbSize; LPCWSTR pwszFileName; HANDLE hFile; };
struct SignerSubjectInfo {
  DWORD cbSize; DWORD* pdwIndex; DWORD dwSubjectChoice;
  union { SignerFileInfo* pSignerFileInfo; void* pSignerBlobInfo; };
};
struct SignerCertStoreInfo {
  DWORD cbSize; PCCERT_CONTEXT pCertContext; HCERTSTORE hCertStore;
  LPCWSTR pwszSpcFile; LPCWSTR pwszPvkFile;
};
struct SignerCert {
  DWORD cbSize; DWORD dwCertChoice;
  union { LPCWSTR pwszSpcFile; SignerCertStoreInfo* pCertStoreInfo;
          LPCWSTR pwszPvkFile; };
  HCRYPTPROV hCryptProvider; DWORD dwFlags;
};
struct SignerSignatureInfo {
  DWORD cbSize; ALG_ID algidHash; DWORD dwAttrChoice; void* pAttrAuthcode;
  PCRYPT_ATTRIBUTES psAuthenticated; PCRYPT_ATTRIBUTES psUnauthenticated;
};
typedef HRESULT(WINAPI* FnSignerSignEx)(DWORD, SignerSubjectInfo*, SignerCert*,
                                        SignerSignatureInfo*, void*, LPCWSTR,
                                        void*, void*, void*);

typedef PCCERT_CONTEXT(WINAPI* FnCertCreateSelfSignCertificate)(
    HCRYPTPROV_OR_NCRYPT_KEY_HANDLE, PCERT_NAME_BLOB, DWORD,
    PCRYPT_KEY_PROV_INFO, PCRYPT_ALGORITHM_IDENTIFIER, PSYSTEMTIME,
    PSYSTEMTIME, PCERT_EXTENSIONS);
typedef BOOL(WINAPI* FnCertStrToNameW)(DWORD, LPCWSTR, DWORD, void*, BYTE*,
                                       DWORD*, LPCWSTR*);
typedef BOOL(WINAPI* FnCryptEncodeObject)(DWORD, LPCSTR, const void*, BYTE*,
                                          DWORD*);
typedef BOOL(WINAPI* FnCertSetCertificateContextProperty)(PCCERT_CONTEXT, DWORD,
                                                          DWORD, const void*);
typedef BOOL(WINAPI* FnCertFreeCertificateContext)(PCCERT_CONTEXT);
typedef HCERTSTORE(WINAPI* FnCertOpenStore)(LPCSTR, DWORD, HCRYPTPROV_LEGACY,
                                            DWORD, const void*);
typedef BOOL(WINAPI* FnCertAddCertificateContextToStore)(HCERTSTORE,
                                                         PCCERT_CONTEXT, DWORD,
                                                         PCCERT_CONTEXT*);
typedef BOOL(WINAPI* FnCertCloseStore)(HCERTSTORE, DWORD);
typedef BOOL(WINAPI* FnCryptAcquireContextW)(HCRYPTPROV*, LPCWSTR, LPCWSTR,
                                             DWORD, DWORD);
typedef BOOL(WINAPI* FnCryptReleaseContext)(HCRYPTPROV, DWORD);
typedef BOOL(WINAPI* FnImageEnumerateCertificates)(HANDLE, WORD, DWORD*, DWORD*,
                                                   DWORD);
typedef BOOL(WINAPI* FnImageRemoveCertificate)(HANDLE, DWORD);
typedef PCCERT_CONTEXT(WINAPI* FnCertEnumCertificatesInStore)(HCERTSTORE,
                                                              PCCERT_CONTEXT);
typedef BOOL(WINAPI* FnCertDeleteCertificateFromStore)(PCCERT_CONTEXT);
typedef PCCERT_CONTEXT(WINAPI* FnCertDuplicateCertificateContext)(PCCERT_CONTEXT);
typedef DWORD(WINAPI* FnCertNameToStrW)(DWORD, PCERT_NAME_BLOB, DWORD, LPWSTR,
                                        DWORD);
typedef BOOL(WINAPI* FnOpenProcessToken)(HANDLE, DWORD, HANDLE*);
typedef BOOL(WINAPI* FnGetTokenInformation)(HANDLE, DWORD, void*, DWORD,
                                            DWORD*);

struct CertContext {
  PCCERT_CONTEXT cert;
  HCRYPTPROV prov;
  DynamicLibrary crypt32;
  DynamicLibrary advapi32;
  std::wstring container;
  CertContext() : cert(0), prov(0) {}
};

bool FileExists(const std::wstring& path) {
  return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring Parent(const std::wstring& path) {
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring Join(const std::wstring& dir, const std::wstring& leaf) {
  if (dir.empty()) return leaf;
  const wchar_t last = dir[dir.size() - 1];
  return dir + (last == L'\\' || last == L'/' ? L"" : L"\\") + leaf;
}

std::wstring FindTemplate() {
  wchar_t buffer[MAX_PATH] = {0};
  const DWORD length = ::GetModuleFileNameW(0, buffer, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return std::wstring();
  std::wstring dir = Parent(std::wstring(buffer, length));
  for (int depth = 0; depth < 7 && !dir.empty(); ++depth) {
    const std::wstring candidate = Join(dir, L"CEA.exe");
    if (FileExists(candidate)) return candidate;
    const std::wstring up = Parent(dir);
    if (up == dir) break;
    dir = up;
  }
  return std::wstring();
}

void SetErr(std::string* out, const std::string& text) {
  if (out) *out = text;
}

class CertLock {
 public:
  CertLock() : handle_(::CreateMutexW(0, FALSE, L"Local\\CEA_UAC_CertLock")) {
    if (handle_) ::WaitForSingleObject(handle_, INFINITE);
    DiagLogf("CERT", "lock acquired handle=%p", handle_);
  }
  ~CertLock() {
    DiagLogf("CERT", "lock released");
    if (handle_) { ::ReleaseMutex(handle_); ::CloseHandle(handle_); }
  }
 private:
  HANDLE handle_;
};

bool StripSignature(const std::wstring& path) {
  DynamicLibrary imagehlp;
  if (!imagehlp.Open("imagehlp.dll")) return false;
  FnImageEnumerateCertificates enumerate =
      imagehlp.ProcAs<FnImageEnumerateCertificates>("ImageEnumerateCertificates");
  FnImageRemoveCertificate remove =
      imagehlp.ProcAs<FnImageRemoveCertificate>("ImageRemoveCertificate");
  if (!enumerate || !remove) return false;
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD count = 0;
  const BOOL listed = enumerate(file, 0, &count, 0, 0);
  if (listed && count > 0) {
    for (DWORD i = count; i > 0; --i) remove(file, i - 1);
  }
  ::CloseHandle(file);
  return true;
}

struct VersionWriter {
  std::vector<unsigned char> b;
  void U16(unsigned int v) {
    b.push_back(static_cast<unsigned char>(v & 0xFF));
    b.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
  }
  void U32(unsigned int v) {
    for (int i = 0; i < 4; ++i)
      b.push_back(static_cast<unsigned char>((v >> (8 * i)) & 0xFF));
  }
  void W(const std::wstring& s) {
    for (std::size_t i = 0; i < s.size(); ++i)
      U16(static_cast<unsigned short>(s[i]));
    U16(0);
  }
  void Align() { while (b.size() % 4) b.push_back(0); }
  std::size_t Begin(unsigned short value_len, unsigned short type,
                    const std::wstring& key) {
    Align();
    const std::size_t pos = b.size();
    U16(0); U16(value_len); U16(type); W(key); Align();
    return pos;
  }
  void End(std::size_t pos) {
    Align();
    const unsigned short len = static_cast<unsigned short>(b.size() - pos);
    b[pos] = static_cast<unsigned char>(len & 0xFF);
    b[pos + 1] = static_cast<unsigned char>((len >> 8) & 0xFF);
  }
  void Str(const std::wstring& key, const std::wstring& value) {
    const std::size_t pos = Begin(
        static_cast<unsigned short>(value.size() + 1), 1, key);
    W(value);
    End(pos);
  }
};

std::vector<unsigned char> VersionResource(const std::wstring& description,
                                           const std::wstring& publisher,
                                           const std::wstring& version,
                                           const std::wstring& file_name,
                                           WORD language) {
  wchar_t table_key[9] = {0};
  ::wsprintfW(table_key, L"%04x04b0", static_cast<unsigned int>(language));
  VersionWriter w;
  const std::size_t root = w.Begin(52, 0, L"VS_VERSION_INFO");
  w.U32(0xFEEF04BD); w.U32(0x00010000);
  w.U32(0x00010000); w.U32(0);
  w.U32(0x00010000); w.U32(0);
  w.U32(0x3F); w.U32(0); w.U32(0x40004); w.U32(1); w.U32(0);
  w.U32(0); w.U32(0);
  const std::size_t sfi = w.Begin(0, 1, L"StringFileInfo");
  const std::size_t table = w.Begin(0, 1, table_key);
  w.Str(L"CompanyName", publisher);
  w.Str(L"FileDescription", description);
  w.Str(L"FileVersion", version);
  w.Str(L"InternalName", file_name);
  w.Str(L"LegalCopyright", L"@rskdenkai");
  w.Str(L"OriginalFilename", file_name);
  w.Str(L"ProductName", description);
  w.Str(L"ProductVersion", version);
  w.End(table); w.End(sfi);
  const std::size_t vfi = w.Begin(0, 1, L"VarFileInfo");
  const std::size_t var = w.Begin(4, 0, L"Translation");
  w.U16(language); w.U16(1200);
  w.End(var); w.End(vfi); w.End(root);
  return w.b;
}

std::vector<unsigned char> Utf8Bytes(const std::string& text) {
  return std::vector<unsigned char>(text.begin(), text.end());
}

DWORD ReadU32(const std::vector<unsigned char>& b, std::size_t off) {
  if (off + 4 > b.size()) return 0;
  return static_cast<DWORD>(b[off]) | (static_cast<DWORD>(b[off+1]) << 8) |
         (static_cast<DWORD>(b[off+2]) << 16) |
         (static_cast<DWORD>(b[off+3]) << 24);
}

WORD ReadU16(const std::vector<unsigned char>& b, std::size_t off) {
  if (off + 2 > b.size()) return 0;
  return static_cast<WORD>(b[off] | (b[off+1] << 8));
}

void WriteU32(std::vector<unsigned char>& b, std::size_t off, DWORD value) {
  if (off + 4 > b.size()) return;
  for (int i = 0; i < 4; ++i) b[off+i] = static_cast<unsigned char>(value >> (8*i));
}

std::size_t ResourceDirEntry(const std::vector<unsigned char>& b,
                             std::size_t dir, DWORD id) {
  const WORD named = ReadU16(b, dir + 12);
  const WORD ids = ReadU16(b, dir + 14);
  for (WORD i = 0; i < ids; ++i) {
    const std::size_t entry = dir + 16 + (named + i) * 8;
    if (ReadU32(b, entry) == id) return entry;
  }
  return 0;
}

std::size_t FindNamedResourceDataEntry(const std::vector<unsigned char>& b,
                                       DWORD rsrc_ptr, DWORD type_id,
                                       DWORD name_id, WORD* language) {
  const std::size_t type_entry = ResourceDirEntry(b, rsrc_ptr, type_id);
  if (!type_entry || (ReadU32(b, type_entry + 4) & 0x80000000) == 0) return 0;
  const std::size_t names = rsrc_ptr +
      (ReadU32(b, type_entry + 4) & 0x7fffffff);
  const std::size_t name_entry = ResourceDirEntry(b, names, name_id);
  if (!name_entry || (ReadU32(b, name_entry + 4) & 0x80000000) == 0) return 0;
  const std::size_t langs = rsrc_ptr +
      (ReadU32(b, name_entry + 4) & 0x7fffffff);
  if (ReadU16(b, langs + 14) == 0) return 0;
  const std::size_t lang_entry = langs + 16 + ReadU16(b, langs + 12) * 8;
  if ((ReadU32(b, lang_entry + 4) & 0x80000000) != 0) return 0;
  if (language) *language = static_cast<WORD>(ReadU32(b, lang_entry));
  return rsrc_ptr + (ReadU32(b, lang_entry + 4) & 0x7fffffff);
}

std::size_t FindResourceDataEntry(const std::vector<unsigned char>& b,
                                  DWORD rsrc_ptr, DWORD type_id,
                                  WORD* language) {
  return FindNamedResourceDataEntry(b, rsrc_ptr, type_id, 1, language);
}

bool ReplaceNamedResourcePayload(std::vector<unsigned char>& b, DWORD rsrc_ptr,
                                 DWORD rsrc_va, DWORD type_id, DWORD name_id,
                                 const std::vector<unsigned char>& data) {
  const std::size_t data_entry =
      FindNamedResourceDataEntry(b, rsrc_ptr, type_id, name_id, 0);
  if (!data_entry) return false;
  const DWORD rva = ReadU32(b, data_entry);
  const DWORD old_size = ReadU32(b, data_entry + 4);
  if (data.size() > old_size || rva < rsrc_va) return false;
  const std::size_t off = rsrc_ptr + (rva - rsrc_va);
  if (off + old_size > b.size()) return false;
  for (std::size_t i = 0; i < data.size(); ++i) b[off + i] = data[i];
  for (std::size_t i = data.size(); i < old_size; ++i) b[off + i] = 0;
  WriteU32(b, data_entry + 4, static_cast<DWORD>(data.size()));
  return true;
}

bool ReplaceResourcePayload(std::vector<unsigned char>& b, DWORD rsrc_ptr,
                            DWORD rsrc_va, DWORD type_id,
                            const std::vector<unsigned char>& data) {
  return ReplaceNamedResourcePayload(b, rsrc_ptr, rsrc_va, type_id, 1, data);
}

/*
 Win7/8 resolve the activation context from the original resource size; changing
 that size makes the loader ignore the manifest. Keep the size and pad with XML
 whitespace so every Vista+ loader reads the same bytes as the original.
*/
bool ReplaceManifestPayload(std::vector<unsigned char>& b, DWORD rsrc_ptr,
                             DWORD rsrc_va,
                             const std::vector<unsigned char>& data) {
  const std::size_t data_entry =
      FindResourceDataEntry(b, rsrc_ptr, kRtManifest, 0);
  if (!data_entry) return false;
  const DWORD rva = ReadU32(b, data_entry);
  const DWORD old_size = ReadU32(b, data_entry + 4);
  if (data.size() > old_size || rva < rsrc_va) return false;
  const std::size_t off = rsrc_ptr + (rva - rsrc_va);
  if (off + old_size > b.size()) return false;
  for (std::size_t i = 0; i < data.size(); ++i) b[off + i] = data[i];
  for (std::size_t i = data.size(); i < old_size; ++i) b[off + i] = ' ';
  return true;
}

bool ApplyCustomIcon(std::vector<unsigned char>& pe, DWORD rsrc_ptr,
                     DWORD rsrc_va, const std::string& icon_spec) {
  std::vector<unsigned char> icon;
  if (!ReadIconSpecAsIco(icon_spec, &icon)) return false;
  if (icon.size() < 22 || ReadU16(icon, 0) != 0 ||
      ReadU16(icon, 2) != 1) return false;
  const WORD count = ReadU16(icon, 4);
  if (count == 0 || 6 + count * 16 > icon.size()) return false;
  const std::size_t icon_slot =
      FindNamedResourceDataEntry(pe, rsrc_ptr, kRtIcon, 7, 0);
  const std::size_t group_slot =
      FindNamedResourceDataEntry(pe, rsrc_ptr, kRtGroupIcon, 1, 0);
  if (!icon_slot || !group_slot) return false;
  const DWORD capacity = ReadU32(pe, icon_slot + 4);
  DWORD capacity_group = ReadU32(pe, group_slot + 4);
  int best = -1;
  DWORD best_area = 0;
  for (WORD i = 0; i < count; ++i) {
    const std::size_t e = 6 + static_cast<std::size_t>(i) * 16;
    const DWORD bytes = ReadU32(icon, e + 8);
    const DWORD offset = ReadU32(icon, e + 12);
    if (!bytes || bytes > capacity || offset + bytes > icon.size()) continue;
    const DWORD w = icon[e] ? icon[e] : 256;
    const DWORD h = icon[e + 1] ? icon[e + 1] : 256;
    if (w * h >= best_area) { best_area = w * h; best = i; }
  }
  if (best < 0 || capacity_group < 20) return false;
  const std::size_t e = 6 + static_cast<std::size_t>(best) * 16;
  const DWORD bytes = ReadU32(icon, e + 8);
  const DWORD offset = ReadU32(icon, e + 12);
  std::vector<unsigned char> image(icon.begin() + offset,
                                   icon.begin() + offset + bytes);
  std::vector<unsigned char> group(20, 0);
  group[2] = 1;
  group[4] = 1;
  for (int i = 0; i < 12; ++i) group[6 + i] = icon[e + i];
  group[18] = 7;
  return ReplaceNamedResourcePayload(pe, rsrc_ptr, rsrc_va, kRtIcon, 7, image) &&
         ReplaceNamedResourcePayload(pe, rsrc_ptr, rsrc_va, kRtGroupIcon, 1,
                                    group);
}

bool PatchResources(const std::wstring& path, const std::wstring& description,
                    const std::wstring& publisher,
                    const std::string& icon_spec, bool patch_manifest) {
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  const DWORD size = ::GetFileSize(file, 0);
  std::vector<unsigned char> bytes(size ? size : 1);
  DWORD read = 0;
  const bool loaded = size != 0 &&
      ::ReadFile(file, &bytes[0], size, &read, 0) != FALSE && read == size;
  ::CloseHandle(file);
  if (!loaded) return false;

  const DWORD pe = ReadU32(bytes, 0x3c);
  if (pe + 24 > bytes.size() ||
      ReadU32(bytes, pe) != 0x00004550) return false;
  const WORD sections = ReadU16(bytes, pe + 6);
  const WORD opt_size = ReadU16(bytes, pe + 20);
  const std::size_t opt = pe + 24;
  const WORD magic = ReadU16(bytes, opt);
  /* Win32VersionValue is a reserved, loader-ignored DWORD at the same offset
     in PE32 and PE32+. Stamping it lets the sample copy of CEA.exe recognise
     itself without a command-line flag that consent.exe would display. */
  if (opt + 56 > bytes.size()) return false;
  WriteU32(bytes, opt + 52, kUacSampleStamp);
  const std::size_t dir_table = opt + (magic == 0x20b ? 112 : 96);
  const DWORD rsrc_rva = ReadU32(bytes, dir_table + 16);
  const std::size_t table = opt + opt_size;
  DWORD rsrc_va = 0, rsrc_ptr = 0, rsrc_raw = 0;
  for (WORD i = 0; i < sections; ++i) {
    const std::size_t s = table + i * 40;
    if (s + 40 > bytes.size()) return false;
    const DWORD va = ReadU32(bytes, s + 12);
    const DWORD raw = ReadU32(bytes, s + 16);
    const DWORD ptr = ReadU32(bytes, s + 20);
    if (rsrc_rva >= va && rsrc_rva < va + raw) {
      rsrc_va = va; rsrc_raw = raw; rsrc_ptr = ptr;
      break;
    }
  }
  if (!rsrc_raw || rsrc_ptr + rsrc_raw > bytes.size()) return false;

  WORD version_lang = 0x0409;
  const std::size_t version_entry = FindResourceDataEntry(
      bytes, rsrc_ptr, kRtVersion, &version_lang);
  if (!version_entry) return false;
  const std::vector<unsigned char> ver = VersionResource(
      description, publisher, Utf8ToWide(EmbeddedVersion()), L"CEA.exe",
      version_lang);
  if (!ReplaceResourcePayload(bytes, rsrc_ptr, rsrc_va, kRtVersion, ver))
    return false;
  if (patch_manifest) {
    const std::vector<unsigned char> manifest = Utf8Bytes(kRequireAdminManifest);
    if (!ReplaceManifestPayload(bytes, rsrc_ptr, rsrc_va, manifest))
      return false;
  }
  if (!icon_spec.empty() &&
      !ApplyCustomIcon(bytes, rsrc_ptr, rsrc_va, icon_spec)) return false;
  file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool ok = ::WriteFile(file, &bytes[0], size, &written, 0) != FALSE &&
                  written == size;
  ::CloseHandle(file);
  return ok;
}

/*
 Win8/8.1 SxS activation contexts and the Program Compatibility Assistant
 handle a patched requireAdministrator manifest differently from every other
 Vista+ release. Those two versions use ShellExecuteEx("runas") instead.
*/
bool IsWin8Family() {
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
  const BOOL ok = ::GetVersionExW(&info);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
  return ok && info.dwMajorVersion == 6 &&
         (info.dwMinorVersion == 2 || info.dwMinorVersion == 3);
}

/*
 Read-only check for "User Account Control: Only elevate executables that are
 signed and validated" (ValidateAdminCodeSignatures). CEA never modifies UAC
 system policies; the red consent dialog is produced via TRUST_E_EXPLICIT_DISTRUST
 in the Disallowed certificate store.
*/
const wchar_t kSystemPolicyKey[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
const wchar_t kValidateSignatures[] = L"ValidateAdminCodeSignatures";

bool ReadSystemPolicyValue(const wchar_t* name, DWORD* value) {
  HKEY key = 0;
  if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, kSystemPolicyKey, 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
  DWORD data = 0, type = 0, size = sizeof(data);
  const LONG status = ::RegQueryValueExW(
      key, name, 0, &type, reinterpret_cast<LPBYTE>(&data), &size);
  ::RegCloseKey(key);
  if (status != ERROR_SUCCESS || type != REG_DWORD ||
      size != sizeof(data)) return false;
  *value = data;
  return true;
}

struct CeaProcessEntryW {
  DWORD dwSize, cntUsage, th32ProcessID;
  ULONG_PTR th32DefaultHeapID;
  DWORD th32ModuleID, cntThreads, th32ParentProcessID, pcPriClassBase, dwFlags;
  wchar_t szExeFile[260];
};

bool ConsentProcessVisible() {
  DynamicLibrary kernel;
  if (!kernel.Open("kernel32.dll")) return false;
  typedef HANDLE(WINAPI* FnSnapshot)(DWORD, DWORD);
  typedef BOOL(WINAPI* FnFirst)(HANDLE, CeaProcessEntryW*);
  typedef BOOL(WINAPI* FnNext)(HANDLE, CeaProcessEntryW*);
  FnSnapshot snapshot = kernel.ProcAs<FnSnapshot>("CreateToolhelp32Snapshot");
  FnFirst first = kernel.ProcAs<FnFirst>("Process32FirstW");
  FnNext next = kernel.ProcAs<FnNext>("Process32NextW");
  if (!snapshot || !first || !next) return false;
  HANDLE handle = snapshot(0x2, 0);
  if (handle == INVALID_HANDLE_VALUE) return false;
  CeaProcessEntryW entry;
  ZeroMemory(&entry, sizeof(entry));
  entry.dwSize = sizeof(entry);
  bool found = false;
  if (first(handle, &entry)) {
    do {
      if (::_wcsicmp(entry.szExeFile, L"consent.exe") == 0) {
        found = true;
        break;
      }
    } while (next(handle, &entry));
  }
  ::CloseHandle(handle);
  return found;
}

/*
 The blocked dialog's "program location" and "show more details" links resolve
 the sample path again, so the file and its certificate must survive as long as
 consent.exe is on screen. Only the launch thread deletes this sample.
*/
void WaitForConsentDismissed() {
  for (int i = 0; i < 600; ++i) {
    if (!ConsentProcessVisible()) return;
    ::Sleep(500);
  }
}

/* AppInfo reads the Disallowed stores while consent.exe paints the red
   dialog. Cleaning the certificate before it appears turns the refusal into
   a yellow consent prompt, so the blocked path waits for consent.exe first. */
bool WaitForConsentVisible() {
  for (int i = 0; i < 300; ++i) {
    if (ConsentProcessVisible()) return true;
    ::Sleep(50);
  }
  return false;
}

struct UacSampleLaunch {
  std::wstring path;
  std::wstring parameters;
  bool use_verb;
  bool blocked_prompt;
};

typedef BOOL(WINAPI* FnOpenProcessToken)(HANDLE, DWORD, HANDLE*);
typedef BOOL(WINAPI* FnDuplicateTokenEx)(HANDLE, DWORD, LPSECURITY_ATTRIBUTES,
                                         int, int, HANDLE*);
typedef BOOL(WINAPI* FnCreateProcessWithTokenW)(HANDLE, DWORD, LPCWSTR, LPWSTR,
                                                DWORD, LPVOID, LPCWSTR,
                                                LPSTARTUPINFOW,
                                                LPPROCESS_INFORMATION);

HANDLE MediumIntegrityToken() {
  HWND shell = ::GetShellWindow();
  if (!shell) return 0;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(shell, &pid);
  if (!pid) return 0;
  HANDLE shell_process = ::OpenProcess(0x0400 /* PROCESS_QUERY_INFORMATION */,
                                       FALSE, pid);
  if (!shell_process) return 0;
  DynamicLibrary advapi;
  FnOpenProcessToken open_token =
      advapi.Open("advapi32.dll")
          ? advapi.ProcAs<FnOpenProcessToken>("OpenProcessToken") : 0;
  FnDuplicateTokenEx duplicate =
      advapi.IsOpen()
          ? advapi.ProcAs<FnDuplicateTokenEx>("DuplicateTokenEx") : 0;
  HANDLE source = 0;
  if (!open_token || !duplicate ||
      !open_token(shell_process, 0x0002 /* TOKEN_DUPLICATE */, &source)) {
    ::CloseHandle(shell_process);
    return 0;
  }
  ::CloseHandle(shell_process);
  HANDLE primary = 0;
  const BOOL ok = duplicate(source,
      0x0002 | 0x0008 | 0x0001 | 0x0080 | 0x0100,
      0, 2 /* SecurityImpersonation */, 1 /* TokenPrimary */, &primary);
  ::CloseHandle(source);
  if (!ok)
    DiagLogf("CONSENT", "DuplicateTokenEx failed err=%lu",
             static_cast<unsigned long>(::GetLastError()));
  return ok ? primary : 0;
}

bool StartWithMediumToken(HANDLE token, const std::wstring& file,
                          const std::wstring& args, HANDLE* process) {
  DynamicLibrary advapi;
  FnCreateProcessWithTokenW create =
      advapi.Open("advapi32.dll")
          ? advapi.ProcAs<FnCreateProcessWithTokenW>("CreateProcessWithTokenW")
          : 0;
  if (!create) return false;
  std::wstring cmd = L"\"" + file + L"\" " + args;
  std::vector<wchar_t> writable(cmd.begin(), cmd.end());
  writable.push_back(L'\0');
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = sizeof(si);
  const BOOL ok = create(token, 0, 0, &writable[0], 0, 0, 0, &si, &pi);
  if (ok) {
    ::CloseHandle(pi.hThread);
    if (process) *process = pi.hProcess;
    else ::CloseHandle(pi.hProcess);
  }
  if (!ok)
    DiagLogf("CONSENT", "CreateProcessWithTokenW failed err=%lu cmd=%s",
             static_cast<unsigned long>(::GetLastError()),
             WideToUtf8(cmd).c_str());
  return ok != FALSE;
}

/* The medium-integrity helper is another CEA.exe instance, so its command
   line has to carry the user's parameters without quoting surprises. Hex over
   UTF-8 keeps spaces, quotes and CJK text intact across CreateProcessWithTokenW. */
std::wstring HexEncode(const std::string& bytes) {
  static const wchar_t digits[] = L"0123456789ABCDEF";
  std::wstring out;
  out.reserve(bytes.size() * 2);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(bytes[i]);
    out.push_back(digits[c >> 4]);
    out.push_back(digits[c & 0x0f]);
  }
  return out;
}

bool LaunchUnelevatedSample(const std::wstring& path,
                            const std::wstring& parameters, HANDLE* helper) {
  const std::wstring launcher = FindTemplate();
  DiagLogf("CONSENT", "helper launcher=%s target=%s",
           WideToUtf8(launcher).c_str(), WideToUtf8(path).c_str());
  if (launcher.empty()) return false;
  HANDLE token = MediumIntegrityToken();
  if (!token) {
    DiagLogf("CONSENT", "medium token unavailable");
    return false;
  }
  std::wstring args = L"--cea-uac-consent=\"" + path + L"\"";
  if (!parameters.empty())
    args += L" --cea-uac-args=" + HexEncode(WideToUtf8(parameters));
  const bool ok = StartWithMediumToken(token, launcher, args, helper);
  const DWORD error = ::GetLastError();
  ::CloseHandle(token);
  DiagLogf("CONSENT", "CreateProcessWithTokenW ok=%d err=%lu", ok ? 1 : 0,
           static_cast<unsigned long>(error));
  return ok;
}

DWORD WINAPI UacSampleLaunchThread(void* raw) {
  const HRESULT com = ::CoInitializeEx(0, 0x2 /* COINIT_APARTMENTTHREADED */);
  UacSampleLaunch* launch = static_cast<UacSampleLaunch*>(raw);
  /*
   Without an unelevated context an elevated CEA silently starts the sample
   and no UAC window ever appears (Vista/7/10/11 after in-app elevation).
  */
  const bool elevated = IsCeaElevated();
  /* Give the certificate store a moment to settle before requesting the
     elevation that consent.exe has to inspect. */
  if (launch->blocked_prompt) ::Sleep(1500);
  DiagLogf("UAC", "launch thread elevated=%d use_verb=%d target=%s",
           elevated ? 1 : 0, launch->use_verb ? 1 : 0,
           WideToUtf8(launch->path).c_str());
  bool started = false;
  HANDLE helper = 0;
  if (elevated)
    started = LaunchUnelevatedSample(launch->path, launch->parameters, &helper);
  if (!started) {
    SHELLEXECUTEINFOW info;
    ZeroMemory(&info, sizeof(info));
    info.cbSize = sizeof(info);
    // This worker may wait for the consent UI; the front end's UI thread must not.
    info.fMask = SEE_MASK_NOASYNC;
    if (launch->use_verb) info.lpVerb = L"runas";
    info.lpFile = launch->path.c_str();
    // Empty by default: the consent UI then shows only the program location.
    info.lpParameters = launch->parameters.empty()
        ? 0 : launch->parameters.c_str();
    info.nShow = SW_SHOWNORMAL;
    started = ::ShellExecuteExW(&info) != FALSE;
    DiagLogf("UAC", "direct ShellExecuteExW ok=%d err=%lu",
             started ? 1 : 0,
             static_cast<unsigned long>(::GetLastError()));
  }
  (void)started;
  if (launch->blocked_prompt) {
    const bool seen = WaitForConsentVisible();
    DiagLogf("UAC", "blocked: consent seen=%d", seen ? 1 : 0);
    WaitForConsentDismissed();
    CleanupUacCertificates();
  } else {
    WaitForConsentDismissed();
  }
  /* The medium-integrity helper resolves the sample path inside its own
     ShellExecuteEx("runas"). Deleting the file before that call returns makes
     the shell show "Windows cannot find ..." instead of the consent prompt. */
  if (helper) {
    ::WaitForSingleObject(helper, 60000);
    ::CloseHandle(helper);
  }
  WaitForConsentDismissed();
  /*
   Samples are built in a dedicated temp folder; a running sample (or the
   shell's elevation cache) still holds the file open, so retry the delete
   until it is released instead of leaving asas.exe / asas_2.exe behind.
   Startup and shutdown cleanup catch anything that outlives this thread.
  */
  for (int i = 0; i < 80; ++i) {
    if (ConsentProcessVisible()) { ::Sleep(500); continue; }
    if (::DeleteFileW(launch->path.c_str())) {
      DiagLogf("UAC", "sample removed %s",
               WideToUtf8(launch->path).c_str());
      break;
    }
    ::Sleep(500);
  }
  ::InterlockedExchange(&g_uac_prompt_active, 0);
  delete launch;
  if (com == 0 || com == 1) ::CoUninitialize();
  return 0;
}

std::wstring ErrorText(DWORD code) {
  wchar_t buffer[64] = {0};
  ::wsprintfW(buffer, L"%lu", static_cast<unsigned long>(code));
  return std::wstring(buffer);
}

bool MakeCert(CertContext* out, const std::wstring& publisher,
              std::wstring* error) {
  if (!out->crypt32.Open("crypt32.dll")) {
    *error = L"crypt32.dll unavailable"; return false;
  }
  DynamicLibrary& c = out->crypt32;
  FnCertStrToNameW str_to_name = c.ProcAs<FnCertStrToNameW>("CertStrToNameW");
  FnCertCreateSelfSignCertificate create =
      c.ProcAs<FnCertCreateSelfSignCertificate>("CertCreateSelfSignCertificate");
  FnCryptEncodeObject encode =
      c.ProcAs<FnCryptEncodeObject>("CryptEncodeObject");
  FnCertSetCertificateContextProperty set_prop =
      c.ProcAs<FnCertSetCertificateContextProperty>(
          "CertSetCertificateContextProperty");
  if (!out->advapi32.Open("advapi32.dll")) {
    *error = L"advapi32.dll unavailable"; return false;
  }
  FnCryptAcquireContextW acquire =
      out->advapi32.ProcAs<FnCryptAcquireContextW>("CryptAcquireContextW");
  if (!str_to_name || !create || !encode || !set_prop || !acquire) {
    *error = L"certificate API unavailable"; return false;
  }
  const std::wstring subject = publisher.empty()
      ? L"O=" + std::wstring(kCertMarker)
      : L"CN=" + publisher + L", O=" + std::wstring(kCertMarker);
  BYTE name_buffer[512] = {0};
  DWORD name_size = sizeof(name_buffer);
  if (!str_to_name(X509_ASN_ENCODING, subject.c_str(), CERT_X500_NAME_STR, 0,
                   name_buffer, &name_size, 0)) {
    *error = L"CertStrToNameW failed"; return false;
  }
  CERT_NAME_BLOB name_blob;
  name_blob.cbData = name_size;
  name_blob.pbData = name_buffer;

  CERT_ENHKEY_USAGE usage;
  LPSTR oids[] = {const_cast<LPSTR>(szOID_PKIX_KP_CODE_SIGNING)};
  usage.cUsageIdentifier = 1;
  usage.rgpszUsageIdentifier = oids;
  DWORD eku_size = 0;
  encode(X509_ASN_ENCODING, szOID_ENHANCED_KEY_USAGE, &usage, 0, &eku_size);
  std::vector<BYTE> eku(eku_size ? eku_size : 1);
  if (!encode(X509_ASN_ENCODING, szOID_ENHANCED_KEY_USAGE, &usage, &eku[0],
              &eku_size)) {
    *error = L"EKU encoding failed"; return false;
  }
  CERT_EXTENSION ext;
  ext.pszObjId = const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE);
  ext.fCritical = FALSE;
  ext.Value.cbData = eku_size;
  ext.Value.pbData = &eku[0];
  CERT_EXTENSIONS extensions;
  extensions.cExtension = 1;
  extensions.rgExtension = &ext;

  out->container = kCertContainer;
  CRYPT_KEY_PROV_INFO kpi;
  ZeroMemory(&kpi, sizeof(kpi));
  kpi.pwszContainerName = const_cast<LPWSTR>(out->container.c_str());
  kpi.pwszProvName = const_cast<LPWSTR>(kProvider);
  kpi.dwProvType = kProvRsaAes;
  kpi.dwFlags = CRYPT_NEWKEYSET;
  kpi.cProvParam = 0;
  kpi.rgProvParam = 0;
  kpi.dwKeySpec = AT_SIGNATURE;

  CRYPT_ALGORITHM_IDENTIFIER alg;
  ZeroMemory(&alg, sizeof(alg));
  alg.pszObjId = const_cast<LPSTR>(szOID_RSA_SHA256RSA);
  SYSTEMTIME now;
  ::GetSystemTime(&now);
  SYSTEMTIME end = now;
  end.wYear = static_cast<WORD>(end.wYear + 5);
  out->cert = create(0, &name_blob, 0, &kpi, &alg, &now, &end, &extensions);
  if (!out->cert) {
    kpi.dwFlags = 0;
    out->cert = create(0, &name_blob, 0, &kpi, &alg, &now, &end, &extensions);
  }
  if (!out->cert) {
    *error = L"CertCreateSelfSignCertificate failed (" +
             ErrorText(::GetLastError()) + L")";
    return false;
  }
  set_prop(out->cert, CERT_KEY_PROV_INFO_PROP_ID, 0, &kpi);
  if (acquire && !acquire(&out->prov, out->container.c_str(), kProvider,
                          kProvRsaAes, 0)) {
    out->prov = 0;
  }
  return true;
}

void FreeCert(CertContext* ctx) {
  if (!ctx->crypt32.IsOpen()) return;
  if (ctx->prov) {
    FnCryptReleaseContext release =
        ctx->advapi32.ProcAs<FnCryptReleaseContext>("CryptReleaseContext");
    if (release) release(ctx->prov, 0);
    ctx->prov = 0;
  }
  if (ctx->cert) {
    FnCertFreeCertificateContext free_cert =
        ctx->crypt32.ProcAs<FnCertFreeCertificateContext>(
            "CertFreeCertificateContext");
    if (free_cert) free_cert(ctx->cert);
    ctx->cert = 0;
  }
}

bool SignWithCert(const std::wstring& path, CertContext* ctx,
                  std::wstring* error) {
  DynamicLibrary mssign;
  if (!mssign.Open("mssign32.dll")) {
    *error = L"mssign32.dll unavailable"; return false;
  }
  FnSignerSignEx sign = mssign.ProcAs<FnSignerSignEx>("SignerSignEx");
  if (!sign) { *error = L"SignerSignEx missing"; return false; }

  DWORD index = 0;
  SignerFileInfo file_info;
  ZeroMemory(&file_info, sizeof(file_info));
  file_info.cbSize = sizeof(file_info);
  file_info.pwszFileName = path.c_str();
  SignerSubjectInfo subject;
  ZeroMemory(&subject, sizeof(subject));
  subject.cbSize = sizeof(subject);
  subject.pdwIndex = &index;
  subject.dwSubjectChoice = 1;
  subject.pSignerFileInfo = &file_info;
  SignerCertStoreInfo store_info;
  ZeroMemory(&store_info, sizeof(store_info));
  store_info.cbSize = sizeof(store_info);
  store_info.pCertContext = ctx->cert;
  SignerCert cert;
  ZeroMemory(&cert, sizeof(cert));
  cert.cbSize = sizeof(cert);
  cert.dwCertChoice = 2;
  cert.pCertStoreInfo = &store_info;
  cert.hCryptProvider = ctx->prov;
  SignerSignatureInfo signature;
  ZeroMemory(&signature, sizeof(signature));
  signature.cbSize = sizeof(signature);
  signature.algidHash = kCalgSha256;
  signature.dwAttrChoice = 0;
  const HRESULT hr = sign(0, &subject, &cert, &signature, 0, 0, 0, 0, 0);
  if (FAILED(hr)) {
    *error = L"SignerSignEx failed (" + ErrorText(static_cast<DWORD>(hr)) + L")";
    return false;
  }
  return true;
}

bool TrustCert(CertContext* ctx, std::wstring* error) {
  DynamicLibrary& c = ctx->crypt32;
  FnCertOpenStore open = c.ProcAs<FnCertOpenStore>("CertOpenStore");
  FnCertAddCertificateContextToStore add =
      c.ProcAs<FnCertAddCertificateContextToStore>(
          "CertAddCertificateContextToStore");
  FnCertCloseStore close = c.ProcAs<FnCertCloseStore>("CertCloseStore");
  if (!open || !add || !IsCeaElevated()) {
    *error = L"administrator rights required to trust the signing certificate";
    return false;
  }
  HCERTSTORE store = open(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                          CERT_SYSTEM_STORE_LOCAL_MACHINE, L"Root");
  if (!store) {
    *error = L"administrator rights required to trust the signing certificate";
    return false;
  }
  const BOOL added = add(store, ctx->cert,
                         CERT_STORE_ADD_REPLACE_EXISTING, 0);
  if (close) close(store, 0);
  if (!added) {
    *error = L"signing certificate could not be trusted";
    return false;
  }
  return true;
}

/*
 A blocked prompt needs an explicitly distrusted signing certificate.
 The scope decides what consent.exe prints next to "Publisher":
   * current user's Disallowed store is the "Untrusted Publishers" list shown
     by Internet Options, which yields the red dialog with "Not trusted";
   * local machine's Disallowed store blocks the elevation as well, but the
     publisher stays "Unknown".
 Both scopes are cleaned by CleanupUacCertificates().
*/
bool DistrustCert(CertContext* ctx, DWORD location, std::wstring* error) {
  DynamicLibrary& c = ctx->crypt32;
  FnCertOpenStore open = c.ProcAs<FnCertOpenStore>("CertOpenStore");
  FnCertAddCertificateContextToStore add =
      c.ProcAs<FnCertAddCertificateContextToStore>(
          "CertAddCertificateContextToStore");
  if (!open || !add) {
    *error = L"certificate store API unavailable";
    return false;
  }
  HCERTSTORE store = open(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                          location, L"Disallowed");
  if (!store) {
    *error = L"untrusted publisher store unavailable";
    return false;
  }
  const BOOL added = add(store, ctx->cert,
                         CERT_STORE_ADD_REPLACE_EXISTING, 0);
  FnCertCloseStore close = c.ProcAs<FnCertCloseStore>("CertCloseStore");
  if (close) close(store, 0);
  if (!added) {
    *error = L"publisher could not be marked untrusted";
    return false;
  }
  return true;
}

bool WriteCertFile(const std::wstring& path, PCCERT_CONTEXT cert) {
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, 0);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  ::WriteFile(file, cert->pbCertEncoded, cert->cbCertEncoded, &written, 0);
  ::CloseHandle(file);
  return written == cert->cbCertEncoded;
}

std::wstring UacTempDir() {
  wchar_t temp[MAX_PATH] = {0};
  const DWORD length = ::GetTempPathW(MAX_PATH, temp);
  if (length == 0 || length >= MAX_PATH) return std::wstring();
  return Join(std::wstring(temp, length), L"CEA_UAC");
}

std::wstring NextOutputPath(const std::wstring& dir,
                            const std::wstring& custom) {
  std::wstring base;
  for (std::size_t i = 0; i < custom.size() && base.size() < 64; ++i) {
    const wchar_t ch = custom[i];
    if (ch < 32 || ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
        ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|' ||
        ch == L'.') continue;
    base += ch;
  }
  if (base.empty()) {
    for (int i = 1; i < 1000; ++i) {
      wchar_t name[32] = {0};
      ::wsprintfW(name, L"CEA_UAC_%d.exe", i);
      const std::wstring path = Join(dir, name);
      if (!FileExists(path)) return path;
    }
    return std::wstring();
  }
  std::wstring path = Join(dir, base + L".exe");
  if (!FileExists(path)) return path;
  for (int i = 2; i < 1000; ++i) {
    wchar_t suffix[16] = {0};
    ::wsprintfW(suffix, L"_%d", i);
    path = Join(dir, base + suffix + L".exe");
    if (!FileExists(path)) return path;
  }
  return std::wstring();
}

}

bool IsUacSupported() {
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996)
#endif
  const BOOL ok = ::GetVersionExW(&info);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
  return ok && info.dwMajorVersion >= 6;
}

bool SignExecutable(const std::string& exe_path, const std::string& publisher,
                    std::string* error) {
  std::wstring err;
  const std::wstring wide = Utf8ToWide(exe_path);
  if (wide.empty() || !FileExists(wide)) {
    SetErr(error, "executable not found");
    return false;
  }
  StripSignature(wide);
  CertContext ctx;
  const std::wstring name = publisher.empty()
      ? std::wstring(L"rskdenkai") : Utf8ToWide(publisher);
  if (!MakeCert(&ctx, name, &err)) {
    SetErr(error, WideToUtf8(err));
    return false;
  }
  const bool ok = SignWithCert(wide, &ctx, &err);
  if (!ok) SetErr(error, WideToUtf8(err));
  FreeCert(&ctx);
  return ok;
}

bool IsCeaElevated() {
  DynamicLibrary advapi;
  if (!advapi.Open("advapi32.dll")) return false;
  FnOpenProcessToken open_token = advapi.ProcAs<FnOpenProcessToken>("OpenProcessToken");
  FnGetTokenInformation get_info =
      advapi.ProcAs<FnGetTokenInformation>("GetTokenInformation");
  if (!open_token || !get_info) return false;
  HANDLE token = 0;
  if (!open_token(::GetCurrentProcess(), 0x0008 /* TOKEN_QUERY */, &token))
    return false;
  DWORD value = 0, needed = 0;
  const BOOL ok = get_info(token, 20 /* TokenElevation */, &value,
                           sizeof(value), &needed);
  ::CloseHandle(token);
  return ok && value != 0;
}

void CleanupUacCertificates() {
  CertLock lock;
  DynamicLibrary crypt32;
  if (!crypt32.Open("crypt32.dll")) return;
  FnCertOpenStore open = crypt32.ProcAs<FnCertOpenStore>("CertOpenStore");
  FnCertEnumCertificatesInStore enumerate =
      crypt32.ProcAs<FnCertEnumCertificatesInStore>(
          "CertEnumCertificatesInStore");
  FnCertDeleteCertificateFromStore remove =
      crypt32.ProcAs<FnCertDeleteCertificateFromStore>(
          "CertDeleteCertificateFromStore");
  FnCertDuplicateCertificateContext duplicate =
      crypt32.ProcAs<FnCertDuplicateCertificateContext>(
          "CertDuplicateCertificateContext");
  FnCertNameToStrW name_to_str =
      crypt32.ProcAs<FnCertNameToStrW>("CertNameToStrW");
  if (!open || !enumerate || !remove || !duplicate || !name_to_str) return;
  const DWORD locations[] = {CERT_SYSTEM_STORE_CURRENT_USER,
                             CERT_SYSTEM_STORE_LOCAL_MACHINE};
  const wchar_t* const names[] = {L"Root", L"My", L"Disallowed"};
  for (int loc = 0; loc < 2; ++loc) {
    for (int n = 0; n < 3; ++n) {
      HCERTSTORE store = open(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                              locations[loc], names[n]);
      if (!store) continue;
      PCCERT_CONTEXT cert = 0;
      while ((cert = enumerate(store, cert)) != 0) {
        wchar_t text[512] = {0};
        name_to_str(X509_ASN_ENCODING, &cert->pCertInfo->Subject,
                    3 /* CERT_X500_NAME_STR includes the O= marker */,
                    text, 512);
        if (std::wstring(text).find(kCertMarker) == std::wstring::npos)
          continue;
        PCCERT_CONTEXT copy = duplicate(cert);
        if (copy) remove(copy);
      }
      FnCertCloseStore close =
          crypt32.ProcAs<FnCertCloseStore>("CertCloseStore");
      if (close) close(store, 0);
    }
  }
  DynamicLibrary advapi;
  if (advapi.Open("advapi32.dll")) {
    FnCryptAcquireContextW acquire =
        advapi.ProcAs<FnCryptAcquireContextW>("CryptAcquireContextW");
    if (acquire) {
      HCRYPTPROV prov = 0;
      acquire(&prov, kCertContainer, kProvider, kProvRsaAes,
              0x00000010 /* CRYPT_DELETEKEYSET */);
    }
  }
}

bool UacNeedsElevation() {
  return IsUacSupported() && !IsCeaElevated();
}

ElevationHandoffHook g_handoff_hook = 0;

std::wstring ExeDirectory(const std::wstring& path) {
  const std::wstring::size_type slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring FindPrivilegeHost(const std::wstring& exe) {
  std::wstring dir = ExeDirectory(exe);
  if (dir.empty()) return std::wstring();
  const std::wstring local = dir + L"\\privilegehost.exe";
  if (::GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES)
    return local;
  for (int i = 0; i < 4; ++i) {
    const std::wstring candidate =
        dir + L"\\core\\legacy\\privilegehost.exe";
    if (::GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES)
      return candidate;
    const std::wstring::size_type slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) break;
    dir = dir.substr(0, slash);
  }
  return std::wstring();
}

bool RestartSelfElevated(void* owner_hwnd, const wchar_t* line,
                         const wchar_t* page) {
  wchar_t path[MAX_PATH] = {0};
  const DWORD length = ::GetModuleFileNameW(0, path, MAX_PATH);
  DiagLogf("ELEVATE", "restart requested pid=%lu line=%ls page=%ls exe=%ls",
           static_cast<unsigned long>(::GetCurrentProcessId()),
           line ? line : L"(none)", page ? page : L"(none)", path);
  if (length == 0 || length >= MAX_PATH) return false;
  /*
   The launcher's job uses KILL_ON_JOB_CLOSE; AppInfo may attribute the
   elevated replacement to this job-bound process, so clear the limit
   before starting it or the replacement dies when the launcher exits.
  */
  RelaxChildJobForElevation();
  wchar_t pid_text[32] = {0};
  ::wsprintfW(pid_text, L"%lu",
              static_cast<unsigned long>(::GetCurrentProcessId()));
  std::wstring params = L"--cea-elevated-restart=1 --cea-wait-pid=";
  params += pid_text;
  const wchar_t* leaf = path + length;
  while (leaf > path && leaf[-1] != L'\\' && leaf[-1] != L'/') --leaf;
  if (::_wcsicmp(leaf, L"CEA.exe") == 0 && line) {
    if (::lstrcmpW(line, L"Relive") == 0) params += L" -relive";
    else if (::lstrcmpW(line, L"Win32") == 0) params += L" -win32";
  }
  if (page && (::lstrcmpW(page, L"uac") == 0 ||
               ::lstrcmpW(page, L"settings") == 0)) {
    params += L" --cea-page=";
    params += page;
  }
  const std::wstring host = (line && ::lstrcmpW(line, L"Win32") == 0)
      ? FindPrivilegeHost(path) : std::wstring();
  std::wstring host_params;
  if (!host.empty()) {
    host_params = L"--cea-privilege-host=1 --cea-wait-pid=";
    host_params += pid_text;
    host_params += L" --cea-target=\"" + std::wstring(path) + L"\"";
    host_params += L" --cea-line=Win32";
    if (page && (::lstrcmpW(page, L"uac") == 0 ||
                 ::lstrcmpW(page, L"settings") == 0)) {
      host_params += L" --cea-page=";
      host_params += page;
    }
  }
  cea::BeginElevationHandoff();
  SHELLEXECUTEINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.cbSize = sizeof(info);
  info.fMask = SEE_MASK_NOASYNC;
  info.hwnd = static_cast<HWND>(owner_hwnd);
  info.lpVerb = L"runas";
  info.lpFile = host.empty() ? path : host.c_str();
  info.lpParameters = (host.empty() ? params : host_params).c_str();
  info.nShow = SW_SHOWNORMAL;
  const BOOL launched = ::ShellExecuteExW(&info);
  DiagLogf("ELEVATE", "ShellExecuteExW(runas) ok=%d err=%lu host=%d hostpath=%s params=%s",
           launched ? 1 : 0, static_cast<unsigned long>(::GetLastError()),
           host.empty() ? 0 : 1, WideToUtf8(host).c_str(),
           WideToUtf8(host.empty() ? params : host_params).c_str());
  if (!launched) {
    cea::EndElevationHandoff();
    return false;
  }
  if (g_handoff_hook) g_handoff_hook(owner_hwnd);
  else if (owner_hwnd) ::ShowWindow(static_cast<HWND>(owner_hwnd), SW_HIDE);
  cea::ReleaseSingleInstance();
  DiagLogf("ELEVATE", "retiring, replacement owns the UI");
  ::ExitProcess(0);
  return true;
}

void SetElevationHandoffHook(ElevationHandoffHook hook) {
  g_handoff_hook = hook;
}

namespace {
volatile long g_cleanup_pending = 0;

DWORD WINAPI UacCertCleanupThread(void*) {
  ::Sleep(15000);
  if (::InterlockedCompareExchange(&g_uac_prompt_active, 0, 0) == 0) {
    CertLock lock;
    CleanupUacCertificates();
  } else {
    DiagLogf("CERT", "deferred cleanup skipped: blocked prompt active");
  }
  ::InterlockedExchange(&g_cleanup_pending, 0);
  return 0;
}
}

void ScheduleUacCertificateCleanup() {
  if (::InterlockedCompareExchange(&g_cleanup_pending, 1, 0) != 0) return;
  HANDLE thread = ::CreateThread(0, 0, UacCertCleanupThread, 0, 0, 0);
  if (thread) ::CloseHandle(thread);
  else ::InterlockedExchange(&g_cleanup_pending, 0);
}

namespace {
DWORD WINAPI UacCertPrepareThread(void*) {
  CertLock lock;
  CertContext ctx;
  std::wstring err;
  if (!MakeCert(&ctx, L"rskdenkai", &err)) return 0;
  const std::wstring dir = UacTempDir();
  if (!dir.empty()) {
    ::SHCreateDirectoryExW(0, dir.c_str(), 0);
    WriteCertFile(Join(dir, L"CEA_UAC_cert.cer"), ctx.cert);
  }
  TrustCert(&ctx, &err);
  FreeCert(&ctx);
  return 0;
}
}

void PrepareUacCertificate() {
  if (!IsUacSupported() || !IsCeaElevated()) return;
  HANDLE thread = ::CreateThread(0, 0, UacCertPrepareThread, 0, 0, 0);
  if (thread) ::CloseHandle(thread);
  else UacCertPrepareThread(0);
}

bool GenerateUacSample(const UacSampleOptions& options, UacSampleResult* result) {
  if (!result) return false;
  result->exe_path.clear();
  result->error.clear();
  result->trusted = false;
  std::wstring err;
  if (!IsUacSupported()) {
    result->error = "UAC requires Windows Vista or later";
    return false;
  }
  DWORD signing_policy = 0;
  if (ReadSystemPolicyValue(kValidateSignatures, &signing_policy) &&
      signing_policy == 1) {
    DiagLogf("UAC", "generate: machine policy requires validated signatures");
  }
  const bool win8_family = IsWin8Family();
  const bool blocked = options.blocked_prompt;
  /* The red refusal comes from TRUST_E_EXPLICIT_DISTRUST, so a blocked sample
     always needs a certificate that can be put on the Disallowed list. */
  const bool sign = options.sign || blocked;
  DiagLogf("UAC", "generate: sign=%d blocked=%d launch=%d elevated=%d win8=%d name=%s publisher=%s icon=%s file=%s",
           sign ? 1 : 0, blocked ? 1 : 0, options.launch ? 1 : 0,
           IsCeaElevated() ? 1 : 0, win8_family ? 1 : 0,
           options.display_name.c_str(), options.publisher.c_str(),
           options.icon_path.c_str(), options.file_name.c_str());
  const std::wstring description = options.display_name.empty()
      ? std::wstring(L"Crazy Error Asseter") : Utf8ToWide(options.display_name);
  const std::wstring publisher = options.publisher.empty()
      ? std::wstring(L"rskdenkai") : Utf8ToWide(options.publisher);
  const std::wstring cert_dir = UacTempDir();
  if (cert_dir.empty()) { result->error = "temp folder unavailable"; return false; }
  std::wstring dir = cert_dir;
  /* The output folder is available for every UAC variant; empty keeps the
     generated sample inside the temp CEA_UAC folder CEA owns and cleans. */
  if (!options.output_dir.empty()) {
    const std::wstring custom_dir = Utf8ToWide(options.output_dir);
    if (!custom_dir.empty()) dir = custom_dir;
  }
  ::SHCreateDirectoryExW(0, cert_dir.c_str(), 0);
  if (dir != cert_dir) {
    ::SHCreateDirectoryExW(0, dir.c_str(), 0);
    const DWORD attr = ::GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      result->error = "output folder unavailable";
      return false;
    }
  }
  /* A custom file name is available for every UAC variant. NextOutputPath
     sanitises it and falls back to CEA_UAC_n.exe when left empty. */
  const std::wstring dest = NextOutputPath(dir,
                                           Utf8ToWide(options.file_name));
  if (dest.empty()) { result->error = "no free output name"; return false; }
  const std::wstring templ = FindTemplate();
  DiagLogf("UAC", "generate: dir=%s dest=%s template=%s",
           WideToUtf8(dir).c_str(), WideToUtf8(dest).c_str(),
           WideToUtf8(templ).c_str());
  if (templ.empty() || !::CopyFileW(templ.c_str(), dest.c_str(), FALSE)) {
    DiagLogf("UAC", "generate: copy failed err=%lu",
             static_cast<unsigned long>(::GetLastError()));
    result->error = "CEA.exe template unavailable";
    return false;
  }
  ::SetFileAttributesW(dest.c_str(), FILE_ATTRIBUTE_NORMAL);
  DiagLogf("UAC", "generate: strip signature");
  StripSignature(dest);
  DiagLogf("UAC", "generate: patch resources patch_manifest=%d",
           win8_family ? 0 : 1);
  /* Only the signed variant paints a custom executable icon in consent.exe.
     Unsigned and blocked prompts show the default program icon, so keep the
     copied template's own icon instead of patching in a stale config value. */
  const std::string icon_spec = options.sign
      ? MakeIconSpec(options.icon_path, options.icon_index)
      : std::string();
  if (!PatchResources(dest, description, publisher, icon_spec, !win8_family)) {
    DiagLogf("UAC", "generate: patch failed");
    ::DeleteFileW(dest.c_str());
    result->error = "resource patch failed";
    return false;
  }
  DiagLogf("UAC", "generate: resources patched");
  if (sign) {
    /* An untrusted signature must not inherit a certificate CEA trusted for
       the signed-prompt variant earlier in this session. */
    if (blocked) CleanupUacCertificates();
    DiagLogf("UAC", "generate: MakeCert begin");
    CertLock lock;
    CertContext ctx;
    /* A certificate with a CN lets consent.exe print "Publisher: Untrusted"
       once the same certificate is entered in the Disallowed stores below. */
    if (!MakeCert(&ctx, publisher, &err)) {
      DiagLogf("UAC", "generate: MakeCert failed %s",
               WideToUtf8(err).c_str());
      ::DeleteFileW(dest.c_str());
      result->error = WideToUtf8(err);
      return false;
    }
    const std::wstring cer = Join(cert_dir, L"CEA_UAC_cert.cer");
    WriteCertFile(cer, ctx.cert);
    DiagLogf("UAC", "generate: certificate ready, signing");
    if (!SignWithCert(dest, &ctx, &err)) {
      DiagLogf("UAC", "generate: signing failed %s", WideToUtf8(err).c_str());
      FreeCert(&ctx);
      ::DeleteFileW(dest.c_str());
      result->error = WideToUtf8(err);
      return false;
    }
    if (blocked) {
      /* The red "blocked program" dialog comes from TRUST_E_EXPLICIT_DISTRUST,
         so the certificate goes into Disallowed. Enabling the
         ValidateAdminCodeSignatures policy instead makes AppInfo reject the
         self-signed sample before consent.exe starts and the shell shows
         "A referral was returned from the server".
         AppInfo runs as LocalSystem on 10/11 while 8.x also consults the
         interactive user's store, so both scopes are always written; this
         also avoids the "Unknown" / "Untrusted" flip the old check box had. */
      const DWORD scopes[] = {CERT_SYSTEM_STORE_LOCAL_MACHINE,
                              CERT_SYSTEM_STORE_CURRENT_USER};
      bool distrusted = false;
      for (int i = 0; i < 2; ++i)
        if (DistrustCert(&ctx, scopes[i], &err)) distrusted = true;
      DiagLogf("UAC", "generate: distrusted=%d scopes=2 err=%s",
               distrusted ? 1 : 0, WideToUtf8(err).c_str());
      if (!distrusted) {
        FreeCert(&ctx);
        ::DeleteFileW(cer.c_str());
        ::DeleteFileW(dest.c_str());
        result->error = WideToUtf8(err);
        return false;
      }
      ::InterlockedExchange(&g_uac_prompt_active, 1);
    } else {
      DiagLogf("UAC", "generate: signed, trusting certificate");
      result->trusted = TrustCert(&ctx, &err);
      DiagLogf("UAC", "generate: trusted=%d err=%s", result->trusted ? 1 : 0,
               WideToUtf8(err).c_str());
      ScheduleUacCertificateCleanup();
    }
    FreeCert(&ctx);
    ::DeleteFileW(cer.c_str());
  }
  result->exe_path = WideToUtf8(dest);
  DiagLogf("UAC", "generate: done %s", result->exe_path.c_str());
  if (!options.launch) {
    ::InterlockedExchange(&g_uac_prompt_active, 0);
    return true;
  }
  auto* launch = new UacSampleLaunch;
  launch->path = dest;
  launch->parameters = Utf8ToWide(options.parameters);
  launch->use_verb = win8_family;
  launch->blocked_prompt = blocked;
  HANDLE thread = ::CreateThread(0, 0, UacSampleLaunchThread, launch, 0, 0);
  if (thread) {
    ::CloseHandle(thread);
  } else {
    UacSampleLaunchThread(launch);
  }
  return true;
}

bool FileOlderThan(const FILETIME& stamp, unsigned long long seconds) {
  ULARGE_INTEGER written;
  written.LowPart = stamp.dwLowDateTime;
  written.HighPart = stamp.dwHighDateTime;
  FILETIME now;
  ::GetSystemTimeAsFileTime(&now);
  ULARGE_INTEGER current;
  current.LowPart = now.dwLowDateTime;
  current.HighPart = now.dwHighDateTime;
  const unsigned long long ticks = seconds * 10000000ULL;
  return current.QuadPart > written.QuadPart + ticks;
}

void CleanupUacSamples() {
  const std::wstring dir = UacTempDir();
  if (dir.empty()) return;
  /* A live consent.exe still points at its sample through "program location"
     and "show more details". Never delete anything while it is on screen. */
  if (ConsentProcessVisible()) return;
  /* CEA_UAC is a folder owned exclusively by this feature, so every file in
     it is a temporary product: custom names (asas.exe, asas_2.exe), the
     generated certificate and the default CEA_UAC_n.exe names alike. Fresh
     files belong to another running CEA instance and are left alone. */
  WIN32_FIND_DATAW found;
  HANDLE handle = ::FindFirstFileW(Join(dir, L"*").c_str(), &found);
  if (handle != INVALID_HANDLE_VALUE) {
    do {
      if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      if (!FileOlderThan(found.ftLastWriteTime, 600)) continue;
      const std::wstring path = Join(dir, found.cFileName);
      if (!::DeleteFileW(path.c_str()))
        ::MoveFileExW(path.c_str(), 0, 0x4 /* MOVEFILE_DELAY_UNTIL_REBOOT */);
    } while (::FindNextFileW(handle, &found));
    ::FindClose(handle);
  }
  ::RemoveDirectoryW(dir.c_str());
}

}
