#pragma once

#include <string>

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
};

// Renders the preview scene into an offscreen texture that ImGui displays.
class Preview3D {
public:
    bool init(std::string& error);
    void shutdown();

    void render(int width, int height, const PreviewCamera& camera, const BillboardDraw& billboard,
                bool showGrid, bool showShadow, bool checkerBackground, bool showKartBox = false);

    unsigned int colorTexture() const { return colorTexture_; }
    bool valid() const { return colorTexture_ != 0; }

private:
    void ensureTarget(int width, int height);
    void releaseTargets();

    unsigned int program_ = 0;
    unsigned int vao_ = 0;
    unsigned int vbo_ = 0;
    unsigned int colorTexture_ = 0;
    unsigned int depthBuffer_ = 0;
    unsigned int framebuffer_ = 0;
    unsigned int shadowTexture_ = 0;
    int width_ = 0;
    int height_ = 0;

    int uniformMvp_ = -1;
    int uniformTint_ = -1;
    int uniformUseTexture_ = -1;
    int uniformSampler_ = -1;
    int uniformChecker_ = -1;
};

} // namespace sdk
