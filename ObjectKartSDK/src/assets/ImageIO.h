#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sdk {

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // width * height * 4, straight alpha
};

// Decodes an image to RGBA8 for previews only. The file on disk is never
// written back or re-encoded.
bool loadImageRGBA(const std::string& path, ImageData& out, std::string& error);

// Reads only the header, so metadata can be recorded without decoding pixels.
bool readImageSize(const std::string& path, int& width, int& height);

bool isSupportedImageExtension(const std::string& extension);

} // namespace sdk
