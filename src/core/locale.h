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

  void FillMissingFrom(const LocaleTable& fallback);

  std::string Format(const char* key, const std::string& arg0) const;
  std::string Format(const char* key, const std::string& arg0,
                     const std::string& arg1) const;

  std::size_t Size() const { return entries_.size(); }
  void Clear() { entries_.clear(); }
  const std::map<std::string, std::string>& Entries() const { return entries_; }

  void StripAccelerators();

 private:
  std::map<std::string, std::string> entries_;
};

// Leaves untranslated values empty and appends the English text as a line comment.
bool FillLocaleFromEnglish(const std::string& json,
                           const std::string& english_json,
                           std::string* out, std::string* error);

}

#endif
