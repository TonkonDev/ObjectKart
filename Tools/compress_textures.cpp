// Tools/compress_textures.cpp
// Offline VRAM texture compressor. Reads an image (PNG/JPEG/...) and writes
// an .oktex container the engine's ImageLoader can upload directly, using the
// best compressed format for the target platform.
//
// Build (desktop): g++ -std=c++17 -O2 -I../third_party Tools/compress_textures.cpp -o compress_textures
//
// Usage:
//   compress_textures --target pc|web|3ds|vita [--format bc1|bc3|rgb565|rgba5551|rgba8|etc1]
//                     [--input in.png] [--output out.oktex]
//
// 3DS ETC1 mode shells out to tex3ds.exe (must be on PATH) to produce the
// tiled ETC1 payload.

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define RGBCX_USE_SMALLER_TABLES 1
#define RGBCX_IMPLEMENTATION
#include "rgbcx.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static const char* magic = "OKTX";

struct Args {
    std::string target = "pc";
    std::string format;
    std::string input;
    std::string output;
};

static void usage() {
    std::fprintf(stderr,
        "Usage: compress_textures --target pc|web|3ds|vita [--format ...] --input in.png --output out.oktex\n");
}

static bool parseArgs(int argc, char** argv, Args& a) {
    for (int i = 1; i < argc; ++i) {
        std::string k = argv[i];
        if (k == "--target" && i + 1 < argc) { a.target = argv[++i]; }
        else if (k == "--format" && i + 1 < argc) { a.format = argv[++i]; }
        else if (k == "--input" && i + 1 < argc) { a.input = argv[++i]; }
        else if (k == "--output" && i + 1 < argc) { a.output = argv[++i]; }
        else { usage(); return false; }
    }
    if (a.input.empty() || a.output.empty()) { usage(); return false; }
    return true;
}

static std::string toLower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// Choose a default format per target if none given.
static std::string defaultFormat(const Args& a, bool hasAlpha) {
    if (!a.format.empty()) return a.format;
    if (a.target == "pc" || a.target == "web") return hasAlpha ? "bc3" : "bc1";
    if (a.target == "3ds") return hasAlpha ? "rgba5551" : "rgb565";
    if (a.target == "vita") return "rgba8";
    return "rgba8";
}

static bool writeOkTex(const std::string& path, uint32_t format, int w, int h, int mips,
                       const std::vector<uint8_t>& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(magic, 4);
    uint32_t version = 1;
    f.write(reinterpret_cast<const char*>(&version), 4);
    f.write(reinterpret_cast<const char*>(&format), 4);
    uint32_t uw = w, uh = h, um = mips, us = (uint32_t)data.size();
    f.write(reinterpret_cast<const char*>(&uw), 4);
    f.write(reinterpret_cast<const char*>(&uh), 4);
    f.write(reinterpret_cast<const char*>(&um), 4);
    f.write(reinterpret_cast<const char*>(&us), 4);
    f.write(reinterpret_cast<const char*>(data.data()), data.size());
    return (bool)f;
}

// TextureFormat enum values must match Engine/Rendering/TextureFormat.h
enum TF {
    TF_RGBA8 = 0,
    TF_RGB565 = 1,
    TF_RGBA4444 = 2,
    TF_RGBA5551 = 3,
    TF_LA8 = 4,
    TF_L8 = 5,
    TF_BC1 = 6,
    TF_BC3 = 7,
    TF_BC5 = 8,
    TF_ETC1 = 9,
    TF_ETC1A4 = 10,
    TF_ETC2_RGB8 = 11,
    TF_ETC2_RGBA8 = 12,
    TF_ASTC_4x4 = 13,
};

