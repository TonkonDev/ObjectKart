#include "Citro3DRenderer.h"

#include "Core/Log.h"
#include "mesh_shbin.h"
#include "vshader_shbin.h"

#include <3ds.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ok {

namespace {
constexpr f32 kNearW = 0.08f;

#define DISPLAY_TRANSFER_FLAGS                                                                    \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |               \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

// Exact in-tile permutation used by tex3ds (two levels of "foursome" swaps).
// A 64-entry lookup maps a row-major source texel to its GPU destination.
// Verified against `tex3ds -f rgba8888 -r` output for a 16x16 image.
const u8* swizzleLut()
{
    static u8 lut[64];
    static bool initialized = false;
    if (initialized) return lut;

    static const u8 table[12][4] = {
        {2, 8, 16, 4},   {3, 9, 17, 5},   {6, 10, 24, 20}, {7, 11, 25, 21},
        {14, 26, 28, 22}, {15, 27, 29, 23}, {34, 40, 48, 36}, {35, 41, 49, 37},
        {38, 42, 56, 52}, {39, 43, 57, 53}, {46, 58, 60, 54}, {47, 59, 61, 55},
    };
    u8 pixels[64];
    for (int i = 0; i < 64; ++i) pixels[i] = static_cast<u8>(i);
    for (const auto& entry : table) {
        const u8 tmp = pixels[entry[0]];
        pixels[entry[0]] = pixels[entry[1]];
        pixels[entry[1]] = pixels[entry[2]];
        pixels[entry[2]] = pixels[entry[3]];
        pixels[entry[3]] = tmp;
    }
    const int pairs[4][2] = {{12, 18}, {13, 19}, {44, 50}, {45, 51}};
    for (const auto& pair : pairs) {
        const u8 tmp = pixels[pair[0]];
        pixels[pair[0]] = pixels[pair[1]];
        pixels[pair[1]] = tmp;
    }
    for (int destination = 0; destination < 64; ++destination) {
        lut[pixels[destination]] = static_cast<u8>(destination);
    }
    initialized = true;
    return lut;
}

struct MeshGPUVertex {
    f32 px, py, pz;
    f32 nx, ny, nz;
    f32 r, g, b, a;
    f32 u, v;
};

C3D_Mtx toC3D(const Mat4& matrix)
{
    // Mat4 is row-vector (translation in row 3) and indexed as m[row * 4 + col].
    // Citro3D's shaders consume a column-vector matrix (translation in column 3),
    // so this transposes. It must also write through the x/y/z/w fields because
    // C3D_FVec stores its components in memory as (w, z, y, x): copying the raw
    // floats scrambles every row, which is why the world never appeared.
    C3D_Mtx result;
    for (int column = 0; column < 4; ++column) {
        result.r[column].x = matrix.m[0 * 4 + column];
        result.r[column].y = matrix.m[1 * 4 + column];
        result.r[column].z = matrix.m[2 * 4 + column];
        result.r[column].w = matrix.m[3 * 4 + column];
    }
    return result;
}

int nextPowerOfTwo(int value)
{
    int result = 8;
    while (result < value && result < 1024) result <<= 1;
    return result;
}

u32 toClearColor(const Color& color)
{
    const u32 r = static_cast<u32>(clampf(color.r, 0.0f, 1.0f) * 255.0f + 0.5f);
    const u32 g = static_cast<u32>(clampf(color.g, 0.0f, 1.0f) * 255.0f + 0.5f);
    const u32 b = static_cast<u32>(clampf(color.b, 0.0f, 1.0f) * 255.0f + 0.5f);
    const u32 a = static_cast<u32>(clampf(color.a, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (r << 24) | (g << 16) | (b << 8) | a;
}
} // namespace

Citro3DRenderer::TextureData* Citro3DRenderer::textureFor(TextureHandle handle)
{
    if (handle == kInvalidTexture || handle > textures_.size()) return nullptr;
    TextureData& data = textures_[handle - 1];
    return data.alive ? &data : nullptr;
}

const Citro3DRenderer::TextureData* Citro3DRenderer::textureFor(TextureHandle handle) const
{
    if (handle == kInvalidTexture || handle > textures_.size()) return nullptr;
    const TextureData& data = textures_[handle - 1];
    return data.alive ? &data : nullptr;
}

C3D_Tex* Citro3DRenderer::textureObject(TextureHandle handle)
{
    TextureData* data = textureFor(handle);
    if (data) return &data->tex;
    return whiteReady_ ? &whiteTex_ : nullptr;
}

bool Citro3DRenderer::init(void* nativeWindow, int width, int height)
{
    (void)nativeWindow;
    shutdown();

    width_ = width > 0 ? std::min(width, 400) : 400;
    height_ = height > 0 ? std::min(height, 240) : 240;

    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        log::error("3DS: Citro3D initialization failed");
        return false;
    }

    // libctru/SDL may leave the LCD double buffered. Citro3D renders into a
    // single framebuffer, so an alternating LCD buffer would show a frame the
    // game never wrote.
    gfxSetDoubleBuffering(GFX_TOP, false);
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);

