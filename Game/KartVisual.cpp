#include "KartVisual.h"

#include "Rendering/MeshBuilder.h"
#include "Resources/ImageLoader.h"
#include "Resources/ModelLoader.h"

#include <cmath>

namespace ok {

namespace {

Color shade(const Color& c, f32 factor)
{
    return Color(clampf(c.r * factor, 0.0f, 1.0f), clampf(c.g * factor, 0.0f, 1.0f),
                 clampf(c.b * factor, 0.0f, 1.0f), c.a);
}

} // namespace

bool KartVisual::init(Renderer& renderer, const KartDef& def, const Color& racerColor,
                      std::string& error, const std::string& modelPath,
                      const std::string& texturePath)
{
    def_ = &def;
    racerColor_ = racerColor;

    const std::string resolvedModel = modelPath.empty() ? def.modelPath : modelPath;

    // If a model path is provided and loads successfully, use it instead of
    // the procedural kart. Otherwise fall back to the procedural mesh.
    if (!resolvedModel.empty()) {
        MeshData meshData;
        std::string loadError;
        if (loadOBJ(resolvedModel, meshData, loadError)) {
            chassis_ = renderer.createMesh(meshData.vertices, meshData.indices);
            if (chassis_ != kInvalidMesh) {
                usingModel_ = true;
                wheel_ = kInvalidMesh;
                // Optional texture.
                if (!texturePath.empty()) {
                    TextureDesc desc;
                    std::string texError;
                    if (loadTextureFile(texturePath, desc, texError) && desc.data) {
                        texture_ = renderer.createTexture(desc);
                    }
                }
                return true;
            }
        }
        // Fall through to procedural on failure.
        usingModel_ = false;
    }

    const Color body = racerColor;
    const Color accent(0.2f, 0.2f, 0.22f);
    const Color dark(0.12f, 0.12f, 0.15f);
    const Color metal(0.62f, 0.64f, 0.68f);

    MeshBuilder builder;
    builder.addTaperedBox(Vec3(0, 0.34f, 0.0f), 0.50f, 0.16f, 1.02f, 0.80f, 0.86f, body);
    // Side pods stay inboard of the wheels so rotating wheels never intersect them.
    builder.addBox(Vec3(-0.54f, 0.32f, 0.05f), Vec3(0.09f, 0.10f, 0.48f), accent);
    builder.addBox(Vec3(0.54f, 0.32f, 0.05f), Vec3(0.09f, 0.10f, 0.48f), accent);
    builder.addTaperedBox(Vec3(0, 0.30f, 1.12f), 0.40f, 0.12f, 0.42f, 0.72f, 0.6f, body);
    builder.addBox(Vec3(0, 0.22f, 1.52f), Vec3(0.52f, 0.065f, 0.12f), accent);
    builder.addBox(Vec3(0, 0.45f, -0.82f), Vec3(0.34f, 0.18f, 0.32f), dark);
    builder.addBox(Vec3(0, 0.58f, -0.82f), Vec3(0.27f, 0.055f, 0.26f), accent);
    builder.addBox(Vec3(0, 0.52f, -0.28f), Vec3(0.30f, 0.06f, 0.28f), shade(dark, 1.5f));
    builder.addBox(Vec3(0, 0.68f, -0.52f), Vec3(0.30f, 0.18f, 0.07f), dark);
    builder.addBox(Vec3(0, 0.60f, 0.44f), Vec3(0.035f, 0.17f, 0.035f), metal);
    builder.addBox(Vec3(-0.46f, 0.16f, -0.30f), Vec3(0.06f, 0.06f, 0.75f), metal);
    builder.addBox(Vec3(0.46f, 0.16f, -0.30f), Vec3(0.06f, 0.06f, 0.75f), metal);
    builder.addBox(Vec3(0, 0.74f, -1.10f), Vec3(0.45f, 0.045f, 0.13f), accent);

    chassis_ = renderer.createMesh(builder.data().vertices, builder.data().indices);
    if (chassis_ == kInvalidMesh) {
        error = "failed to upload kart chassis mesh";
        return false;
    }

    MeshBuilder wheelBuilder;
    wheelBuilder.addCylinderX(Vec3(0, 0, 0), 0.30f, 0.15f, 24, Color(0.10f, 0.10f, 0.12f));
    wheelBuilder.addCylinderX(Vec3(0, 0, 0), 0.13f, 0.17f, 16, metal);
    wheel_ = renderer.createMesh(wheelBuilder.data().vertices, wheelBuilder.data().indices);
    if (wheel_ == kInvalidMesh) {
        error = "failed to upload wheel mesh";
        return false;
    }
    return true;
}

void KartVisual::shutdown(Renderer& renderer)
{
    if (spriteAtlas_ != kInvalidTexture) {
        renderer.destroyTexture(spriteAtlas_);
        spriteAtlas_ = kInvalidTexture;
    }
    if (texture_ != kInvalidTexture) {
        renderer.destroyTexture(texture_);
        texture_ = kInvalidTexture;
    }
    if (chassis_ != kInvalidMesh) {
        renderer.destroyMesh(chassis_);
        chassis_ = kInvalidMesh;
    }
    if (wheel_ != kInvalidMesh) {
        renderer.destroyMesh(wheel_);
        wheel_ = kInvalidMesh;
    }
}

void KartVisual::render(Renderer& renderer, const KartBody& body) const
{
    if (!def_ || chassis_ == kInvalidMesh) return;

    // Row-vector convention: the leftmost matrix is applied first, so build
    // scale -> lean -> yaw -> translation (translation last).
    const f32 squash = clampf(body.landingSquash, 0.0f, 1.0f);
    const Vec3 squashScale(def_->visualScale * (1.0f + 0.06f * squash),
                           def_->visualScale * (1.0f - 0.10f * squash),
                           def_->visualScale * (1.0f + 0.06f * squash));
    const Mat4 base = Mat4::scale(squashScale) * Mat4::rotationX(body.bodyPitch) *
                      Mat4::rotationZ(body.bodyLean) * Mat4::rotationY(body.yaw) *
                      Mat4::translation(body.position);

    Material material;
    material.tint = Color(1, 1, 1, 1);
    material.texture = texture_;
    renderer.drawMesh(chassis_, base, material);

    if (wheel_ != kInvalidMesh) {
    for (int i = 0; i < 4; ++i) {
        const bool front = i < 2;
        // Spin around the wheel's own axle first, then steer the whole wheel,
        // then translate to its anchor. Wrong order makes the wheel orbit.
        Mat4 wheelLocal = Mat4::rotationX(body.wheelSpin);
        if (front) wheelLocal = wheelLocal * Mat4::rotationY(body.steerVisual * 0.55f);
        Vec3 anchor = def_->wheelOffsets[i];
        // Extra visual clearance from the side pods (physics dimensions unchanged).
        anchor.x += anchor.x >= 0.0f ? 0.10f : -0.10f;
        wheelLocal = wheelLocal * Mat4::translation(anchor);
        renderer.drawMesh(wheel_, wheelLocal * base, material);
    }
    }
}

void KartVisual::bakeSpriteAtlas(Renderer& renderer)
{
    if (!def_ || chassis_ == kInvalidMesh) return;
    constexpr int kCells = 8;
    constexpr int kCellSize = 64;
    if (!renderer.beginSpriteBake(kCells, kCellSize)) return;

    const Mat4 projection = ortho(-1.7f, 1.7f, -1.7f, 1.7f, -4.0f, 4.0f);
    Material flat;
    flat.unlit = true;
    flat.tint = Color(1, 1, 1, 1);

    for (int cell = 0; cell < kCells; ++cell) {
        renderer.setSpriteBakeCell(cell, projection);
        const f32 yaw = (static_cast<f32>(cell) / static_cast<f32>(kCells)) * 6.2831853f;
        const Mat4 model = Mat4::rotationY(yaw) * Mat4::translation(Vec3(0.0f, -0.5f, 0.0f));
        renderer.drawMesh(chassis_, model, flat);
        for (int i = 0; i < 4; ++i) {
            Vec3 anchor = def_->wheelOffsets[i];
            anchor.x += anchor.x >= 0.0f ? 0.10f : -0.10f;
            const Mat4 wheelLocal = Mat4::translation(anchor);
            renderer.drawMesh(wheel_, wheelLocal * model, flat);
        }
    }
    spriteAtlas_ = renderer.endSpriteBake();
    spriteCells_ = kCells;
}

void KartVisual::renderPseudo(Renderer& renderer, const Vec3& position, f32 kartYaw,
                             const Vec3& cameraForward) const
{
    if (spriteAtlas_ == kInvalidTexture || spriteCells_ <= 0) return;

    // Pick the baked view whose yaw is closest to the heading the chase camera
    // sees. The billboard itself stays upright and camera-facing.
    const f32 viewYaw = std::atan2(cameraForward.x, cameraForward.z);
    // The bake renders with the implicit camera looking down -Z, while the
    // pseudo chase camera looks down +Z for a matching yaw. Half a turn keeps
    // the visible side of the kart (and its steering pose) aligned with the
    // other karts and the road instead of showing the opposite end.
    const f32 relative = wrapPi(kartYaw - viewYaw + PI);
    const f32 step = 6.2831853f / static_cast<f32>(spriteCells_);
    int cell = static_cast<int>(std::floor((relative + step * 0.5f) / step));
    cell = ((cell % spriteCells_) + spriteCells_) % spriteCells_;

    const f32 cellW = 1.0f / static_cast<f32>(spriteCells_);
    // The atlas is rendered bottom-up into an FBO, so flip v for the billboard.
    const Rect uv{cellW * static_cast<f32>(cell), 1.0f, cellW, -1.0f};
    const f32 scale = def_ ? def_->visualScale : 1.0f;
    renderer.drawBillboard(spriteAtlas_, position, 1.9f * scale, 1.5f * scale,
                           Vec2(0.5f, 1.0f), uv, Color(1, 1, 1, 1), 0.0f, false);
}

} // namespace ok
