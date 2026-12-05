#include "assets/PngWrite.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdlib>

namespace sdk {

bool encodePngRGBA(const unsigned char* rgba, int width, int height, std::string& out,
                   std::string& error)
{
    out.clear();
    if (!rgba || width <= 0 || height <= 0) {
        error = "Nothing to encode.";
        return false;
    }
    int length = 0;
    unsigned char* encoded =
        stbi_write_png_to_mem(rgba, width * 4, width, height, 4, &length);
    if (!encoded || length <= 0) {
        error = "PNG encoding failed.";
        return false;
    }
    out.assign(reinterpret_cast<const char*>(encoded), static_cast<size_t>(length));
    std::free(encoded);
    return true;
}

} // namespace sdk