    target_ = C3D_RenderTargetCreate(height_, width_, GPU_RB_RGBA8,
                                     GPU_RB_DEPTH24_STENCIL8);
    if (!target_) {
        log::error("3DS: could not create Citro3D render target");
        C3D_Fini();
        return false;
    }
    C3D_RenderTargetSetOutput(target_, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
    log::info("3DS: render target " + std::to_string(width_) + "x" + std::to_string(height_) +
              " framebuffer " + std::to_string(target_->frameBuf.width) + "x" +
              std::to_string(target_->frameBuf.height));

    dvlb_ = DVLB_ParseFile(const_cast<u32*>(reinterpret_cast<const u32*>(vshader_shbin)),
                           vshader_shbin_size);
    if (!dvlb_) {
        log::error("3DS: could not parse the embedded vertex shader");
        C3D_RenderTargetDelete(target_);
        target_ = nullptr;
        C3D_Fini();
        return false;
    }
    shaderProgramInit(&program_);
    shaderProgramSetVsh(&program_, &dvlb_->DVLE[0]);
    programReady_ = true;

    AttrInfo_Init(&spriteAttrs_);
    AttrInfo_AddLoader(&spriteAttrs_, 0, GPU_FLOAT, 4); // clip-space position
    AttrInfo_AddLoader(&spriteAttrs_, 1, GPU_FLOAT, 2); // texture coordinate
    AttrInfo_AddLoader(&spriteAttrs_, 2, GPU_FLOAT, 4); // vertex color

    meshDvlb_ = DVLB_ParseFile(const_cast<u32*>(reinterpret_cast<const u32*>(mesh_shbin)),
                               mesh_shbin_size);
    if (!meshDvlb_) {
        log::error("3DS: could not parse the embedded mesh shader");
        shutdown();
        return false;
    }
    shaderProgramInit(&meshProgram_);
    shaderProgramSetVsh(&meshProgram_, &meshDvlb_->DVLE[0]);
    meshProgramReady_ = true;
    uMvp_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "mvp");
    uModel_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "model");
    uLightDir_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "lightDir");
    uTint_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "tint");
    uUvScale_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "uvScale");
    uLightParams_ = shaderInstanceGetUniformLocation(meshProgram_.vertexShader, "lightParams");
#ifdef OK_3DS_DEBUG
    log::info("3DS mesh uniforms: mvp=" + std::to_string(uMvp_) + " model=" +
              std::to_string(uModel_) + " light=" + std::to_string(uLightDir_) +
              " tint=" + std::to_string(uTint_) + " uv=" + std::to_string(uUvScale_) +
              " params=" + std::to_string(uLightParams_));
#endif // OK_3DS_DEBUG

    AttrInfo_Init(&meshAttrs_);
    AttrInfo_AddLoader(&meshAttrs_, 0, GPU_FLOAT, 3); // position
    AttrInfo_AddLoader(&meshAttrs_, 1, GPU_FLOAT, 3); // normal
    AttrInfo_AddLoader(&meshAttrs_, 2, GPU_FLOAT, 4); // color
    AttrInfo_AddLoader(&meshAttrs_, 3, GPU_FLOAT, 2); // texture coordinate

    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);

    // A white 8x8 texture lets untextured meshes and UI rectangles use the
    // same shader path as textured geometry.
    if (C3D_TexInit(&whiteTex_, 8, 8, GPU_RGBA8)) {
        u8 white[8 * 8 * 4];
        std::memset(white, 255, sizeof(white));
        C3D_TexUpload(&whiteTex_, white);
        C3D_TexSetFilter(&whiteTex_, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&whiteTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexFlush(&whiteTex_);
        whiteReady_ = true;
    }

    vboCapacity_ = 2 * 1024 * 1024;
    vbo_ = linearAlloc(vboCapacity_);
    if (!vbo_) {
        log::error("3DS: could not allocate the Citro3D vertex buffer");
        shutdown();
        return false;
    }

    meshes_.clear();
    textures_.clear();
    triangles_.reserve(8192);
    uiTriangles_.reserve(1024);
    batch_.reserve(8192);
    stats_ = RenderStats();
    log::info("3DS: Citro3D hardware renderer ready");
    return true;
}

void Citro3DRenderer::shutdown()
{
    for (TextureData& texture : textures_) {
        if (texture.alive) C3D_TexDelete(&texture.tex);
        texture.alive = false;
    }
    textures_.clear();
    for (MeshData& mesh : meshes_) {
        if (mesh.gpuVertices) linearFree(mesh.gpuVertices);
        mesh.gpuVertices = nullptr;
    }
    meshes_.clear();
    triangles_.clear();
    uiTriangles_.clear();
    batch_.clear();

    if (whiteReady_) {
        C3D_TexDelete(&whiteTex_);
        whiteReady_ = false;
    }
    if (vbo_) {
        linearFree(vbo_);
        vbo_ = nullptr;
    }
    vboCapacity_ = 0;
    vboUsed_ = 0;

    if (programReady_) {
        shaderProgramFree(&program_);
        programReady_ = false;
    }
    if (dvlb_) {
        DVLB_Free(dvlb_);
        dvlb_ = nullptr;
    }
    if (meshProgramReady_) {
        shaderProgramFree(&meshProgram_);
        meshProgramReady_ = false;
    }
    if (meshDvlb_) {
        DVLB_Free(meshDvlb_);
        meshDvlb_ = nullptr;
    }
    if (target_) {
        C3D_RenderTargetDelete(target_);
        target_ = nullptr;
    }
    C3D_Fini();
    width_ = 0;
    height_ = 0;
}

