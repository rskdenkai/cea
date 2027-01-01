#include "text_io.h"

#include "win_text.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <vector>

namespace cea {
namespace {

bool EnsureParentDirectory(const std::string& path) {
  const std::wstring wide = Utf8ToWide(DirName(path));
  if (wide.empty()) return true;
  const DWORD attributes = ::GetFileAttributesW(wide.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES)
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  const int rc = ::SHCreateDirectoryExW(0, wide.c_str(), 0);
  if (rc == ERROR_SUCCESS) return true;
  // Some shell32 versions report ERROR_ALREADY_EXISTS or a stub failure;
  // trust the filesystem instead of the return code.
  const DWORD after = ::GetFileAttributesW(wide.c_str());
  return after != INVALID_FILE_ATTRIBUTES &&
         (after & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

HANDLE OpenFileWide(const std::string& path, bool for_write) {
  const std::wstring wide = Utf8ToWide(path);
  if (wide.empty()) return INVALID_HANDLE_VALUE;
  if (for_write && !EnsureParentDirectory(path)) return INVALID_HANDLE_VALUE;
  return ::CreateFileW(wide.c_str(), for_write ? GENERIC_WRITE : GENERIC_READ,
                       FILE_SHARE_READ, 0,
                       for_write ? CREATE_ALWAYS : OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, 0);
}

bool ReadAll(HANDLE file, std::string* out) {
  const DWORD size = ::GetFileSize(file, 0);
  if (size == INVALID_FILE_SIZE) return false;
  out->resize(size);
  DWORD read = 0;
  if (size > 0 && !::ReadFile(file, &(*out)[0], size, &read, 0)) return false;
  out->resize(read);
  return true;
}

bool WriteAll(HANDLE file, const char* data, std::size_t size) {
  std::size_t offset = 0;
  while (offset < size) {
    const DWORD chunk = static_cast<DWORD>(
        size - offset > 0x40000000 ? 0x40000000 : size - offset);
    DWORD written = 0;
    if (!::WriteFile(file, data + offset, chunk, &written, 0) ||
        written != chunk) return false;
    offset += written;
  }
  return true;
}

}

bool ReadTextFile(const std::string& path, std::string* out, std::string* error) {
  if (out == 0) return false;
  HANDLE file = OpenFileWide(path, false);
  if (file == INVALID_HANDLE_VALUE) {
    if (error) *error = path;
    return false;
  }
  const bool ok = ReadAll(file, out);
  ::CloseHandle(file);
  if (!ok) {
    if (error) *error = path;
    return false;
  }
  if (out->size() >= 3 &&
      static_cast<unsigned char>((*out)[0]) == 0xEF &&
      static_cast<unsigned char>((*out)[1]) == 0xBB &&
      static_cast<unsigned char>((*out)[2]) == 0xBF) {
    out->erase(0, 3);
  }
  return true;
}

bool WriteTextFile(const std::string& path, const std::string& content,
                   std::string* error) {
  HANDLE file = OpenFileWide(path, true);
  if (file == INVALID_HANDLE_VALUE) {
    if (error) *error = path;
    return false;
  }
  const bool ok = WriteAll(file, content.data(), content.size());
  ::CloseHandle(file);
  if (!ok && error) *error = path;
  return ok;
}

bool ReadBinaryFile(const std::string& path, std::vector<unsigned char>* out,
                    std::string* error) {
  if (out == 0) return false;
  HANDLE file = OpenFileWide(path, false);
  if (file == INVALID_HANDLE_VALUE) {
    if (error) *error = path;
    return false;
  }
  std::string bytes;
  const bool ok = ReadAll(file, &bytes);
  ::CloseHandle(file);
  if (!ok) {
    if (error) *error = path;
    return false;
  }
  out->assign(bytes.begin(), bytes.end());
  return true;
}

bool WriteBinaryFile(const std::string& path,
                     const std::vector<unsigned char>& content,
                     std::string* error) {
  HANDLE file = OpenFileWide(path, true);
  if (file == INVALID_HANDLE_VALUE) {
    if (error) *error = path;
    return false;
  }
  const bool ok = WriteAll(file,
      content.empty() ? "" : reinterpret_cast<const char*>(&content[0]),
      content.size());
  ::CloseHandle(file);
  if (!ok && error) *error = path;
  return ok;
}

std::string JoinPath(const std::string& dir, const std::string& leaf) {
  if (dir.empty()) return leaf;
  const char last = dir[dir.size() - 1];
  if (last == '/' || last == '\\') return dir + leaf;
  return dir + "\\" + leaf;
}

std::string DirName(const std::string& path) {
  const std::string::size_type pos = path.find_last_of("/\\");
  if (pos == std::string::npos) return std::string();
  if (pos == 0) return path.substr(0, 1);
  return path.substr(0, pos);
}

}
