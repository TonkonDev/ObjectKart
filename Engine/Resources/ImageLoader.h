#pragma once

#include "Core/Types.h"

#include <string>
#include <vector>

namespace ok {

struct ImageRGBA {
    std::vector<u8> pixels;
    int width = 0;
    int height = 0;
};

// Decodes an image file to RGBA8. The implementation wraps stb_image so the
// rest of the engine never depends on a specific image library.
bool loadImageRGBA(const std::string& path, ImageRGBA& out, std::string& error);

} // namespace ok