MeshHandle Citro3DRenderer::createMesh(const std::vector<Vertex>& vertices,
                                       const std::vector<u32>& indices)
{
    if (!programReady_ || vertices.empty() || indices.empty()) return kInvalidMesh;
    std::vector<MeshGPUVertex> gpu;
    gpu.reserve(indices.size());
    for (u32 index : indices) {
        if (index >= vertices.size()) continue;
        const Vertex& source = vertices[index];
        MeshGPUVertex vertex;
        vertex.px = source.pos.x;
        vertex.py = source.pos.y;
        vertex.pz = source.pos.z;
        vertex.nx = source.normal.x;
        vertex.ny = source.normal.y;
        vertex.nz = source.normal.z;
        vertex.r = source.color.r;
        vertex.g = source.color.g;
        vertex.b = source.color.b;
        vertex.a = source.color.a;
        vertex.u = source.uv.x;
        vertex.v = source.uv.y;
        gpu.push_back(vertex);
    }
    if (gpu.empty()) return kInvalidMesh;

    MeshData mesh;
    mesh.vertices = vertices;
    mesh.indices = indices;
    mesh.gpuVertexCount = static_cast<int>(gpu.size());
    mesh.gpuVertices = linearAlloc(gpu.size() * sizeof(MeshGPUVertex));
    if (!mesh.gpuVertices) return kInvalidMesh;
    std::memcpy(mesh.gpuVertices, gpu.data(), gpu.size() * sizeof(MeshGPUVertex));
    mesh.alive = true;
    meshes_.push_back(std::move(mesh));
    return static_cast<MeshHandle>(meshes_.size());
}

void Citro3DRenderer::destroyMesh(MeshHandle mesh)
{
    if (mesh == kInvalidMesh || mesh > meshes_.size()) return;
    MeshData& data = meshes_[mesh - 1];
    data.alive = false;
    if (data.gpuVertices) linearFree(data.gpuVertices);
    data.gpuVertices = nullptr;
    data.gpuVertexCount = 0;
    data.vertices.clear();
    data.indices.clear();
}

TextureHandle Citro3DRenderer::createTexture(const u8* rgba, int width, int height,
                                             TextureFilter filter)
{
    if (!programReady_ || !rgba || width <= 0 || height <= 0) return kInvalidTexture;

    std::vector<u8> scaled;
    if (width > 1024 || height > 1024) {
        const f32 scale = minf(1024.0f / static_cast<f32>(width),
                               1024.0f / static_cast<f32>(height));
        const int scaledWidth = std::max(1, static_cast<int>(static_cast<f32>(width) * scale));
        const int scaledHeight = std::max(1, static_cast<int>(static_cast<f32>(height) * scale));
        scaled.resize(static_cast<size_t>(scaledWidth * scaledHeight * 4));
        for (int y = 0; y < scaledHeight; ++y) {
            const int sourceY = y * height / scaledHeight;
            for (int x = 0; x < scaledWidth; ++x) {
                const int sourceX = x * width / scaledWidth;
                const u8* source = rgba + (static_cast<size_t>(sourceY) * width + sourceX) * 4;
                u8* dest = scaled.data() + (static_cast<size_t>(y) * scaledWidth + x) * 4;
                dest[0] = source[0];
                dest[1] = source[1];
                dest[2] = source[2];
                dest[3] = source[3];
            }
        }
        log::warn("3DS texture " + std::to_string(width) + "x" + std::to_string(height) +
                  " downscaled to " + std::to_string(scaledWidth) + "x" +
                  std::to_string(scaledHeight));
        rgba = scaled.data();
        width = scaledWidth;
        height = scaledHeight;
    }

    // PICA200 textures are power-of-two. Pad the image and remember the
    // fraction of the texture that contains real pixels so UVs stay correct.
    const int potWidth = nextPowerOfTwo(width);
    const int potHeight = nextPowerOfTwo(height);
    std::vector<u8> padded(static_cast<size_t>(potWidth * potHeight * 4), 0);
    for (int y = 0; y < height; ++y) {
        std::memcpy(padded.data() + static_cast<size_t>(y * potWidth) * 4,
                    rgba + static_cast<size_t>(y * width) * 4,
                    static_cast<size_t>(width) * 4);
    }

    // C3D_TexUpload is a plain memcpy into GPU memory. PICA200 textures must
    // already be in 8x8 Morton-tiled order, and RGBA8 texels are stored as
    // A,B,G,R rather than the RGBA byte order used by the content loader.
    std::vector<u32> tiled(static_cast<size_t>(potWidth * potHeight));
    const u8* lut = swizzleLut();
    for (int y = 0; y < potHeight; ++y) {
        for (int x = 0; x < potWidth; ++x) {
            const u8* source = padded.data() + (static_cast<size_t>(y) * potWidth + x) * 4;
            const u32 texel = (static_cast<u32>(source[3]) << 24) |
                              (static_cast<u32>(source[2]) << 16) |
                              (static_cast<u32>(source[1]) << 8) |
                              static_cast<u32>(source[0]);
            const u32 tile = ((y >> 3) * (potWidth >> 3) + (x >> 3)) * 64;
            const u32 offset = tile + lut[(y & 7) * 8 + (x & 7)];
            tiled[offset] = texel;
        }
    }

    TextureData data;
    if (!C3D_TexInit(&data.tex, static_cast<u16>(potWidth), static_cast<u16>(potHeight),
                     GPU_RGBA8)) {
        log::warn("3DS: Citro3D texture allocation failed");
        return kInvalidTexture;
    }
    C3D_TexUpload(&data.tex, tiled.data());
    C3D_TexSetFilter(&data.tex, filter == TextureFilter::Nearest ? GPU_NEAREST : GPU_LINEAR,
                     filter == TextureFilter::Nearest ? GPU_NEAREST : GPU_LINEAR);
    C3D_TexSetWrap(&data.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&data.tex);
    data.alive = true;
    data.uScale = static_cast<f32>(width) / static_cast<f32>(potWidth);
    data.vScale = static_cast<f32>(height) / static_cast<f32>(potHeight);
    textures_.push_back(data);
    return static_cast<TextureHandle>(textures_.size());
}

