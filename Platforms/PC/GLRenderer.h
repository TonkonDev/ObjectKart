#pragma once

#include "Rendering/Renderer.h"

#include <string>
#include <vector>

namespace ok {

class GLRenderer final : public Renderer {
public:
    bool init(void* nativeWindow, int width, int height) override;
    void shutdown() override;

    MeshHandle createMesh(const std::vector<Vertex>& vertices,
                          const std::vector<u32>& indices) override;
    void destroyMesh(MeshHandle mesh) override;

    TextureHandle createTexture(const u8* rgba, int width, int height,
                                TextureFilter filter) override;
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
    void resize(int width, int height) override { width_ = width; height_ = height; }
    bool isReady() const override { return ready_; }

private:
    struct GpuMesh {
        unsigned int vao = 0;
        unsigned int vbo = 0;
        unsigned int ebo = 0;
        int indexCount = 0;
        bool alive = false;
    };

    struct BatchVertex {
        Vec3 pos;
        Vec2 uv;
        Color color;
    };

    std::vector<GpuMesh> meshes_;
    std::vector<unsigned int> textures_;
    RenderStats stats_;
    Mat4 view_;
    Mat4 projection_;
    Mat4 viewProj_;   // cached view * projection, rebuilt in setCamera
    bool lightingUploaded_ = false;
    Vec3 cameraEye_;
    Vec3 cameraRight_;
    Vec3 cameraUp_;
    Vec3 cameraForward_;
    int width_ = 0;
    int height_ = 0;
    bool ready_ = false;

    unsigned int meshProgram_ = 0;
    unsigned int quadProgram_ = 0;

    int meshViewProjLoc_ = -1;
    int meshModelLoc_ = -1;
    int meshTextureLoc_ = -1;
    int meshUseTextureLoc_ = -1;
    int meshLightmapLoc_ = -1;
    int meshUseLightmapLoc_ = -1;
    int meshTintLoc_ = -1;
    int meshUnlitLoc_ = -1;
    int meshSunDirLoc_ = -1;
    int meshAmbientLoc_ = -1;
    int meshSunColorLoc_ = -1;

    int quadMvpLoc_ = -1;
    int quadTextureLoc_ = -1;
    int quadUseTextureLoc_ = -1;

    unsigned int dynamicVao_ = 0;
    unsigned int dynamicVbo_ = 0;
    unsigned int dynamicEbo_ = 0;
    std::vector<BatchVertex> batchVertices_;
    std::vector<u32> batchIndices_;
    TextureHandle batchTexture_ = kInvalidTexture;
    bool batchAdditive_ = false;
    bool batchActive_ = false;
    Mat4 batchMvp_;

    unsigned int uiVao_ = 0;
    unsigned int uiVbo_ = 0;
    unsigned int uiEbo_ = 0;
    std::vector<BatchVertex> uiVertices_;
    std::vector<u32> uiIndices_;
    TextureHandle uiTexture_ = kInvalidTexture;

    bool createPrograms(std::string& error);
    bool createDynamicBuffers(std::string& error);
    unsigned int compileShader(unsigned int type, const char* source, std::string& error);
    void flushBatch();
    void flushUI();
    void applyCamera(const Mat4& mvp);
    void appendQuad(std::vector<BatchVertex>& vertices, std::vector<u32>& indices,
                    const Vec3& tl, const Vec3& tr, const Vec3& br, const Vec3& bl,
                    const Rect& uv, const Color& tint);
};

} // namespace ok
