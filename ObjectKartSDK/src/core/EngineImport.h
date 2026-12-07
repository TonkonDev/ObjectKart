#pragma once

#include "core/Character.h"

#include <string>
#include <vector>

namespace sdk {

struct EngineCharacterImportResult {
    std::string sourcePackRoot;
    std::string characterRelativePath;  // e.g. Characters/racer/racer.json
    std::string projectRoot;            // editable SDK project folder
    std::string characterId;
    std::string atlasFileName;
    std::string kartId;
    std::vector<std::string> warnings;
};

// Converts an engine character (atlas + frame indices) into an editable SDK
// project. Body frames become the normal emotion; other emotions are composed
// over the body so every direction can be edited as one sprite.
bool importEngineCharacter(const std::string& packRoot,
                           const std::string& characterRelativePath,
                           const std::string& projectRoot, Character& out,
                           EngineCharacterImportResult& result, std::string& error);

} // namespace sdk
