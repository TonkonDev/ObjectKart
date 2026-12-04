#pragma once

#include "Core/Types.h"
#include "Math/Math.h"

#include <vector>

namespace ok {

using MeshHandle = u32;
using TextureHandle = u32;
constexpr MeshHandle kInvalidMesh = 0;
constexpr TextureHandle kInvalidTexture = 0;

struct Rect {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 w = 0.0f;
    f32 h = 0.0f;
};

// Vertex layout shared by every backend. uv2 is the reserved baked-lightmap
// channel; the 3DS backend bakes the same information into vertex colors.
struct Vertex {
    Vec3 pos;
    Vec3 normal;
    Color color;
    Vec2 uv;
    Vec2 uv2;
};

struct Material {
    TextureHandle texture = kInvalidTexture;
    TextureHandle lightmap = kInvalidTexture;
    Color tint;
    bool unlit = false;
    bool doubleSided = true;
};

// Sampler behaviour for uploaded textures. Pixel art (sprite atlases, the
// bitmap font) wants Nearest so texels stay square and neighbouring cells
// cannot bleed into a glyph; smooth art keeps the default Linear.
enum class TextureFilter {
    Linear,
    Nearest,
};

struct RenderStats {
    int drawCalls = 0;
    int triangles = 0;
    int visibleObjects = 0;
};

// High level rendering contract. Gameplay never sees OpenGL or Citro3D.
class Renderer {
public:
    virtual ~Renderer() = default;

    virtual bool init(void* nativeWindow, int width, int height) = 0;
    virtual void shutdown() = 0;

    virtual MeshHandle createMesh(const std::vector<Vertex>& vertices,
                                  const std::vector<u32>& indices) = 0;
    virtual void destroyMesh(MeshHandle mesh) = 0;

    virtual TextureHandle createTexture(const u8* rgba, int width, int height,
                                        TextureFilter filter = TextureFilter::Linear) = 0;
    virtual void destroyTexture(TextureHandle texture) = 0;

    virtual void beginFrame(const Color& clearColor) = 0;
    virtual void setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye) = 0;

    virtual void drawMesh(MeshHandle mesh, const Mat4& model, const Material& material) = 0;

    // Upright, camera-facing quad anchored at `position`. `pivot` (0..1,
    // top-left origin) is aligned with the anchor. `uv` selects a sub-rectangle
    // of the atlas; rotation spins the quad in its own plane.
    virtual void drawBillboard(TextureHandle texture, const Vec3& position,
                               f32 width, f32 height, const Vec2& pivot, const Rect& uv,
                               const Color& tint, f32 rotationRadians, bool additive) = 0;

    // Flat world-space quad (corners in winding order) for road decals such as
    // tyre marks. Shares the billboard batch, so it costs no extra draw call.
    // Default no-op keeps backends without decal support compiling.
    virtual void drawWorldQuad(TextureHandle /*texture*/, const Vec3& /*a*/, const Vec3& /*b*/,
                               const Vec3& /*c*/, const Vec3& /*d*/, const Color& /*tint*/,
                               bool /*additive*/ = false)
    {
    }

    virtual void beginUI(int width, int height) = 0;
    virtual void drawUIQuad(TextureHandle texture, const Rect& dest,
                            const Rect& uv, const Color& tint) = 0;
    virtual void endUI() = 0;

    virtual void endFrame() = 0;

    virtual const RenderStats& stats() const = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
    // Resize the logical backbuffer. Default no-op for backends that handle
    // window changes internally.
    virtual void resize(int /*width*/, int /*height*/) {}
    virtual bool isReady() const = 0;
};

} // namespace ok
