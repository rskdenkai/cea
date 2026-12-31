#ifndef CEA_CORE_DYNAMIC_LIBRARY_H
#define CEA_CORE_DYNAMIC_LIBRARY_H

#include <string>

namespace cea {

// Only Win2000-level LoadLibraryA / GetProcAddress / FreeLibrary; Vista+ APIs must be resolved here.
class DynamicLibrary {
 public:
  DynamicLibrary();
  ~DynamicLibrary();

  bool Open(const char* module_name);
  void Close();
  bool IsOpen() const { return handle_ != 0; }
  const std::string& module_name() const { return module_name_; }

  void* Proc(const char* proc_name) const;

  void* Ordinal(unsigned int ordinal) const;

  // FARPROC to function pointer is implementation-defined; re-check when changing toolchains.
  template <typename Fn>
  Fn ProcAs(const char* proc_name) const {
    return reinterpret_cast<Fn>(Proc(proc_name));
  }

 private:
  DynamicLibrary(const DynamicLibrary&);
  DynamicLibrary& operator=(const DynamicLibrary&);

  void* handle_;
  std::string module_name_;
};

}

#endif
