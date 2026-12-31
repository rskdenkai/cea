#ifndef CEA_CORE_LOCALE_H
#define CEA_CORE_LOCALE_H

#include <map>
#include <string>

namespace cea {

// C++11 only, no third-party JSON library; supports \uXXXX and surrogate pairs.
class LocaleTable {
 public:
  LocaleTable();

  bool LoadFromFile(const std::string& path, std::string* error);
  bool LoadFromString(const std::string& json, std::string* error);

  bool Has(const char* key) const;
  std::string Get(const char* key) const;

  // Missing or deliberately empty translations inherit the English text.
  void FillMissingFrom(const LocaleTable& fallback);

  std::string Format(const char* key, const std::string& arg0) const;
  std::string Format(const char* key, const std::string& arg0,
                     const std::string& arg1) const;

  std::size_t Size() const { return entries_.size(); }
  void Clear() { entries_.clear(); }
  const std::map<std::string, std::string>& Entries() const { return entries_; }

  // Win32 uses "&A" for menu/control accelerators; XAML has no such markup and
  // would show the ampersand literally. Drop the markers once after loading.
  void StripAccelerators();

 private:
  std::map<std::string, std::string> entries_;
};

// Fills empty or missing values with the English text while keeping comments,
// key order and formatting of the source JSON intact.
bool FillLocaleFromEnglish(const std::string& json,
                           const std::string& english_json,
                           std::string* out, std::string* error);

}

#endif
