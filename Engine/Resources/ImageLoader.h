#pragma once

#include "Core/Types.h"
#include "Rendering/TextureFormat.h"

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

// Loads a texture file into a TextureDesc. Recognises the engine's .oktex
// container (compressed or 16-bit, produced by Tools/compress_textures) and
// falls back to decoding any stb-supported image (PNG/JPEG/...) as RGBA8.
// Returns false and sets error on failure.
bool loadTextureFile(const std::string& path, TextureDesc& out, std::string& error);

} // namespace ok
