#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ok {

namespace fileio {

struct DirEntry {
    std::string name;
    bool isDirectory = false;
    std::uint64_t size = 0;
};

bool exists(const std::string& path);
bool readText(const std::string& path, std::string& out);
bool readBinary(const std::string& path, std::vector<unsigned char>& out);
std::string join(const std::string& a, const std::string& b);
std::string directoryOf(const std::string& path);
std::string extensionOf(const std::string& path);
// Platform-neutral directory listing. Returns an empty vector if the path
// cannot be opened. Entries for "." and ".." are never included.
std::vector<DirEntry> listDirectory(const std::string& path);

} // namespace fileio
} // namespace ok