bool Citro3DRenderer::supportsTextureFormat(TextureFormat format) const
{
    switch (format) {
    case TextureFormat::RGBA8:
    case TextureFormat::RGB565:
    case TextureFormat::RGBA4444:
    case TextureFormat::RGBA5551:
    case TextureFormat::LA8:
    case TextureFormat::L8:
        return true;
    default:
        return false;
    }
}

TextureHandle Citro3DRenderer::createTexture(const TextureDesc& desc)
{
    if (desc.width <= 0 || desc.height <= 0 || !programReady_) return kInvalidTexture;

    if (desc.format == TextureFormat::RGBA8) {
        if (desc.data) return createTexture(desc.data, desc.width, desc.height, desc.filter);
        return kInvalidTexture;
    }
    if (!supportsTextureFormat(desc.format)) return kInvalidTexture;

    // Obtain RGBA8 source (downscale if needed), converting to 16-bit storage.
    const u8* rgba = desc.data;
    int width = desc.width;
    int height = desc.height;
    std::vector<u8> downscaled;
    if (rgba && (width > 1024 || height > 1024)) {
        const f32 scale = minf(1024.0f / static_cast<f32>(width),
                               1024.0f / static_cast<f32>(height));
        const int sw = std::max(1, static_cast<int>(static_cast<f32>(width) * scale));
        const int sh = std::max(1, static_cast<int>(static_cast<f32>(height) * scale));
        downscaled.resize(static_cast<size_t>(sw * sh * 4));
        for (int y = 0; y < sh; ++y) {
            const int sy = y * height / sh;
            for (int x = 0; x < sw; ++x) {
                const int sx = x * width / sw;
                const u8* s = rgba + (static_cast<size_t>(sy) * width + sx) * 4;
                u8* d = downscaled.data() + (static_cast<size_t>(y) * sw + x) * 4;
                d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
            }
        }
        rgba = downscaled.data();
        width = sw;
        height = sh;
    }

    // Determine source pixel format: if desc.dataSize matches 16-bit, treat as
    // already-packed 16-bit (little-endian); otherwise convert from RGBA8.
    const bool srcIsRGBA8 = (!rgba) ? false : (desc.dataSize == 0 ? true :
        (desc.dataSize == static_cast<size_t>(desc.width) * desc.height * 4));

    const int potWidth = nextPowerOfTwo(width);
    const int potHeight = nextPowerOfTwo(height);

    std::vector<u16> tiled(static_cast<size_t>(potWidth * potHeight), 0);
    auto convertPixel = [&](const u8* p) -> u16 {
        switch (desc.format) {
        case TextureFormat::RGB565:
            return static_cast<u16>(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3));
        case TextureFormat::RGBA4444:
            return static_cast<u16>(((p[0] >> 4) << 12) | ((p[1] >> 4) << 8) | ((p[2] >> 4) << 4) | (p[3] >> 4));
        case TextureFormat::RGBA5551:
            return static_cast<u16>(((p[0] >> 3) << 11) | ((p[1] >> 3) << 6) | ((p[2] >> 3) << 1) | (p[3] >> 7));
        case TextureFormat::LA8:
            return static_cast<u16>((p[0] << 8) | p[3]);
        case TextureFormat::L8:
            return static_cast<u16>(p[0]);
        default:
            return 0;
        }
    };

    // Build a linear (non-tiled) source buffer of u16.
    std::vector<u16> linear(static_cast<size_t>(width * height), 0);
    if (srcIsRGBA8 && rgba) {
        for (int i = 0; i < width * height; ++i) {
            linear[i] = convertPixel(rgba + static_cast<size_t>(i) * 4);
        }
    } else if (desc.data && desc.dataSize >= static_cast<size_t>(width) * height * 2) {
        const u16* src16 = reinterpret_cast<const u16*>(desc.data);
        for (int i = 0; i < width * height; ++i) linear[i] = src16[i];
    } else {
        return kInvalidTexture;
    }

    // Tile into 8x8 Morton blocks of u16 using the same LUT as RGBA8.
    const u8* lut = swizzleLut();
    for (int y = 0; y < potHeight; ++y) {
        for (int x = 0; x < potWidth; ++x) {
            u16 value = 0;
            if (x < width && y < height) value = linear[static_cast<size_t>(y) * width + x];
            const u32 tile = ((y >> 3) * (potWidth >> 3) + (x >> 3)) * 64;
            const u32 offset = tile + lut[(y & 7) * 8 + (x & 7)];
            tiled[offset] = value;
        }
    }

    GPU_TEXCOLOR gpuFormat = GPU_RGBA8;
    switch (desc.format) {
    case TextureFormat::RGB565: gpuFormat = GPU_RGB565; break;
    case TextureFormat::RGBA4444: gpuFormat = GPU_RGBA8; break; // PICA has no RGBA4444; fall back
    case TextureFormat::RGBA5551: gpuFormat = GPU_RGBA5551; break;
    case TextureFormat::LA8: gpuFormat = GPU_LA8; break;
    case TextureFormat::L8: gpuFormat = GPU_L8; break;
    default: gpuFormat = GPU_RGBA8; break;
    }
    // RGBA4444 not natively supported on PICA; expand to RGBA8 instead.
    if (desc.format == TextureFormat::RGBA4444) {
        // Re-run as RGBA8 by expanding.
        std::vector<u8> rgba8(static_cast<size_t>(potWidth * potHeight * 4), 0);
        // build from linear? linear holds 16-bit packed; expand back is lossy. Instead convert source.
        // Simpler: redo conversion to RGBA8 from original source.
        // Fall back to the standard RGBA8 path using original data.
        if (desc.data) return createTexture(desc.data, desc.width, desc.height, desc.filter);
        return kInvalidTexture;
    }

    TextureData data;
    if (!C3D_TexInit(&data.tex, static_cast<u16>(potWidth), static_cast<u16>(potHeight), gpuFormat)) {
        log::warn("3DS: Citro3D texture allocation failed");
        return kInvalidTexture;
    }
    C3D_TexUpload(&data.tex, tiled.data());
    C3D_TexSetFilter(&data.tex, desc.filter == TextureFilter::Nearest ? GPU_NEAREST : GPU_LINEAR,
                     desc.filter == TextureFilter::Nearest ? GPU_NEAREST : GPU_LINEAR);
    C3D_TexSetWrap(&data.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexFlush(&data.tex);
    data.alive = true;
    data.uScale = static_cast<f32>(width) / static_cast<f32>(potWidth);
    data.vScale = static_cast<f32>(height) / static_cast<f32>(potHeight);
    textures_.push_back(data);
    return static_cast<TextureHandle>(textures_.size());
}

