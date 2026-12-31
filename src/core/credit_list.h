#ifndef CEA_CORE_CREDIT_LIST_H
#define CEA_CORE_CREDIT_LIST_H

#include <string>
#include <vector>

namespace cea {

struct CreditEntry {
  std::string username;
  std::string avatar;
  std::string content;
  std::vector<std::string> url_names;
  std::vector<std::string> url_links;
  std::vector<std::pair<std::string, std::string> > localized_usernames;
  std::vector<std::pair<std::string, std::string> > localized_contents;
};

std::vector<CreditEntry> ParseCreditList(const std::string& text);

bool LoadCreditList(const std::string& path, std::vector<CreditEntry>* out,
                    std::string* error);

std::string CreditDisplayName(const CreditEntry& entry,
                              const std::string& language);
std::string CreditDisplayContent(const CreditEntry& entry,
                                 const std::string& language);

void SortCreditList(std::vector<CreditEntry>* entries,
                    const std::string& language);

}

#endif
