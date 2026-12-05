// The modern folder picker (IFileOpenDialog) is only declared by MinGW's
// shobjidl.h when a Vista-or-newer target is requested.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x06010000
#endif

#include "platform/FileDialog.h"

#include "platform/PathUtil.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <objbase.h>
#endif

namespace sdk {

#ifdef _WIN32
namespace {

const wchar_t* kImageFilter =
    L"Images (*.png;*.tga;*.bmp;*.jpg;*.jpeg)\0*.png;*.tga;*.bmp;*.jpg;*.jpeg\0"
    L"PNG (*.png)\0*.png\0All files (*.*)\0*.*\0\0";
const wchar_t* kJsonFilter = L"Character metadata (*.json)\0*.json\0All files (*.*)\0*.*\0\0";

class ComScope {
public:
    ComScope() { result_ = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); }
    ~ComScope()
    {
        if (result_ == S_OK || result_ == S_FALSE) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    HRESULT result_ = E_FAIL;
};

} // namespace
#endif

bool openImageFiles(std::vector<std::string>& out, bool multiple, const std::string& title)
{
    out.clear();
#ifdef _WIN32
    std::vector<wchar_t> buffer(64 * 1024, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = kImageFilter;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    const std::wstring wideTitle = fsx::wideFromUtf8(title);
    dialog.lpstrTitle = wideTitle.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (multiple) dialog.Flags |= OFN_ALLOWMULTISELECT;

    if (!GetOpenFileNameW(&dialog)) return false;

    const wchar_t* cursor = buffer.data();
    const std::wstring first = cursor;
    cursor += first.size() + 1;
    if (*cursor == L'\0') {
        out.push_back(fsx::utf8FromWide(first));
        return true;
    }
    while (*cursor != L'\0') {
        const std::wstring name = cursor;
        out.push_back(fsx::utf8FromWide(first + L"\\" + name));
        cursor += name.size() + 1;
    }
    return !out.empty();
#else
    (void)multiple;
    (void)title;
    return false;
#endif
}

bool openImageFile(std::string& out, const std::string& title)
{
    std::vector<std::string> files;
    if (!openImageFiles(files, false, title)) return false;
    if (files.empty()) return false;
    out = files.front();
    return true;
}

bool openJsonFile(std::string& out, const std::string& title)
{
#ifdef _WIN32
    std::vector<wchar_t> buffer(4096, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = kJsonFilter;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    const std::wstring wideTitle = fsx::wideFromUtf8(title);
    dialog.lpstrTitle = wideTitle.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog)) return false;
    out = fsx::utf8FromWide(buffer.data());
    return true;
#else
    (void)out;
    (void)title;
    return false;
#endif
}

bool saveJsonFile(std::string& out, const std::string& suggestedName, const std::string& title)
{
#ifdef _WIN32
    std::vector<wchar_t> buffer(4096, L'\0');
    const std::wstring suggested = fsx::wideFromUtf8(suggestedName);
    if (!suggested.empty()) {
        std::copy(suggested.begin(), suggested.end(), buffer.begin());
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = kJsonFilter;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrDefExt = L"json";
    const std::wstring wideTitle = fsx::wideFromUtf8(title);
    dialog.lpstrTitle = wideTitle.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog)) return false;
    out = fsx::utf8FromWide(buffer.data());
    return true;
#else
    (void)out;
    (void)suggestedName;
    (void)title;
    return false;
#endif
}

bool pickFolder(std::string& out, const std::string& title)
{
#ifdef _WIN32
    ComScope com;
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&dialog)))) {
        return false;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(fsx::wideFromUtf8(title).c_str());

    bool ok = false;
    if (SUCCEEDED(dialog->Show(GetActiveWindow()))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = fsx::utf8FromWide(path);
                ok = true;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return ok;
#else
    (void)out;
    (void)title;
    return false;
#endif
}

} // namespace sdk
