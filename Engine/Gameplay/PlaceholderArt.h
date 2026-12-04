#pragma once

#include "Content/ContentTypes.h"

#include <string>
#include <vector>

namespace ok {

struct AtlasImage {
    std::vector<u8> pixels;   // RGBA8, top-left origin
    int width = 0;
    int height = 0;
};

// Draws the placeholder character atlas (body directions, emotion layers,
// steering wheel) into an RGBA buffer using the layout resolved from content.
// Returns false when the sheet metadata cannot hold the required frames.
bool generatePlaceholderAtlas(const CharacterDef& def, const SpriteSheet& sheet,
                              AtlasImage& out, std::string& error);

} // namespace ok