int main(int argc, char** argv) {
    Args a;
    if (!parseArgs(argc, argv, a)) return 1;

    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load(a.input.c_str(), &w, &h, &channels, 4);
    if (!pixels) {
        std::fprintf(stderr, "failed to load image: %s\n", stbi_failure_reason());
        return 1;
    }

    // Detect alpha usage.
    bool hasAlpha = false;
    for (int i = 0; i < w * h; ++i) {
        if (pixels[i * 4 + 3] < 255) { hasAlpha = true; break; }
    }

    rgbcx::init();
    std::string fmt = defaultFormat(a, hasAlpha);
    fmt = toLower(fmt);

    std::vector<uint8_t> outData;
    uint32_t outFormat = TF_RGBA8;

    if (fmt == "bc1") {
        outFormat = TF_BC1;
        int blocksX = (w + 3) / 4;
        int blocksY = (h + 3) / 4;
        outData.assign((size_t)blocksX * blocksY * 8, 0);
        for (int by = 0; by < blocksY; ++by) {
            for (int bx = 0; bx < blocksX; ++bx) {
                // Gather 4x4 block (clamp edges).
                uint8_t block[16][4];
                for (int py = 0; py < 4; ++py) {
                    for (int px = 0; px < 4; ++px) {
                        int x = std::min(bx * 4 + px, w - 1);
                        int y = std::min(by * 4 + py, h - 1);
                        const unsigned char* p = pixels + ((size_t)y * w + x) * 4;
                        block[py * 4 + px][0] = p[0];
                        block[py * 4 + px][1] = p[1];
                        block[py * 4 + px][2] = p[2];
                        block[py * 4 + px][3] = p[3];
                    }
                }
                uint8_t* dst = outData.data() + ((size_t)by * blocksX + bx) * 8;
                rgbcx::encode_bc1(dst, (const uint8_t*)block, 0);
            }
        }
    } else if (fmt == "bc3") {
        outFormat = TF_BC3;
        int blocksX = (w + 3) / 4;
        int blocksY = (h + 3) / 4;
        outData.assign((size_t)blocksX * blocksY * 16, 0);
        for (int by = 0; by < blocksY; ++by) {
            for (int bx = 0; bx < blocksX; ++bx) {
                uint8_t block[16][4];
                for (int py = 0; py < 4; ++py) {
                    for (int px = 0; px < 4; ++px) {
                        int x = std::min(bx * 4 + px, w - 1);
                        int y = std::min(by * 4 + py, h - 1);
                        const unsigned char* p = pixels + ((size_t)y * w + x) * 4;
                        block[py * 4 + px][0] = p[0];
                        block[py * 4 + px][1] = p[1];
                        block[py * 4 + px][2] = p[2];
                        block[py * 4 + px][3] = p[3];
                    }
                }
                uint8_t* dst = outData.data() + ((size_t)by * blocksX + bx) * 16;
                rgbcx::encode_bc3(dst, (const uint8_t*)block, 0);
            }
        }
    } else if (fmt == "rgb565") {
        outFormat = TF_RGB565;
        outData.resize((size_t)w * h * 2);
        for (int i = 0; i < w * h; ++i) {
            uint16_t v = ((pixels[i*4+0] >> 3) << 11) |
                         ((pixels[i*4+1] >> 2) << 5) |
                         (pixels[i*4+2] >> 3);
            outData[i*2+0] = v & 0xFF;
            outData[i*2+1] = (v >> 8) & 0xFF;
        }
    } else if (fmt == "rgba5551") {
        outFormat = TF_RGBA5551;
        outData.resize((size_t)w * h * 2);
        for (int i = 0; i < w * h; ++i) {
            uint16_t v = ((pixels[i*4+0] >> 3) << 11) |
                         ((pixels[i*4+1] >> 3) << 6) |
                         ((pixels[i*4+2] >> 3) << 1) |
                         (pixels[i*4+3] >> 7);
            outData[i*2+0] = v & 0xFF;
            outData[i*2+1] = (v >> 8) & 0xFF;
        }
    } else if (fmt == "etc1") {
        // Shell out to tex3ds for ETC1 tiling/compression.
        outFormat = hasAlpha ? TF_ETC1A4 : TF_ETC1;
        std::string tmpBin = a.output + ".tmp.bin";
        std::string cmd = "tex3ds -f " + std::string(hasAlpha ? "etc1a4" : "etc1") +
                          " -r -o \"" + tmpBin + "\" \"" + a.input + "\"";
        int rc = std::system(cmd.c_str());
        if (rc != 0) {
            std::fprintf(stderr, "tex3ds failed (rc=%d). Is tex3ds on PATH?\n", rc);
            stbi_image_free(pixels);
            return 1;
        }
        std::ifstream tf(tmpBin, std::ios::binary);
        if (!tf) {
            std::fprintf(stderr, "tex3ds produced no output\n");
            stbi_image_free(pixels);
            return 1;
        }
        tf.seekg(0, std::ios::end);
        size_t sz = (size_t)tf.tellg();
        tf.seekg(0, std::ios::beg);
        outData.resize(sz);
        tf.read(reinterpret_cast<char*>(outData.data()), sz);
        tf.close();
        std::remove(tmpBin.c_str());
    } else {
        // rgba8 (default): store raw RGBA8.
        outFormat = TF_RGBA8;
        outData.resize((size_t)w * h * 4);
        std::memcpy(outData.data(), pixels, outData.size());
    }

    stbi_image_free(pixels);

    if (!writeOkTex(a.output, outFormat, w, h, 1, outData)) {
        std::fprintf(stderr, "failed to write %s\n", a.output.c_str());
        return 1;
    }

    std::printf("wrote %s: format=%u size=%dx%d bytes=%zu\n",
                a.output.c_str(), outFormat, w, h, outData.size());
    return 0;
}