void Citro3DRenderer::destroyTexture(TextureHandle texture)
{
    if (texture == kInvalidTexture || texture > textures_.size()) return;
    TextureData& data = textures_[texture - 1];
    if (data.alive) C3D_TexDelete(&data.tex);
    data.alive = false;
}

void Citro3DRenderer::beginFrame(const Color& clearColor)
{
    if (!isReady()) return;
    stats_ = RenderStats();
    triangles_.clear();
    uiTriangles_.clear();
    vboUsed_ = 0;

    // C3D_FRAME_NONBLOCK fails when the previous frame is still on the GPU.
    // Continuing anyway would append commands to a buffer that was never
    // started, so skip the whole frame instead.
    if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) {
        frameSkipped_ = true;
        return;
    }
    frameSkipped_ = false;
    C3D_RenderTargetClear(target_, C3D_CLEAR_ALL, toClearColor(clearColor), 0);
    C3D_FrameDrawOn(target_);
    C3D_BindProgram(&program_);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
}

void Citro3DRenderer::setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye)
{
    (void)eye;
    view_ = view;
    projection_ = projection;
    // 3DS framebuffers are stored rotated 90 degrees. Rotate clip space
    // counter-clockwise so the scene is upright on the physical screen.
    Mat4 tilt;
    tilt.m[0] = 0.0f;
    tilt.m[1] = -1.0f;
    tilt.m[4] = 1.0f;
    tilt.m[5] = 0.0f;

    // PICA200 clips depth to [-w, 0] and maps that range to a 0..1 depth
    // buffer, while the engine's projection produces the OpenGL [-w, w] range.
    // Without this remap every fragment past the middle of the frustum is
    // clipped away and the world never appears.
    Mat4 depth;
    depth.m[10] = 0.5f;
    depth.m[14] = -0.5f;

    viewProj_ = view_ * projection_ * depth * tilt;
    cameraRight_ = Vec3(view_.m[0], view_.m[4], view_.m[8]);
    if (lengthSq(cameraRight_) < 1e-5f) cameraRight_ = Vec3(1.0f, 0.0f, 0.0f);
    cameraRight_ = normalize(cameraRight_);
}

