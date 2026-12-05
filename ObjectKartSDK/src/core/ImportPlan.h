#pragma once

#include "core/Character.h"

#include <string>
#include <vector>

namespace sdk {

// A single detected file -> slot mapping used by both bulk import modes.
struct ImportAssignment {
    Emotion emotion = Emotion::Normal;
    int direction = 0;
    std::string sourcePath;
    bool replacesExisting = false;
    bool duplicate = false;
};

struct ImportPlan {
    std::vector<ImportAssignment> assignments;
    std::vector<std::string> unrecognised; // file could not be mapped
    std::vector<std::string> unsupported;  // not an image file
    std::vector<std::string> messages;     // human readable summary lines

    int duplicateCount = 0;
    int replacementCount = 0;
    int missingCount = 0;

    bool hasBlockingProblems() const { return duplicateCount > 0; }
};

// Recognises "normal_00.png", "happy-7.tga", "sad 15.jpg", "00_normal.png".
bool parseSpriteFileName(const std::string& fileStem, Emotion& emotion, int& direction);

// Plans a directory import. `files` are absolute paths.
ImportPlan planDirectoryImport(const Character& character, const std::vector<std::string>& files);

// Plans "Import 16 images": every file is dropped into `emotion`, and the
// direction is guessed from the name when possible. Unmapped files are listed
// so the caller can ask the user to assign them before completing the import.
ImportPlan planEmotionImport(const Character& character, Emotion emotion,
                             const std::vector<std::string>& files);

// Recursively collects image files (two levels deep) from a character folder.
bool scanCharacterDirectory(const std::string& directory, std::vector<std::string>& files,
                            std::string& error);

} // namespace sdk
