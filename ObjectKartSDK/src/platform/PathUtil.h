#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Small UTF-8 path layer.
//
// All editor paths are UTF-8 std::string so they can be written straight into
// JSON metadata. On Windows every operation converts to wide characters first,
// because std::filesystem on the reference MinGW toolchain only understands the
// ANSI code page and silently fails on non-ASCII user folders.
namespace fsx {

struct DirItem {
    std::string name;
    bool isDirectory = false;
};

bool exists(const std::string& path);
bool isDirectory(const std::string& path);
bool createDirectories(const std::string& path);
bool copyFile(const std::string& from, const std::string& to, bool overwrite);
bool removeFile(const std::string& path);
bool removeEmptyDirectory(const std::string& path);

bool readTextFile(const std::string& path, std::string& out, std::string& error);
// Reads at most `maxBytes` from the start of a file. Used to sniff image
// headers without loading whole pictures.
bool readFileHead(const std::string& path, std::size_t maxBytes, std::string& out,
                  std::string& error);
bool writeTextFile(const std::string& path, const std::string& text, std::string& error);

// Lists a directory without sorting; callers sort when they need stable order.
bool listDirectory(const std::string& path, std::vector<DirItem>& out, std::string& error);

std::string join(const std::string& a, const std::string& b);
std::string fileName(const std::string& path);       // "dir/a.png" -> "a.png"
std::string stem(const std::string& path);           // "dir/a.png" -> "a"
std::string extension(const std::string& path);      // "dir/a.PNG" -> "png" (lowercase)
std::string parent(const std::string& path);         // "dir/a.png" -> "dir"
std::string absolute(const std::string& path);       // canonical absolute form
std::string currentDirectory();
std::string baseName(const std::string& path);       // last path component

std::uint64_t fileSize(const std::string& path);

// Replaces characters that are unsafe in a file name.
std::string sanitizeName(const std::string& name);

#ifdef _WIN32
std::string utf8FromWide(const std::wstring& text);
std::wstring wideFromUtf8(const std::string& text);
#endif

} // namespace fsx
