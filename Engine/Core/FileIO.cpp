#include "Core/FileIO.h"

#include <cstdio>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace ok {
namespace fileio {

bool exists(const std::string& path)
{
    FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    std::fclose(file);
    return true;
}

bool readText(const std::string& path, std::string& out)
{
    FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    out.clear();
    char buffer[4096];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        out.append(buffer, read);
    }
    std::fclose(file);
    return true;
}

bool readBinary(const std::string& path, std::vector<unsigned char>& out)
{
    FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    out.resize(size > 0 ? static_cast<size_t>(size) : 0);
    if (size > 0) {
        const size_t read = std::fread(out.data(), 1, out.size(), file);
        out.resize(read);
    }
    std::fclose(file);
    return true;
}

std::string join(const std::string& a, const std::string& b)
{
    if (a.empty()) return b;
    if (b.empty()) return a;
    const bool aSlash = a.back() == '/' || a.back() == '\\';
    if (aSlash) return a + b;
    return a + "/" + b;
}

std::string directoryOf(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) return std::string();
    return path.substr(0, slash);
}

std::string extensionOf(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return std::string();
    if (slash != std::string::npos && dot < slash) return std::string();
    return path.substr(dot + 1);
}

std::vector<DirEntry> listDirectory(const std::string& path)
{
    std::vector<DirEntry> out;
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    HANDLE handle = FindFirstFileA((path + "\\*").c_str(), &fd);
    if (handle == INVALID_HANDLE_VALUE) return out;
    do {
        const std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        DirEntry e;
        e.name = name;
        e.isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (!e.isDirectory) {
            e.size = (static_cast<std::uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        }
        out.push_back(e);
    } while (FindNextFileA(handle, &fd));
    FindClose(handle);
#else
    DIR* handle = opendir(path.c_str());
    if (!handle) return out;
    while (dirent* entry = readdir(handle)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string full = fileio::join(path, name);
        bool directory = entry->d_type == DT_DIR;
        std::uint64_t size = 0;
        if (entry->d_type == DT_UNKNOWN) {
            struct stat info;
            if (stat(full.c_str(), &info) == 0) {
                directory = S_ISDIR(info.st_mode);
                if (!directory) size = static_cast<std::uint64_t>(info.st_size);
            }
        } else if (!directory) {
            struct stat info;
            if (stat(full.c_str(), &info) == 0) size = static_cast<std::uint64_t>(info.st_size);
        }
        DirEntry e;
        e.name = name;
        e.isDirectory = directory;
        e.size = size;
        out.push_back(e);
    }
    closedir(handle);
#endif
    return out;
}

} // namespace fileio
} // namespace ok