Citro3DRenderer::ClipVertex Citro3DRenderer::transformPoint(const Vec3& position,
                                                            const Vec2& uv,
                                                            const Color& color) const
{
    ClipVertex out;
    out.x = position.x * viewProj_.m[0] + position.y * viewProj_.m[4] +
            position.z * viewProj_.m[8] + viewProj_.m[12];
    out.y = position.x * viewProj_.m[1] + position.y * viewProj_.m[5] +
            position.z * viewProj_.m[9] + viewProj_.m[13];
    out.z = position.x * viewProj_.m[2] + position.y * viewProj_.m[6] +
            position.z * viewProj_.m[10] + viewProj_.m[14];
    out.w = position.x * viewProj_.m[3] + position.y * viewProj_.m[7] +
            position.z * viewProj_.m[11] + viewProj_.m[15];
    out.uv = uv;
    out.color = color;
    return out;
}

void Citro3DRenderer::pushTriangle(const ClipVertex& a, const ClipVertex& b,
                                   const ClipVertex& c, TextureHandle texture, bool additive)
{
    if (width_ <= 0 || height_ <= 0) return;
    DrawTriangle triangle;
    triangle.texture = texture;
    triangle.additive = additive;
    // Sort back-to-front. Using the nearest (minimum) clip-space w is more
    // conservative than the average for large triangles and avoids a far
    // triangle being drawn after a closer one that shares its vertices.
    triangle.depth = std::min(std::min(a.w, b.w), c.w);
    triangle.v[0] = a;
    triangle.v[1] = b;
    triangle.v[2] = c;
    triangles_.push_back(triangle);
    ++stats_.triangles;
}

void Citro3DRenderer::pushClippedTriangle(const ClipVertex& a, const ClipVertex& b,
                                          const ClipVertex& c, TextureHandle texture,
                                          bool additive)
{
    const ClipVertex* input[3] = {&a, &b, &c};
    ClipVertex output[4];
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        const ClipVertex& current = *input[i];
        const ClipVertex& next = *input[(i + 1) % 3];
        const bool currentInside = current.w >= kNearW;
        const bool nextInside = next.w >= kNearW;
        if (currentInside) output[count++] = current;
        if (currentInside != nextInside) {
            const f32 denom = next.w - current.w;
            const f32 t = std::fabs(denom) > 1e-6f ? (kNearW - current.w) / denom : 0.0f;
            ClipVertex hit;
            hit.x = current.x + (next.x - current.x) * t;
            hit.y = current.y + (next.y - current.y) * t;
            hit.z = current.z + (next.z - current.z) * t;
            hit.w = kNearW;
            hit.uv = Vec2(current.uv.x + (next.uv.x - current.uv.x) * t,
                          current.uv.y + (next.uv.y - current.uv.y) * t);
            hit.color = lerpColor(current.color, next.color, t);
            output[count++] = hit;
        }
        if (count >= 4) break;
    }
    if (count == 3) {
        pushTriangle(output[0], output[1], output[2], texture, additive);
    } else if (count == 4) {
        pushTriangle(output[0], output[1], output[2], texture, additive);
        pushTriangle(output[0], output[2], output[3], texture, additive);
    }
}

void Citro3DRenderer::pushQuad(const ClipVertex& tl, const ClipVertex& tr,
                               const ClipVertex& br, const ClipVertex& bl,
                               TextureHandle texture, bool additive)
{
    pushClippedTriangle(tl, tr, br, texture, additive);
    pushClippedTriangle(tl, br, bl, texture, additive);
}

void Citro3DRenderer::pushUI(const ClipVertex& a, const ClipVertex& b,
                             const ClipVertex& c, TextureHandle texture)
{
    DrawTriangle triangle;
    triangle.v[0] = a;
    triangle.v[1] = b;
    triangle.v[2] = c;
    triangle.texture = texture;
    uiTriangles_.push_back(triangle);
    stats_.triangles += 1;
}

