#include "Resources/ImageLoader.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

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

bool loadTextureFile(const std::string& path, TextureDesc& out, std::string& error)
{
    // Prefer a pre-baked .oktex container when one exists next to the source
    // image, so compressed/16-bit formats are used at runtime on every backend.
    std::string resolved = path;
    if (path.size() < 6 || path.compare(path.size() - 6, 6, ".oktex") != 0) {
        size_t dot = path.find_last_of('.');
        std::string oktexPath = (dot == std::string::npos) ? (path + ".oktex")
                                                           : (path.substr(0, dot) + ".oktex");
        std::ifstream probe(oktexPath, std::ios::binary);
        if (probe) resolved = oktexPath;
    }

    // Try .oktex container first if the resolved path has that extension.
    if (resolved.size() >= 6 && resolved.compare(resolved.size() - 6, 6, ".oktex") == 0) {
        std::ifstream file(resolved, std::ios::binary);
        if (!file) { error = "failed to open '" + resolved + "'"; return false; }
        char magic[4];
        file.read(magic, 4);
        if (std::string(magic, 4) != "OKTX") { error = "bad magic in '" + resolved + "'"; return false; }
        auto readU32 = [&file]() { u32 v = 0; file.read(reinterpret_cast<char*>(&v), 4); return v; };
        u32 version = readU32();
        if (version != 1) { error = "unsupported .oktex version"; return false; }
        u32 fmt = readU32();
        u32 w = readU32();
        u32 h = readU32();
        u32 mips = readU32();
        u32 dataSize = readU32();
        if (w == 0 || h == 0 || dataSize == 0) { error = "invalid .oktex header"; return false; }
        std::vector<u8> data(dataSize);
        file.read(reinterpret_cast<char*>(data.data()), dataSize);
        if (!file) { error = "truncated .oktex data"; return false; }
        out.format = static_cast<TextureFormat>(fmt);
        out.width = static_cast<int>(w);
        out.height = static_cast<int>(h);
        out.mipLevels = static_cast<int>(mips == 0 ? 1 : mips);
        out.data = nullptr;
        // Store data in a heap buffer owned by... TextureDesc.data is a raw ptr.
        // Allocate and leak intentionally? Better: keep in static? We need lifetime.
        // Use a function-static cache keyed by path? Simpler: allocate with new[]
        // and never free (acceptable for textures loaded once at startup).
        u8* buf = new u8[dataSize];
        std::memcpy(buf, data.data(), dataSize);
        out.data = buf;
        out.dataSize = dataSize;
        out.filter = TextureFilter::Linear;
        return true;
    }

    // Fallback: decode as image -> RGBA8.
    ImageRGBA image;
    if (!loadImageRGBA(resolved, image, error)) return false;
    out.format = TextureFormat::RGBA8;
    out.width = image.width;
    out.height = image.height;
    out.mipLevels = 1;
    out.data = nullptr;
    if (!image.pixels.empty()) {
        size_t sz = image.pixels.size();
        u8* buf = new u8[sz];
        std::memcpy(buf, image.pixels.data(), sz);
        out.data = buf;
        out.dataSize = sz;
    }
    out.filter = TextureFilter::Linear;
    return true;
}

} // namespace ok
