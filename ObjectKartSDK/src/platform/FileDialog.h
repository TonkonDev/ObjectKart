#pragma once

#include <string>
#include <vector>

// Native Windows file dialogs. SDL2 has no file dialog API, so the editor uses
// the OS pickers directly instead of shipping its own file browser.
namespace sdk {

bool openImageFiles(std::vector<std::string>& out, bool multiple, const std::string& title);
bool openImageFile(std::string& out, const std::string& title);
bool openJsonFile(std::string& out, const std::string& title);
bool saveJsonFile(std::string& out, const std::string& suggestedName, const std::string& title);
bool pickFolder(std::string& out, const std::string& title);

} // namespace sdk
