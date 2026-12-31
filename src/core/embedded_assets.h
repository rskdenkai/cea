#ifndef CEA_CORE_EMBEDDED_ASSETS_H
#define CEA_CORE_EMBEDDED_ASSETS_H

#include <string>
#include <vector>

namespace cea {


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
std::vector<std::string> AvailableLocaleCodes(const std::string& external_root);

std::string LocaleDisplayName(const std::string& code);
std::string LocaleDisplayName(const std::string& code,
                              const std::string& external_root);

bool ReadEmbeddedAssetByName(const std::string& path,
                             std::vector<unsigned char>* out);
bool ReadEmbeddedTextByName(const std::string& path, std::string* out);

std::vector<std::string> ExportableLocaleCodes(const std::string& external_root);

bool ExportLocaleFile(const std::string& root, const std::string& code,
                      std::string* out_path, std::string* error);

}

#endif
