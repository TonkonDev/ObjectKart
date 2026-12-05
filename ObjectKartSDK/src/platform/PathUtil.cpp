#include "platform/PathUtil.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cwctype>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#endif

namespace fsx {
namespace {

#ifdef _WIN32

std::wstring widen(const std::string& utf8)
{
    if (utf8.empty()) return std::wstring();
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (size <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &out[0], size);
    return out;
}

std::string narrow(const std::wstring& wide)
{
    if (wide.empty()) return std::string();
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) return std::string();
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &out[0], size, nullptr, nullptr);
    return out;
}

bool attributes(const std::string& path, DWORD& out)
{
    const std::wstring wide = widen(path);
    if (wide.empty()) return false;
    out = GetFileAttributesW(wide.c_str());
    return out != INVALID_FILE_ATTRIBUTES;
}

#else

bool statPath(const std::string& path, struct stat& st)
{
    return ::stat(path.c_str(), &st) == 0;
}

#endif

} // namespace

bool exists(const std::string& path)
{
#ifdef _WIN32
    DWORD attr = 0;
    return attributes(path, attr);
#else
    struct stat st;
    return statPath(path, st);
#endif
}

bool isDirectory(const std::string& path)
{
#ifdef _WIN32
    DWORD attr = 0;
    return attributes(path, attr) && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return statPath(path, st) && S_ISDIR(st.st_mode);
#endif
}

bool createDirectories(const std::string& path)
{
    if (path.empty()) return false;
    if (isDirectory(path)) return true;

    const std::string parentDir = parent(path);
    if (!parentDir.empty() && parentDir != path) {
        if (!createDirectories(parentDir)) return false;
    }
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return false;
    if (CreateDirectoryW(wide.c_str(), nullptr) != 0) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
#else
    return ::mkdir(path.c_str(), 0775) == 0;
#endif
}

bool copyFile(const std::string& from, const std::string& to, bool overwrite)
{
    if (!exists(from)) return false;
    const std::string targetDir = parent(to);
    if (!targetDir.empty()) createDirectories(targetDir);
#ifdef _WIN32
    const std::wstring src = widen(from);
    const std::wstring dst = widen(to);
    if (src.empty() || dst.empty()) return false;
    return CopyFileW(src.c_str(), dst.c_str(), overwrite ? FALSE : TRUE) != 0;
#else
    std::ifstream in(from, std::ios::binary);
    if (!in) return false;
    if (!overwrite && exists(to)) return false;
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << in.rdbuf();
    return out.good();
#endif
}

bool removeFile(const std::string& path)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return false;
    return DeleteFileW(wide.c_str()) != 0;
#else
    return ::remove(path.c_str()) == 0;
#endif
}

bool removeEmptyDirectory(const std::string& path)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return false;
    return RemoveDirectoryW(wide.c_str()) != 0;
#else
    return ::rmdir(path.c_str()) == 0;
#endif
}

bool readTextFile(const std::string& path, std::string& out, std::string& error)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) {
        error = "invalid path";
        return false;
    }
    HANDLE handle = CreateFileW(wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "cannot open file";
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle, &size) || size.QuadPart < 0) {
        CloseHandle(handle);
        error = "cannot read file size";
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    if (!out.empty()) {
        if (!ReadFile(handle, &out[0], static_cast<DWORD>(out.size()), &read, nullptr) ||
            read != out.size()) {
            CloseHandle(handle);
            error = "short read";
            return false;
        }
    }
    CloseHandle(handle);
    return true;
#else
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open file";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    out.swap(text);
    return true;
#endif
}

bool readFileHead(const std::string& path, std::size_t maxBytes, std::string& out,
                  std::string& error)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) {
        error = "invalid path";
        return false;
    }
    HANDLE handle = CreateFileW(wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "cannot open file";
        return false;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(handle, &size);
    const std::size_t wanted = static_cast<std::size_t>(
        std::min<std::uint64_t>(static_cast<std::uint64_t>(size.QuadPart), maxBytes));
    out.assign(wanted, '\0');
    DWORD read = 0;
    const bool ok = wanted == 0 ||
                    (ReadFile(handle, &out[0], static_cast<DWORD>(wanted), &read, nullptr) &&
                     read == wanted);
    CloseHandle(handle);
    if (!ok) {
        error = "short read";
        return false;
    }
    return true;
#else
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open file";
        return false;
    }
    out.assign(maxBytes, '\0');
    in.read(&out[0], static_cast<std::streamsize>(maxBytes));
    out.resize(static_cast<std::size_t>(in.gcount()));
    return true;
#endif
}

