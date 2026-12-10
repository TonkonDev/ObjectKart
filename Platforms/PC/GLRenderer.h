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
    TextureHandle createTexture(const TextureDesc& desc) override;
    bool supportsTextureFormat(TextureFormat format) const override;
    void destroyTexture(TextureHandle texture) override;

    void beginFrame(const Color& clearColor) override;
    void setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye) override;
    void setSunEnabled(bool enabled) override;
    bool beginShadowPass(const Vec3& focus, f32 radius) override;
    void endShadowPass() override;

    void drawMesh(MeshHandle mesh, const Mat4& model, const Material& material) override;
    void drawBillboard(TextureHandle texture, const Vec3& position, f32 width, f32 height,
                       const Vec2& pivot, const Rect& uv, const Color& tint,
                       f32 rotationRadians, bool additive) override;
    void drawWorldQuad(TextureHandle texture, const Vec3& a, const Vec3& b, const Vec3& c,
                       const Vec3& d, const Color& tint, bool additive) override;

    bool supportsPseudo3D() const override { return pseudoFbo_ != 0 && mode7Program_ != 0; }
    bool beginPseudo3D() override;
    void drawPseudo3DFloor(const Pseudo3DView& view) override;
    void endPseudo3D() override;
    bool bakeTrackMap(MeshHandle trackMesh, const Vec3& boundsMin,
                      const Vec3& boundsSize, int resolution) override;
    bool beginSpriteBake(int cells, int cellSize) override;
    void setSpriteBakeCell(int index, const Mat4& projection) override;
    TextureHandle endSpriteBake() override;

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
    bool sunEnabled_ = true;
    bool shadowPass_ = false;
    bool shadowValid_ = false;
    Vec3 cameraEye_;
    Vec3 cameraRight_;
    Vec3 cameraUp_;
    Vec3 cameraForward_;
    int width_ = 0;
    int height_ = 0;
    bool ready_ = false;
    bool supportsBC_ = false;
    bool supportsETC2_ = false;
    bool supportsASTC_ = false;
    bool supportsS3TC_ = false;

    unsigned int meshProgram_ = 0;
    unsigned int quadProgram_ = 0;
    unsigned int shadowProgram_ = 0;
    unsigned int shadowFbo_ = 0;
    unsigned int shadowTexture_ = 0;
    int shadowSize_ = 0;
    Mat4 lightViewProj_;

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
    int meshShadowMapLoc_ = -1;
    int meshUseShadowLoc_ = -1;
    int meshLightViewProjLoc_ = -1;
    int meshShadowTexelLoc_ = -1;

    int shadowViewProjLoc_ = -1;
    int shadowModelLoc_ = -1;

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

    // Experimental pseudo-3D ("potato mode") resources.
    unsigned int mode7Program_ = 0;
    int mode7TrackLoc_ = -1;
    int mode7MinLoc_ = -1;
    int mode7SizeLoc_ = -1;
    int mode7CamLoc_ = -1;
    int mode7YawLoc_ = -1;
    int mode7FocalLoc_ = -1;
    int mode7AspectLoc_ = -1;
    int mode7HorizonLoc_ = -1;
    int mode7SkyTopLoc_ = -1;
    int mode7SkyBottomLoc_ = -1;
    int mode7FogLoc_ = -1;
    int mode7FogDistanceLoc_ = -1;
    int mode7ScanlinesLoc_ = -1;
    unsigned int fullscreenVao_ = 0;
    unsigned int fullscreenVbo_ = 0;
    unsigned int fullscreenEbo_ = 0;
    unsigned int pseudoFbo_ = 0;
    unsigned int pseudoColor_ = 0;
    unsigned int pseudoDepth_ = 0;
    int pseudoWidth_ = 480;
    int pseudoHeight_ = 270;
    bool pseudoActive_ = false;
    Mat4 pseudoSavedView_;
    Mat4 pseudoSavedProjection_;
    Vec3 pseudoSavedEye_;

    unsigned int trackFbo_ = 0;
    unsigned int trackTexture_ = 0;
    unsigned int trackDepth_ = 0;
    int trackResolution_ = 0;
    Vec3 trackMin_;
    f32 trackSize_ = 1.0f;
    bool trackMapReady_ = false;

    unsigned int spriteFbo_ = 0;
    unsigned int spriteColor_ = 0;
    unsigned int spriteDepth_ = 0;
    int spriteCells_ = 0;
    int spriteCellSize_ = 0;
    bool spriteBaking_ = false;

    bool createPseudo3DResources(std::string& error);
    bool createFramebufferTexture(unsigned int& fbo, unsigned int& color,
                                  unsigned int& depth, int width, int height,
                                  std::string& error);
    void drawFullscreenQuad(unsigned int program);

    bool createPrograms(std::string& error);
    bool createShadowMap(std::string& error);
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
