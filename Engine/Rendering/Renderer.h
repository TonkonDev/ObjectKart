#pragma once

#include "Core/Types.h"
#include "Math/Math.h"
#include "Rendering/TextureFormat.h"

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

struct RenderStats {
    int drawCalls = 0;
    int triangles = 0;
    int visibleObjects = 0;
};

// Joke "potato mode" view: a low-res Mode 7 floor plus upright billboards.
// The world is still simulated in 3D; only presentation changes.
struct Pseudo3DView {
    Vec3 cameraPos;
    f32 cameraYaw = 0.0f;
    f32 focal = 1.0f;        // 1 / tan(fovY / 2)
    f32 aspect = 1.7778f;
    f32 horizon = 0.44f;     // screen space, 0 bottom .. 1 top
    Vec3 trackMin;
    f32 trackSize = 100.0f;
    Color skyTop;
    Color skyBottom;
    Color fogColor;
    f32 fogDistance = 190.0f;
    bool scanlines = true;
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

    // Upload a texture from a full description. Uncompressed formats are
    // uploaded as RGBA/16-bit; compressed formats are uploaded through the
    // backend's compressed-texture path (glCompressedTexImage2D on GL,
    // GPU_ETC1 on 3DS, ...). Backends that cannot store `desc.format`
    // transparently fall back to RGBA8. The default implementation expands
    // compressed data to RGBA8 so every backend stays functional.
    virtual TextureHandle createTexture(const TextureDesc& desc)
    {
        if (desc.format == TextureFormat::RGBA8 && desc.data) {
            return createTexture(desc.data, desc.width, desc.height, desc.filter);
        }
        // Fallback: expand to RGBA8 if possible, else fail.
        if (!desc.data) return kInvalidTexture;
        // Only RGBA8 fallback is supported by the base implementation.
        return kInvalidTexture;
    }

    // Capability query. Default: only RGBA8.
    virtual bool supportsTextureFormat(TextureFormat format) const
    {
        return format == TextureFormat::RGBA8;
    }

    virtual void destroyTexture(TextureHandle texture) = 0;

    virtual void beginFrame(const Color& clearColor) = 0;
    virtual void setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye) = 0;

    // Standing sunlight and cheap dynamic shadows. Backends without support
    // keep the defaults: the sun is baked into their existing lighting model
    // and beginShadowPass reports that no shadow map was built.
    virtual void setSunEnabled(bool /*enabled*/) {}
    virtual bool beginShadowPass(const Vec3& /*focus*/, f32 /*radius*/) { return false; }
    virtual void endShadowPass() {}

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

    // Optional experimental pseudo-3D presentation. Backends without support
    // return false from the begin calls and the game keeps the normal path.
    virtual bool supportsPseudo3D() const { return false; }
    virtual bool beginPseudo3D() { return false; }
    virtual void drawPseudo3DFloor(const Pseudo3DView& /*view*/) {}
    virtual void endPseudo3D() {}
    // Renders the static track once from above into an internal texture used by
    // the Mode 7 floor. Returns false when this backend cannot bake.
    virtual bool bakeTrackMap(MeshHandle /*trackMesh*/, const Vec3& /*boundsMin*/,
                              const Vec3& /*boundsSize*/, int /*resolution*/)
    {
        return false;
    }

    // Optional sprite baker: a model can render itself into 8 yaw angles in one
    // atlas for pseudo-3D billboards. Returns kInvalidTexture when unsupported.
    virtual bool beginSpriteBake(int /*cells*/, int /*cellSize*/) { return false; }
    virtual void setSpriteBakeCell(int /*index*/, const Mat4& /*projection*/) {}
    virtual TextureHandle endSpriteBake() { return kInvalidTexture; }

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
