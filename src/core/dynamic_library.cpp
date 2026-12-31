#include "dynamic_library.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cea {

DynamicLibrary::DynamicLibrary() : handle_(0) {}

DynamicLibrary::~DynamicLibrary() { Close(); }

bool DynamicLibrary::Open(const char* module_name) {
  if (module_name == 0) return false;
#ifdef _WIN32
  // LoadLibraryA is deliberate: module names are ASCII, so no MSLU / LoadLibraryW dependency exists.
  HMODULE mod = ::LoadLibraryA(module_name);
  if (mod == 0) return false;
  handle_ = reinterpret_cast<void*>(mod);
  module_name_ = module_name;
  return true;
#else
  return false;
#endif
}

void DynamicLibrary::Close() {
#ifdef _WIN32
  if (handle_ != 0) {
    ::FreeLibrary(reinterpret_cast<HMODULE>(handle_));
  }
#endif
  handle_ = 0;
  module_name_.clear();
}

void* DynamicLibrary::Proc(const char* proc_name) const {
  if (handle_ == 0 || proc_name == 0) return 0;
#ifdef _WIN32
  FARPROC p = ::GetProcAddress(reinterpret_cast<HMODULE>(handle_), proc_name);
  return reinterpret_cast<void*>(p);
#else
  return 0;
#endif
}

void* DynamicLibrary::Ordinal(unsigned int ordinal) const {
  if (handle_ == 0 || ordinal == 0 || ordinal > 0xFFFF) return 0;
#ifdef _WIN32
  FARPROC p = ::GetProcAddress(reinterpret_cast<HMODULE>(handle_),
                               MAKEINTRESOURCEA(ordinal));
  return reinterpret_cast<void*>(p);
#else
  return 0;
#endif
}

}
