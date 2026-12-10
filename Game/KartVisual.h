#pragma once

#include "Content/ContentTypes.h"
#include "Gameplay/KartPhysics.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// Renders a kart built at runtime from the kart definition. Swapping in a
// Blender model later only changes this class, not physics or gameplay.
class KartVisual {
public:
    bool init(Renderer& renderer, const KartDef& def, const Color& racerColor, std::string& error,
              const std::string& modelPath = std::string(),
              const std::string& texturePath = std::string());
    void shutdown(Renderer& renderer);

    void render(Renderer& renderer, const KartBody& body) const;

    // Pseudo-3D support: bake eight yaw angles into one pixel atlas, then draw
    // the kart as a single upright billboard. No-op on backends without bake.
    void bakeSpriteAtlas(Renderer& renderer);
    void renderPseudo(Renderer& renderer, const Vec3& position, f32 kartYaw,
                      const Vec3& cameraForward) const;
    bool hasSpriteAtlas() const { return spriteAtlas_ != kInvalidTexture; }

    const KartDef& def() const { return *def_; }

private:
    const KartDef* def_ = nullptr;
    MeshHandle chassis_ = kInvalidMesh;
    MeshHandle wheel_ = kInvalidMesh;
    Color racerColor_;
    TextureHandle spriteAtlas_ = kInvalidTexture;
    TextureHandle texture_ = kInvalidTexture;
    int spriteCells_ = 0;
    bool usingModel_ = false;
};

} // namespace ok
