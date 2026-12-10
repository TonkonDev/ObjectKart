#pragma once

#include "Rendering/Renderer.h"

#include <citro3d.h>

#include <vector>

namespace ok {

// 3DS hardware renderer. Geometry is projected, lit and near-clipped by the
// same CPU path as the desktop game, then handed to the PICA200 through
// Citro3D. Keeping the projection on the CPU means the 3DS does not need a
// second camera/lighting implementation, while rasterization moves off the
// ARM11.
class Citro3DRenderer final : public Renderer {
public:
    bool init(void* nativeWindow, int width, int height) override;
    void shutdown() override;

    MeshHandle createMesh(const std::vector<Vertex>& vertices,
                          const std::vector<u32>& indices) override;
    void destroyMesh(MeshHandle mesh) override;

    TextureHandle createTexture(const u8* rgba, int width, int height,
                                TextureFilter filter) override;
    TextureHandle createTexture(const TextureDesc& desc) override;
    bool supportsTextureFormat(TextureFormat format) const override;
    void destroyTexture(TextureHandle texture) override;

    void beginFrame(const Color& clearColor) override;
    void setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye) override;

    void drawMesh(MeshHandle mesh, const Mat4& model, const Material& material) override;
    void drawBillboard(TextureHandle texture, const Vec3& position, f32 width, f32 height,
                       const Vec2& pivot, const Rect& uv, const Color& tint,
                       f32 rotationRadians, bool additive) override;
    void drawWorldQuad(TextureHandle texture, const Vec3& a, const Vec3& b, const Vec3& c,
                       const Vec3& d, const Color& tint, bool additive) override;

    void beginUI(int width, int height) override;
    void drawUIQuad(TextureHandle texture, const Rect& dest, const Rect& uv,
                    const Color& tint) override;
    void endUI() override;

    void endFrame() override;

    const RenderStats& stats() const override { return stats_; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    void resize(int width, int height) override;
    bool isReady() const override { return target_ != nullptr && programReady_; }

private:
    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<u32> indices;
        void* gpuVertices = nullptr;
        int gpuVertexCount = 0;
        bool alive = false;
    };

    struct TextureData {
        C3D_Tex tex {};
        bool alive = false;
        f32 uScale = 1.0f;
        f32 vScale = 1.0f;
    };

    struct ClipVertex {
        f32 x = 0.0f;
        f32 y = 0.0f;
        f32 z = 0.0f;
        f32 w = 0.0f;
        Vec2 uv;
        Color color;
    };

    struct DrawTriangle {
        ClipVertex v[3];
        f32 depth = 0.0f;
        TextureHandle texture = kInvalidTexture;
        bool additive = false;
    };

    struct GPUVertex {
        f32 x, y, z, w;
        f32 u, v;
        f32 r, g, b, a;
    };

    C3D_RenderTarget* target_ = nullptr;
    // True when C3D_FrameBegin refused the frame; drawing must be skipped.
    bool frameSkipped_ = false;
    DVLB_s* dvlb_ = nullptr;
    shaderProgram_s program_ {};
    bool programReady_ = false;
    DVLB_s* meshDvlb_ = nullptr;
    shaderProgram_s meshProgram_ {};
    bool meshProgramReady_ = false;
    C3D_AttrInfo spriteAttrs_ {};
    C3D_AttrInfo meshAttrs_ {};
    int uMvp_ = -1;
    int uModel_ = -1;
    int uLightDir_ = -1;
    int uTint_ = -1;
    int uUvScale_ = -1;
    int uLightParams_ = -1;
    C3D_Tex whiteTex_ {};
    bool whiteReady_ = false;

    std::vector<MeshData> meshes_;
    std::vector<TextureData> textures_;
    RenderStats stats_;
    Mat4 view_;
    Mat4 projection_;
    Mat4 viewProj_;
    Vec3 cameraRight_ = Vec3(1.0f, 0.0f, 0.0f);
    int width_ = 0;
    int height_ = 0;

    std::vector<DrawTriangle> triangles_;
    std::vector<DrawTriangle> uiTriangles_;
    std::vector<GPUVertex> batch_;

    void* vbo_ = nullptr;
    size_t vboCapacity_ = 0;
    size_t vboUsed_ = 0;

    TextureData* textureFor(TextureHandle handle);
    const TextureData* textureFor(TextureHandle handle) const;
    C3D_Tex* textureObject(TextureHandle handle);

    void pushTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                      TextureHandle texture, bool additive);
    void pushClippedTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                             TextureHandle texture, bool additive);
    void pushQuad(const ClipVertex& tl, const ClipVertex& tr, const ClipVertex& br,
                  const ClipVertex& bl, TextureHandle texture, bool additive);
    void pushUI(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                TextureHandle texture);
    ClipVertex transformPoint(const Vec3& position, const Vec2& uv, const Color& color) const;
    void flushTriangles();
    void flushUI();
    void submit(const DrawTriangle* triangles, size_t count);
};

} // namespace ok
