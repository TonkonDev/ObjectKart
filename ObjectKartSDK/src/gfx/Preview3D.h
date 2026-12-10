#pragma once

#include <array>
#include <string>
#include <vector>

namespace sdk {

// Camera for the 3D billboard preview. Azimuth is measured from the
// character's front axis (positive toward its right), which is exactly the
// angle used to choose a directional sprite.
struct PreviewCamera {
    float azimuthDegrees = 0.0f;
    float elevationDegrees = 16.0f;
    float distance = 4.6f;
    bool autoRotate = false;
    bool autoRotatePaused = false;
};

struct BillboardDraw {
    unsigned int texture = 0; // 0 = missing sprite placeholder
    float aspect = 1.0f;      // source width / height
    float pivotU = 0.5f;
    float pivotV = 1.0f;
    float height = 1.15f;     // drawn height in metres (the exported "height")
    std::array<float, 3> position = {0.0f, 0.0f, 0.0f}; // pivot point in world space
    bool overlay = false;     // draw after the kart, without depth testing
};

// Kart proxy for the kart editor. The game draws the exported model; this
// preview uses the collision box, wheel positions and seat point from the
// same kart JSON so every value can be checked while editing.
struct KartDraw {
    bool enabled = false;
    std::array<float, 3> halfExtents = {0.8f, 0.5f, 1.25f};
    std::array<float, 3> characterMount = {0.0f, 0.52f, 0.05f};
    std::vector<std::array<float, 3>> wheels;
    std::string modelPath;
};

// Renders the preview scene into an offscreen texture that ImGui displays.
class Preview3D {
public:
    bool init(std::string& error);
    void shutdown();

    void render(int width, int height, const PreviewCamera& camera, const BillboardDraw& billboard,
                bool showGrid, bool showShadow, bool checkerBackground, bool showKartBox = false,
                const KartDraw* kart = nullptr);

    unsigned int colorTexture() const { return colorTexture_; }
    bool valid() const { return colorTexture_ != 0; }

private:
    void ensureTarget(int width, int height);
    void releaseTargets();
    void ensureModel(const std::string& path);

    unsigned int program_ = 0;
    unsigned int vao_ = 0;
    unsigned int vbo_ = 0;
    unsigned int colorTexture_ = 0;
    unsigned int depthBuffer_ = 0;
    unsigned int framebuffer_ = 0;
    unsigned int shadowTexture_ = 0;
    unsigned int modelVbo_ = 0;
    unsigned int modelVao_ = 0;
    size_t modelVertexCount_ = 0;
    std::string modelPathLoaded_;
    int width_ = 0;
    int height_ = 0;

    int uniformMvp_ = -1;
    int uniformTint_ = -1;
    int uniformUseTexture_ = -1;
    int uniformSampler_ = -1;
    int uniformChecker_ = -1;
};

} // namespace sdk
