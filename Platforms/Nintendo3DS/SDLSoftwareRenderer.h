#pragma once

#include "Rendering/Renderer.h"

#include <SDL.h>

#include <vector>

namespace ok {

// 3DS renderer: projects the engine's 3D geometry to the 400x240 SDL surface
// and batches depth-sorted triangles through SDL_RenderGeometry. The 3DS SDL2
// port exposes a software framebuffer renderer, so this keeps the game on one
// shared platform-neutral renderer interface without a second gameplay path.
class SDLSoftwareRenderer final : public Renderer {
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
    bool isReady() const override { return renderer_ != nullptr; }

    // Exposed for diagnostics and the content/screenshot tools.
    SDL_Renderer* sdlRenderer() const { return renderer_; }

private:
    struct MeshData {
        std::vector<Vertex> vertices;
        std::vector<u32> indices;
        bool alive = false;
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
        SDL_Vertex v[3];
        f32 depth = 0.0f;
        SDL_Texture* texture = nullptr;
        bool additive = false;
    };

    struct UITriangle {
        SDL_Vertex v[3];
        SDL_Texture* texture = nullptr;
    };

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::vector<MeshData> meshes_;
    std::vector<SDL_Texture*> textures_;
    RenderStats stats_;
    Mat4 view_;
    Mat4 projection_;
    Mat4 viewProj_;
    Vec3 cameraRight_ = Vec3(1.0f, 0.0f, 0.0f);
    int width_ = 0;
    int height_ = 0;

    std::vector<ClipVertex> clipScratch_;
    std::vector<DrawTriangle> triangles_;
    std::vector<UITriangle> uiTriangles_;

    SDL_Texture* textureFor(TextureHandle handle) const;
    void pushTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                      SDL_Texture* texture, bool additive);
    void pushClippedTriangle(const ClipVertex& a, const ClipVertex& b, const ClipVertex& c,
                             SDL_Texture* texture, bool additive);
    void pushQuad(const ClipVertex& tl, const ClipVertex& tr, const ClipVertex& br,
                  const ClipVertex& bl, SDL_Texture* texture, bool additive);
    void pushUI(const SDL_Vertex& a, const SDL_Vertex& b, const SDL_Vertex& c,
                SDL_Texture* texture);
    ClipVertex transformVertex(const Vertex& vertex, const Mat4& model, const Color& tint,
                               bool unlit) const;
    ClipVertex transformPoint(const Vec3& position, const Vec2& uv, const Color& color) const;
    void flushTriangles();
    void flushUI();
};

} // namespace ok
