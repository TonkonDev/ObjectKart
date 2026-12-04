#pragma once

#include <string>
#include <vector>

namespace ok {

namespace fileio {

bool exists(const std::string& path);
bool readText(const std::string& path, std::string& out);
bool readBinary(const std::string& path, std::vector<unsigned char>& out);
std::string join(const std::string& a, const std::string& b);
std::string directoryOf(const std::string& path);
std::string extensionOf(const std::string& path);

} // namespace fileio
} // namespace ok
