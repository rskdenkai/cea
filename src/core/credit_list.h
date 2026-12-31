#ifndef CEA_CORE_CREDIT_LIST_H
#define CEA_CORE_CREDIT_LIST_H

#include <string>
#include <vector>

namespace cea {

// Simple list format for author.yaml / specthanks.yaml / contributors.yaml:
// { "username":"name"; "avatar":"a.png"; "content":"text"; "url_name":"Website"; "url_link":"https://..." }, ...
// A leading block may declare URL shortcuts: { "gh":"GitHub", "https://github.com/*"; }
// A bare "url_name":gh then uses that label and expands "*" with the matching
// "url_link" value; a quoted name and a full URL are used unchanged.
// "username.xx-XX" / "content.xx-XX" override the name / description; ";" ends a field, "," separates values.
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

// Sorts one credit list by its localized display name using the OS collation for that language.
void SortCreditList(std::vector<CreditEntry>* entries,
                    const std::string& language);

}

#endif