void Citro3DRenderer::drawMesh(MeshHandle mesh, const Mat4& model, const Material& material)
{
    if (!meshProgramReady_ || mesh == kInvalidMesh || mesh > meshes_.size()) return;
    const MeshData& data = meshes_[mesh - 1];
    if (!data.alive || !data.gpuVertices || data.gpuVertexCount == 0) return;

    const TextureData* textureData = textureFor(material.texture);
    C3D_Tex* tex = textureObject(material.texture);
    if (!tex) return;
    const f32 uScale = textureData ? textureData->uScale : 1.0f;
    const f32 vScale = textureData ? textureData->vScale : 1.0f;

    // Row-vector convention: the model transform is applied first, so the
    // composite is model * viewProj. Multiplying the other way round only works
    // for identity models, which is why the track drew and every kart vanished.
    const Mat4 mvp = model * viewProj_;
    C3D_Mtx c3dMvp = toC3D(mvp);
    C3D_Mtx c3dModel = toC3D(model);

    C3D_SetAttrInfo(&meshAttrs_);
    C3D_BindProgram(&meshProgram_);
    C3D_BufInfo* bufInfo = C3D_GetBufInfo();
    BufInfo_Init(bufInfo);
    BufInfo_Add(bufInfo, data.gpuVertices, sizeof(MeshGPUVertex), 4, 0x3210);
    C3D_TexBind(0, tex);
    C3D_AlphaTest(true, GPU_GREATER, 0);
    // PICA depth is reversed relative to OpenGL: the remap above maps near to
    // -1 and far to 0, which the hardware stores as near = 1, far = 0. GEQUAL
    // therefore keeps the closest fragment, and clearing to 0 means "infinitely
    // far" so the clear value never occludes anything.
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);

    static const Vec3 sun = normalize(Vec3(0.35f, 0.82f, 0.45f));
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp_, &c3dMvp);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uModel_, &c3dModel);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uLightDir_, sun.x, sun.y, sun.z, 0.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uTint_, material.tint.r, material.tint.g,
                  material.tint.b, material.tint.a);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uUvScale_, uScale, vScale, 0.0f, 0.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uLightParams_, material.unlit ? 0.0f : 1.0f,
                  material.unlit ? 1.0f : 0.0f, 0.0f, 0.0f);
    C3D_DrawArrays(GPU_TRIANGLES, 0, data.gpuVertexCount);
    ++stats_.drawCalls;
    stats_.triangles += data.gpuVertexCount / 3;
    ++stats_.visibleObjects;
}

void Citro3DRenderer::drawBillboard(TextureHandle texture, const Vec3& position, f32 width,
                                    f32 height, const Vec2& pivot, const Rect& uv,
                                    const Color& tint, f32 rotationRadians, bool additive)
{
    const TextureData* textureData = textureFor(texture);
    if (!isReady() || !textureData) return;

    Vec3 right(cameraRight_.x, 0.0f, cameraRight_.z);
    if (lengthSq(right) < 1e-5f) right = Vec3(1.0f, 0.0f, 0.0f);
    right = normalize(right);
    const Vec3 up(0.0f, 1.0f, 0.0f);

    const f32 cr = std::cos(rotationRadians);
    const f32 sr = std::sin(rotationRadians);
    auto corner = [&](f32 x, f32 y) {
        const f32 rx = x * cr - y * sr;
        const f32 ry = x * sr + y * cr;
        return position + right * rx + up * ry;
    };

    const f32 left = -pivot.x * width;
    const f32 rightEdge = (1.0f - pivot.x) * width;
    const f32 top = pivot.y * height;
    const f32 bottom = -(1.0f - pivot.y) * height;

    const f32 sx = textureData->uScale;
    const f32 sy = textureData->vScale;
    const Vec2 uvTL(uv.x * sx, uv.y * sy);
    const Vec2 uvTR((uv.x + uv.w) * sx, uv.y * sy);
    const Vec2 uvBR((uv.x + uv.w) * sx, (uv.y + uv.h) * sy);
    const Vec2 uvBL(uv.x * sx, (uv.y + uv.h) * sy);
    const ClipVertex tl = transformPoint(corner(left, top), uvTL, tint);
    const ClipVertex tr = transformPoint(corner(rightEdge, top), uvTR, tint);
    const ClipVertex br = transformPoint(corner(rightEdge, bottom), uvBR, tint);
    const ClipVertex bl = transformPoint(corner(left, bottom), uvBL, tint);
    pushQuad(tl, tr, br, bl, texture, additive);
    ++stats_.visibleObjects;
}

void Citro3DRenderer::drawWorldQuad(TextureHandle texture, const Vec3& a, const Vec3& b,
                                    const Vec3& c, const Vec3& d, const Color& tint,
                                    bool additive)
{
    const TextureData* textureData = textureFor(texture);
    if (!isReady() || !textureData) return;
    const f32 sx = textureData->uScale;
    const f32 sy = textureData->vScale;
    pushQuad(transformPoint(a, Vec2(0.0f, 0.0f), tint),
             transformPoint(b, Vec2(sx, 0.0f), tint),
             transformPoint(c, Vec2(sx, sy), tint),
             transformPoint(d, Vec2(0.0f, sy), tint), texture, additive);
    ++stats_.visibleObjects;
}

void Citro3DRenderer::beginUI(int width, int height)
{
    (void)width;
    (void)height;
    uiTriangles_.clear();
}

void Citro3DRenderer::drawUIQuad(TextureHandle texture, const Rect& dest, const Rect& uv,
                                 const Color& tint)
{
    if (!isReady()) return;
    const TextureData* textureData = textureFor(texture);
    const f32 sx = textureData ? textureData->uScale : 1.0f;
    const f32 sy = textureData ? textureData->vScale : 1.0f;
    const f32 halfW = static_cast<f32>(width_) * 0.5f;
    const f32 halfH = static_cast<f32>(height_) * 0.5f;
    auto clip = [&](f32 x, f32 y, f32 u, f32 v) {
        ClipVertex out;
        out.x = x / halfW - 1.0f;
        out.y = 1.0f - y / halfH;
        out.z = 0.0f;
        out.w = 1.0f;
        // Same 90-degree correction as the 3D projection.
        const f32 tiltedX = out.y;
        out.y = -out.x;
        out.x = tiltedX;
        out.uv = Vec2(u * sx, v * sy);
        out.color = tint;
        return out;
    };
    const ClipVertex tl = clip(dest.x, dest.y, uv.x, uv.y);
    const ClipVertex tr = clip(dest.x + dest.w, dest.y, uv.x + uv.w, uv.y);
    const ClipVertex br = clip(dest.x + dest.w, dest.y + dest.h, uv.x + uv.w, uv.y + uv.h);
    const ClipVertex bl = clip(dest.x, dest.y + dest.h, uv.x, uv.y + uv.h);
    pushUI(tl, tr, br, texture);
    pushUI(tl, br, bl, texture);
}

