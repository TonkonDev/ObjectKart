#pragma once

#include "Core/Types.h"

#include <cstddef>
#include <cstdint>

namespace ok {

// Sampler behaviour for uploaded textures. Pixel art (sprite atlases, the
// bitmap font) wants Nearest so texels stay square and neighbouring cells
// cannot bleed into a glyph; smooth art keeps the default Linear.
enum class TextureFilter {
    Linear,
    Nearest,
};

// GPU texture storage formats. Each maps to a native format on at least one
// backend; backends that cannot store a format transparently fall back to
// RGBA8 (see Renderer::supportsTextureFormat).
enum class TextureFormat {
    RGBA8,        // 4 bytes/pixel, uncompressed (universal)
    RGB565,       // 2 bytes/pixel, no alpha
    RGBA4444,     // 2 bytes/pixel, 4-bit alpha
    RGBA5551,     // 2 bytes/pixel, 1-bit alpha
    LA8,          // 2 bytes/pixel, luminance + alpha (3DS)
    L8,           // 1 byte/pixel, luminance (3DS)
    BC1,          // DXT1,  8 bytes per 4x4 block (RGB / 1-bit alpha)
    BC3,          // DXT5, 16 bytes per 4x4 block (RGBA)
    BC5,          // 16 bytes per 4x4 block (2-channel, e.g. normals)
    ETC1,         // 8 bytes per 4x4 block (RGB), + optional 4-bit alpha (ETC1A4)
    ETC1A4,       // ETC1 RGB + 4-bit alpha (3DS)
    ETC2_RGB8,    // 8 bytes per 4x4 block (RGB)
    ETC2_RGBA8,   // 16 bytes per 4x4 block (RGBA)
    ASTC_4x4,     // 16 bytes per 4x4 block (universal-ish)
};

inline bool isCompressedTextureFormat(TextureFormat format)
{
    switch (format) {
    case TextureFormat::BC1:
    case TextureFormat::BC3:
    case TextureFormat::BC5:
    case TextureFormat::ETC1:
    case TextureFormat::ETC1A4:
    case TextureFormat::ETC2_RGB8:
    case TextureFormat::ETC2_RGBA8:
    case TextureFormat::ASTC_4x4:
        return true;
    default:
        return false;
    }
}

// Bytes per pixel for uncompressed formats; for compressed formats this returns
// 0 (use blockSizeBytes + blockDims instead).
inline int uncompressedBytesPerPixel(TextureFormat format)
{
    switch (format) {
    case TextureFormat::RGBA8: return 4;
    case TextureFormat::RGB565:
    case TextureFormat::RGBA4444:
    case TextureFormat::RGBA5551:
    case TextureFormat::LA8:   return 2;
    case TextureFormat::L8:    return 1;
    default:                  return 0;
    }
}

inline int compressedBlockBytes(TextureFormat format)
{
    switch (format) {
    case TextureFormat::BC1:
    case TextureFormat::ETC1:
    case TextureFormat::ETC1A4:
    case TextureFormat::ETC2_RGB8:
        return 8;
    case TextureFormat::BC3:
    case TextureFormat::BC5:
    case TextureFormat::ETC2_RGBA8:
    case TextureFormat::ASTC_4x4:
        return 16;
    default:
        return 0;
    }
}

// Block dimensions (width, height) in texels.
inline void compressedBlockDims(TextureFormat format, int& bw, int& bh)
{
    (void)format;
    bw = 4;
    bh = 4;
}

// Number of bytes needed to store a (width x height) image in `format`.
// For compressed formats, dimensions are rounded up to the block size.
inline size_t textureStorageSize(TextureFormat format, int width, int height)
{
    if (width <= 0 || height <= 0) return 0;
    if (isCompressedTextureFormat(format)) {
        int bw = 4, bh = 4;
        compressedBlockDims(format, bw, bh);
        const int blocksX = (width + bw - 1) / bw;
        const int blocksY = (height + bh - 1) / bh;
        return static_cast<size_t>(blocksX) * blocksY * compressedBlockBytes(format);
    }
    return static_cast<size_t>(width) * height * uncompressedBytesPerPixel(format);
}

// A self-contained texture description. `data` points at `dataSize` bytes of
// texel/block data in `format` layout (top-down rows for uncompressed; block
// order for compressed). Empty data means "allocate only".
struct TextureDesc {
    TextureFormat format = TextureFormat::RGBA8;
    int width = 0;
    int height = 0;
    int mipLevels = 1;
    const u8* data = nullptr;
    size_t dataSize = 0;
    TextureFilter filter = TextureFilter::Linear;
};

} // namespace ok