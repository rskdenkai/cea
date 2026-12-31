#include "icon_picker_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "dynamic_library.h"
#include "text_io.h"
#include "win_text.h"

#include <cstdlib>
#include <cstring>

namespace cea {
namespace {

typedef int(WINAPI* FnPickIconDlg)(HWND, LPWSTR, UINT, int*);

void AppendU16(std::vector<unsigned char>* out, unsigned int value) {
  out->push_back(static_cast<unsigned char>(value & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
}

void AppendU32(std::vector<unsigned char>* out, unsigned long value) {
  out->push_back(static_cast<unsigned char>(value & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
  out->push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
}

unsigned int AtU16(const unsigned char* p) {
  return static_cast<unsigned int>(p[0]) | (static_cast<unsigned int>(p[1]) << 8);
}

std::string LowerExt(const std::string& path) {
  const std::string::size_type dot = path.rfind('.');
  if (dot == std::string::npos) return std::string();
  std::string ext = path.substr(dot);
  for (std::size_t i = 0; i < ext.size(); ++i)
    if (ext[i] >= 'A' && ext[i] <= 'Z') ext[i] = static_cast<char>(ext[i] + 32);
  return ext;
}

bool IsIconModule(const std::string& path) {
  const std::string ext = LowerExt(path);
  return ext == ".exe" || ext == ".dll" || ext == ".icl" || ext == ".ocx" ||
         ext == ".cpl" || ext == ".scr";
}

struct GroupNames {
  std::vector<LPCWSTR> ids;
  std::vector<std::wstring> strings;
};

BOOL CALLBACK CollectGroupNames(HMODULE, LPCWSTR, LPWSTR name, LONG_PTR raw) {
  GroupNames* groups = reinterpret_cast<GroupNames*>(raw);
  if (IS_INTRESOURCE(name)) {
    groups->ids.push_back(name);
  } else {
    groups->strings.push_back(std::wstring(name));
    groups->ids.push_back(groups->strings.back().c_str());
  }
  return TRUE;
}

bool ReadResource(HMODULE module, LPCWSTR name, LPCWSTR type,
                  const unsigned char** data, DWORD* size) {
  const HRSRC found = ::FindResourceW(module, name, type);
  if (!found) return false;
  const HGLOBAL loaded = ::LoadResource(module, found);
  if (!loaded) return false;
  const void* bytes = ::LockResource(loaded);
  *size = ::SizeofResource(module, found);
  if (!bytes || !*size) return false;
  *data = static_cast<const unsigned char*>(bytes);
  return true;
}

bool BuildGroupIco(HMODULE module, LPCWSTR group_name,
                    std::vector<unsigned char>* ico) {
  const unsigned char* group = 0;
  DWORD group_size = 0;
  if (!ReadResource(module, group_name, RT_GROUP_ICON, &group, &group_size) ||
      group_size < 6 || AtU16(group) != 0 || AtU16(group + 2) != 1) return false;
  const unsigned int count = AtU16(group + 4);
  if (!count || 6 + count * 14 > group_size) return false;
  std::vector<const unsigned char*> images(count, 0);
  std::vector<DWORD> sizes(count, 0);
  for (unsigned int i = 0; i < count; ++i) {
    const unsigned char* entry = group + 6 + i * 14;
    if (!ReadResource(module, MAKEINTRESOURCEW(AtU16(entry + 12)),
                      RT_ICON, &images[i], &sizes[i])) return false;
  }
  ico->clear();
  AppendU16(ico, 0);
  AppendU16(ico, 1);
  AppendU16(ico, count);
  unsigned long offset = 6 + static_cast<unsigned long>(count) * 16;
  for (unsigned int i = 0; i < count; ++i) {
    const unsigned char* entry = group + 6 + i * 14;
    for (unsigned int b = 0; b < 12; ++b) ico->push_back(entry[b]);
    AppendU32(ico, sizes[i]);
    AppendU32(ico, offset);
    offset += sizes[i];
  }
  for (unsigned int i = 0; i < count; ++i)
    ico->insert(ico->end(), images[i], images[i] + sizes[i]);
  return true;
}

bool ModuleGroupAsIco(const std::wstring& path, int index,
                      std::vector<unsigned char>* ico) {
  const HMODULE module = ::LoadLibraryExW(path.c_str(), 0,
                                           LOAD_LIBRARY_AS_DATAFILE);
  if (!module) return false;
  GroupNames groups;
  ::EnumResourceNamesW(module, RT_GROUP_ICON, &CollectGroupNames,
                        reinterpret_cast<LONG_PTR>(&groups));
  // String ids point into groups.strings; keep them alive until FreeLibrary.
  const bool ok = static_cast<std::size_t>(index >= 0 ? index : 0) <
                     groups.ids.size() &&
                 BuildGroupIco(module, groups.ids[static_cast<std::size_t>(
                                          index >= 0 ? index : 0)], ico);
  ::FreeLibrary(module);
  return ok;
}

}  // namespace

IconPickResult PickSystemIcon(void* owner, const std::string& initial_path,
                              int initial_index, std::string* path, int* index) {
  DynamicLibrary shell;
  if (!shell.Open("shell32.dll")) return kIconPickUnsupported;
  FnPickIconDlg pick = reinterpret_cast<FnPickIconDlg>(shell.Ordinal(62));
  if (!pick) return kIconPickUnsupported;
  std::wstring seed = Utf8ToWide(initial_path);
  if (seed.empty()) {
    wchar_t win[MAX_PATH] = {0};
    const DWORD length = ::GetWindowsDirectoryW(win, MAX_PATH);
    if (length > 0 && length < MAX_PATH)
      seed = std::wstring(win, length) + L"\\System32\\shell32.dll";
  }
  wchar_t buffer[MAX_PATH + 1] = {0};
  if (seed.size() > MAX_PATH) seed.resize(MAX_PATH);
  std::memcpy(buffer, seed.c_str(), seed.size() * sizeof(wchar_t));
  int selected = initial_index >= 0 ? initial_index : 0;
  if (pick(static_cast<HWND>(owner), buffer, MAX_PATH, &selected) != 1 ||
      buffer[0] == 0 || selected < 0) return kIconPickCancelled;
  if (path) *path = WideToUtf8(buffer);
  if (index) *index = selected;
  return kIconPickOk;
}

std::string MakeIconSpec(const std::string& path, int index) {
  if (path.empty()) return std::string();
  if (index <= 0 || LowerExt(path) == ".ico") return path;
  return path + "," + std::to_string(static_cast<long>(index));
}

void ParseIconSpec(const std::string& spec, std::string* path, int* index) {
  if (path) path->clear();
  if (index) *index = 0;
  if (spec.empty()) return;
  const std::string::size_type comma = spec.rfind(',');
  if (comma != std::string::npos && comma + 1 < spec.size()) {
    const std::string tail = spec.substr(comma + 1);
    bool digits = !tail.empty();
    for (std::size_t i = 0; i < tail.size(); ++i)
      if (tail[i] < '0' || tail[i] > '9') digits = false;
    if (digits && IsIconModule(spec.substr(0, comma))) {
      if (path) *path = spec.substr(0, comma);
      if (index) *index = static_cast<int>(::strtol(tail.c_str(), 0, 10));
      return;
    }
  }
  if (path) *path = spec;
}

bool ReadIconSpecAsIco(const std::string& spec,
                       std::vector<unsigned char>* ico) {
  if (!ico) return false;
  ico->clear();
  std::string path;
  int index = 0;
  ParseIconSpec(spec, &path, &index);
  if (path.empty()) return false;
  if (!IsIconModule(path)) {
    std::string error;
    return ReadBinaryFile(path, ico, &error);
  }
  return ModuleGroupAsIco(Utf8ToWide(path), index, ico);
}

}  // namespace cea
