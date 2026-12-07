#pragma once

#include "core/Character.h"

#include <string>

namespace sdk {

// Engine pack export -----------------------------------------------------------------
//
// The ObjectKart content loader does not read one image per direction: it reads a
// single atlas PNG described by a grid (columns / rows / frame size) plus a list of
// frame indices. This module turns a sprite project into an engine pack:
//
//   <pack>/manifest.json                       pack registration
//   <pack>/Characters/<id>/<id>.json           engine character definition
//   <pack>/Characters/<id>/<id>_atlas.png      one sprite sheet
//   <pack>/Characters/<id>/icon.<ext>          optional icon
//
// Cells are packed back to back, so a character without happy/scared/sad art gets
// a single row instead of empty emotion rows.

struct EnginePackOptions {
    std::string packId;   // folder + manifest id, e.g. "my_pack"
    std::string packName; // display name of the pack
    std::string kartId;   // optional; the game falls back to its first kart

    // Optional overrides used when writing back into an existing pack. They
    // keep the original file names and ids instead of sanitising them again.
    std::string characterId;
    std::string characterPath;   // relative to pack root, e.g. Characters/racer/racer.json
    std::string atlasFileName;

    // Optional manifest values. Empty leaves an existing pack's value alone.
    std::string packVersion;
    std::string packGameVersion;
};

struct EnginePackResult {
    std::string packDirectory;
    std::string characterDirectory;
    std::string characterJsonPath;
    std::string atlasPath;
    std::string atlasFileName;
    std::string characterId;
    std::string characterRelativePath;
    int frameWidth = 0;
    int frameHeight = 0;
    int columns = 0;
    int rows = 0;
    int cellCount = 0;
    int atlasWidth = 0;
    int atlasHeight = 0;
    std::string warning; // sheet is valid but very large
};

struct AtlasPlan {
    int cellCount = 0;
    int columns = 0;
    int rows = 0;
    int frameWidth = 0;
    int frameHeight = 0;
    int atlasWidth = 0;
    int atlasHeight = 0;
    std::string warning;
};

// Predicts the sheet geometry from the project metadata (no pixels are decoded),
// so the editor can show the result before exporting.
AtlasPlan planAtlasLayout(const Character& character, int maxAtlasWidth = 8192);

bool writeEnginePack(const Character& character, const std::string& sourceRoot,
                     const std::string& packDirectory, const EnginePackOptions& options,
                     EnginePackResult& result, std::string& error);

// "<repo>/Content" found by walking up from the executable; empty when missing.
std::string findGameContentRoot();

// Copies a built pack into <contentRoot>/Packs/<packId>. The game auto-detects
// packs there; Base/packs.json is updated only when it already exists.
bool installEnginePack(const std::string& packDirectory, const std::string& contentRoot,
                       const std::string& packId, std::string& error);

// File/folder safe identifiers ("My Character" -> "my_character").
std::string sanitizePackId(const std::string& text);
std::string sanitizeCharacterId(const std::string& text);

} // namespace sdk
