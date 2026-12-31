#ifndef CEA_CORE_EMBEDDED_ASSETS_H
#define CEA_CORE_EMBEDDED_ASSETS_H

#include <string>
#include <vector>

namespace cea {

// Runtime data is compiled in as RT_RCDATA; consumers read the embedded copy first, with file I/O as a dev fallback only.

// Version channel is informational; loose locales are always allowed.
enum VersionChannel {
  kVersionRelease = 0,
  kVersionAlpha = 1,
  kVersionBeta = 2
};

VersionChannel EmbeddedVersionChannel();
bool ExternalLocaleEnabled();

unsigned int EmbeddedAssetId(const std::string& name);

bool ReadEmbeddedAsset(unsigned int id, std::vector<unsigned char>* out);
bool ReadEmbeddedText(unsigned int id, std::string* out);

std::string EmbeddedVersion();

std::vector<std::string> EmbeddedLocaleCodes();
// Embedded codes plus loose *.json files in external_root, ordered by the
// localized "language" metadata of each locale.
std::vector<std::string> AvailableLocaleCodes(const std::string& external_root);

std::string LocaleDisplayName(const std::string& code);
std::string LocaleDisplayName(const std::string& code,
                              const std::string& external_root);

bool ReadEmbeddedAssetByName(const std::string& path,
                             std::vector<unsigned char>* out);
bool ReadEmbeddedTextByName(const std::string& path, std::string* out);

// en-US plus every non-Chinese locale; Chinese locales are owner-maintained.
std::vector<std::string> ExportableLocaleCodes(const std::string& external_root);

// Writes <root>\<code>.json from the embedded table. Non-English exports have
// untranslated keys filled with the English text. An existing translator file
// is never overwritten.
bool ExportLocaleFile(const std::string& root, const std::string& code,
                      std::string* out_path, std::string* error);

}

#endif
