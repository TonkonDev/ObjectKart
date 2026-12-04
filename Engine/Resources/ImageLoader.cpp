#include "Resources/ImageLoader.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "stb_image.h"

namespace ok {

bool loadImageRGBA(const std::string& path, ImageRGBA& out, std::string& error)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!pixels) {
        error = std::string("failed to load image '") + path + "': " +
                (stbi_failure_reason() ? stbi_failure_reason() : "unknown error");
        return false;
    }
    out.width = width;
    out.height = height;
    out.pixels.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    stbi_image_free(pixels);
    return true;
}

} // namespace ok
