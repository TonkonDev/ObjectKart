#pragma once

#include <string>

namespace sdk {

// Encodes RGBA8 pixels as a PNG in memory. Implementation lives in PngWrite.cpp
// so the editor, the tests and the pack writer share one copy of stb.
bool encodePngRGBA(const unsigned char* rgba, int width, int height, std::string& out,
                   std::string& error);

} // namespace sdk
