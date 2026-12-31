#ifndef CEA_CORE_TEXT_IO_H
#define CEA_CORE_TEXT_IO_H

#include <string>
#include <vector>

namespace cea {

// File contents are UTF-8; Win32 UTF-16 conversion happens at the Win32 boundary.
bool ReadTextFile(const std::string& path, std::string* out, std::string* error);
bool WriteTextFile(const std::string& path, const std::string& content, std::string* error);

bool ReadBinaryFile(const std::string& path, std::vector<unsigned char>* out,
                    std::string* error);
bool WriteBinaryFile(const std::string& path, const std::vector<unsigned char>& content,
                     std::string* error);

std::string JoinPath(const std::string& dir, const std::string& leaf);
std::string DirName(const std::string& path);

}

#endif