void Citro3DRenderer::submit(const DrawTriangle* triangles, size_t count)
{
    if (!triangles || count == 0 || !vbo_) return;

    C3D_SetAttrInfo(&spriteAttrs_);
    C3D_BindProgram(&program_);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(false, GPU_GREATER, 0);

    size_t index = 0;
    while (index < count) {
        const TextureHandle texture = triangles[index].texture;
        const bool additive = triangles[index].additive;
        size_t end = index + 1;
        while (end < count && triangles[end].texture == texture &&
               triangles[end].additive == additive) {
            ++end;
        }

        C3D_Tex* tex = textureObject(texture);
        if (!tex) {
            index = end;
            continue;
        }

        const size_t vertexCount = (end - index) * 3;
        const size_t bytes = vertexCount * sizeof(GPUVertex);
        if (vboUsed_ + bytes > vboCapacity_) {
            log::warn("3DS: Citro3D vertex buffer exhausted");
            break;
        }

        GPUVertex* destination =
            reinterpret_cast<GPUVertex*>(static_cast<u8*>(vbo_) + vboUsed_);
        for (size_t i = index; i < end; ++i) {
            for (int v = 0; v < 3; ++v) {
                const ClipVertex& source = triangles[i].v[v];
                GPUVertex& out = destination[(i - index) * 3 + v];
                out.x = source.x;
                out.y = source.y;
                out.z = source.z;
                out.w = source.w;
                out.u = source.uv.x;
                out.v = source.uv.y;
                out.r = source.color.r;
                out.g = source.color.g;
                out.b = source.color.b;
                out.a = source.color.a;
            }
        }

        C3D_BufInfo* bufInfo = C3D_GetBufInfo();
        BufInfo_Init(bufInfo);
        BufInfo_Add(bufInfo, destination, sizeof(GPUVertex), 3, 0x210);
        C3D_TexBind(0, tex);
        if (additive) {
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA,
                           GPU_ONE);
        } else {
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA,
                           GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                           GPU_ONE_MINUS_SRC_ALPHA);
        }
        C3D_DrawArrays(GPU_TRIANGLES, 0, static_cast<int>(vertexCount));
        ++stats_.drawCalls;
        vboUsed_ += bytes;
        index = end;
    }
}

void Citro3DRenderer::flushTriangles()
{
    if (triangles_.empty()) return;
    std::sort(triangles_.begin(), triangles_.end(),
              [](const DrawTriangle& a, const DrawTriangle& b) {
                  return a.depth > b.depth;
              });
    submit(triangles_.data(), triangles_.size());
    triangles_.clear();
}

void Citro3DRenderer::flushUI()
{
    if (uiTriangles_.empty()) return;
    submit(uiTriangles_.data(), uiTriangles_.size());
    uiTriangles_.clear();
}

void Citro3DRenderer::endUI()
{
    // UI is submitted in endFrame after the depth-sorted 3D pass.
}

void Citro3DRenderer::endFrame()
{
    if (!isReady()) return;
    if (frameSkipped_) {
        // No frame was begun, so there is nothing to submit or end.
        triangles_.clear();
        uiTriangles_.clear();
        return;
    }
    flushTriangles();
    flushUI();
    C3D_FrameEnd(0);
#ifdef OK_3DS_DEBUG
    static int debugFrames = 0;
    ++debugFrames;
    if (debugFrames == 10 || debugFrames == 60 || debugFrames == 150 || debugFrames == 300) {
        u16 fbWidth = 0, fbHeight = 0;
        u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fbWidth, &fbHeight);
        if (fb) {
            const std::string path = "sdmc:/top_" + std::to_string(debugFrames) + ".raw";
            FILE* file = std::fopen(path.c_str(), "wb");
            if (file) {
                std::fwrite(fb, 3, static_cast<size_t>(fbWidth) * fbHeight, file);
                std::fclose(file);
            }
            log::info("3DS: dumped " + path + " " + std::to_string(fbWidth) + "x" +
                      std::to_string(fbHeight) + " draws=" +
                      std::to_string(stats_.drawCalls) + " tris=" +
                      std::to_string(stats_.triangles));
        }
    }
#endif // OK_3DS_DEBUG
}

void Citro3DRenderer::resize(int width, int height)
{
    if (width > 0) width_ = std::min(width, 400);
    if (height > 0) height_ = std::min(height, 240);
}

} // namespace ok
