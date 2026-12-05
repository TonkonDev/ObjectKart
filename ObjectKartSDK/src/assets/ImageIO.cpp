#include "assets/ImageIO.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "stb_image.h"

#include "platform/PathUtil.h"

#include <cstring>

namespace sdk {
namespace {

// stb_image opens files with a narrow fopen, which fails for non-ASCII Windows
// paths (any user folder with Cyrillic, accented or CJK characters). Files are
// therefore read through the UTF-8 aware path layer and handed to stb as memory.
constexpr size_t kHeaderBytes = 64 * 1024;

} // namespace

bool isSupportedImageExtension(const std::string& extension)
{
    return extension == "png" || extension == "tga" || extension == "bmp" ||
           extension == "jpg" || extension == "jpeg";
}

bool loadImageRGBA(const std::string& path, ImageData& out, std::string& error)
{
    if (!fsx::exists(path)) {
        error = "File is missing: " + fsx::fileName(path);
        return false;
    }
    std::string bytes;
    std::string readError;
    if (!fsx::readTextFile(path, bytes, readError) || bytes.empty()) {
        error = "Image could not be read: " + fsx::fileName(path);
        return false;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                           static_cast<int>(bytes.size()), &width, &height,
                                           &channels, 4);
    if (!pixels || width <= 0 || height <= 0) {
        error = "Image could not be loaded: " + fsx::fileName(path);
        if (stbi_failure_reason()) error += std::string(" (") + stbi_failure_reason() + ")";
        return false;
    }
    out.width = width;
    out.height = height;
    out.rgba.assign(pixels, pixels + static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    stbi_image_free(pixels);
    return true;
}

bool readImageSize(const std::string& path, int& width, int& height)
{
    width = 0;
    height = 0;
    std::string head;
    std::string error;
    if (!fsx::readFileHead(path, kHeaderBytes, head, error) || head.empty()) return false;
    int channels = 0;
    if (!stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(head.data()),
                               static_cast<int>(head.size()), &width, &height, &channels)) {
        width = 0;
        height = 0;
        return false;
    }
    return width > 0 && height > 0;
}

} // namespace sdk