bool writeTextFile(const std::string& path, const std::string& text, std::string& error)
{
    const std::string targetDir = parent(path);
    if (!targetDir.empty() && !createDirectories(targetDir)) {
        error = "cannot create folder";
        return false;
    }
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) {
        error = "invalid path";
        return false;
    }
    HANDLE handle = CreateFileW(wide.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "cannot open file for writing";
        return false;
    }
    DWORD written = 0;
    const bool ok = text.empty() ||
                    (WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                     written == text.size());
    CloseHandle(handle);
    if (!ok) error = "write failed";
    return ok;
#else
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot open file for writing";
        return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out.good()) {
        error = "write failed";
        return false;
    }
    return true;
#endif
}

bool listDirectory(const std::string& path, std::vector<DirItem>& out, std::string& error)
{
    out.clear();
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) {
        error = "invalid path";
        return false;
    }
    std::wstring pattern = wide;
    if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/') pattern += L'\\';
    pattern += L'*';

    WIN32_FIND_DATAW data{};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "cannot read folder";
        return false;
    }
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L"..") continue;
        DirItem item;
        item.name = narrow(name);
        item.isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        out.push_back(item);
    } while (FindNextFileW(handle, &data));
    FindClose(handle);
    return true;
#else
    DIR* dir = ::opendir(path.c_str());
    if (!dir) {
        error = "cannot read folder";
        return false;
    }
    while (dirent* entry = ::readdir(dir)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        DirItem item;
        item.name = name;
        item.isDirectory = entry->d_type == DT_DIR;
        out.push_back(item);
    }
    ::closedir(dir);
    return true;
#endif
}

std::string join(const std::string& a, const std::string& b)
{
    if (a.empty()) return b;
    if (b.empty()) return a;
    const char last = a.back();
    if (last == '/' || last == '\\') return a + b;
    return a + "/" + b;
}

std::string baseName(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) return path;
    return path.substr(slash + 1);
}

std::string parent(const std::string& path)
{
    std::string trimmed = path;
    while (trimmed.size() > 1 && (trimmed.back() == '/' || trimmed.back() == '\\')) trimmed.pop_back();
    const size_t slash = trimmed.find_last_of("/\\");
    if (slash == std::string::npos) return std::string();
    if (slash == 0) return trimmed.substr(0, 1);
    if (slash == 2 && trimmed.size() > 2 && trimmed[1] == ':') return trimmed.substr(0, 3);
    return trimmed.substr(0, slash);
}

std::string fileName(const std::string& path)
{
    return baseName(path);
}

std::string stem(const std::string& path)
{
    const std::string base = baseName(path);
    const size_t dot = base.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return base;
    return base.substr(0, dot);
}

std::string extension(const std::string& path)
{
    const std::string base = baseName(path);
    const size_t dot = base.find_last_of('.');
    if (dot == std::string::npos || dot + 1 >= base.size()) return std::string();
    std::string ext = base.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::string absolute(const std::string& path)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return path;
    wchar_t buffer[MAX_PATH * 2];
    const DWORD length = GetFullPathNameW(wide.c_str(), static_cast<DWORD>(std::size(buffer)), buffer, nullptr);
    if (length == 0 || length >= std::size(buffer)) return path;
    std::wstring full(buffer, length);
    for (wchar_t& c : full) {
        if (c == L'/') c = L'\\';
        c = static_cast<wchar_t>(towlower(c));
    }
    return narrow(full);
#else
    char buffer[4096];
    if (::realpath(path.c_str(), buffer)) return std::string(buffer);
    return path;
#endif
}

std::string currentDirectory()
{
#ifdef _WIN32
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetCurrentDirectoryW(static_cast<DWORD>(std::size(buffer)), buffer);
    if (length == 0) return std::string();
    return narrow(std::wstring(buffer, length));
#else
    char buffer[4096];
    if (::getcwd(buffer, sizeof(buffer))) return std::string(buffer);
    return std::string();
#endif
}

std::uint64_t fileSize(const std::string& path)
{
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return 0;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) return 0;
    ULARGE_INTEGER size;
    size.LowPart = data.nFileSizeLow;
    size.HighPart = data.nFileSizeHigh;
    return size.QuadPart;
#else
    struct stat st;
    if (!statPath(path, st)) return 0;
    return static_cast<std::uint64_t>(st.st_size);
#endif
}

std::string sanitizeName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char raw : name) {
        const unsigned char c = static_cast<unsigned char>(raw);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_';
        out.push_back(ok ? static_cast<char>(c) : '_');
    }
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (out.empty()) out = "character";
    return out;
}

#ifdef _WIN32
std::string utf8FromWide(const std::wstring& text) { return narrow(text); }
std::wstring wideFromUtf8(const std::string& text) { return widen(text); }
#endif

} // namespace fsx
