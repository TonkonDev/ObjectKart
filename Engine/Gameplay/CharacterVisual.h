#pragma once

#include "Content/ContentTypes.h"
#include "Gameplay/CharacterSprite.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// Builds the sprite atlas (real PNG or generated placeholder) and renders the
// layered billboard: body -> emotion -> steering wheel.
class CharacterVisual {
public:
    bool init(Renderer& renderer, const CharacterDef& def, const Vec3& mountPoint,
              std::string& error);
    void shutdown(Renderer& renderer);

    void setEmotion(const std::string& emotion);
    const std::string& emotion() const { return requestedEmotion_; }

    void update(f32 dt, const Vec3& kartPosition, f32 kartYaw, const Vec3& cameraEye,
                f32 steering);
    void render(Renderer& renderer) const;

    int direction() const { return direction_; }
    bool usingPlaceholder() const { return placeholder_; }
    const SpriteSheet& sheet() const { return sheet_; }
    const std::string& warning() const { return warning_; }
    const Vec3& anchor() const { return anchor_; }
    const CharacterDef& def() const { return *def_; }

private:
    const CharacterDef* def_ = nullptr;
    SpriteSheet sheet_;
    TextureHandle atlas_ = kInvalidTexture;
    Vec3 mount_;
    Vec3 anchor_;
    Vec3 forward_ = Vec3(0, 0, 1);
    Vec3 right_ = Vec3(1, 0, 0);
    f32 steerSmooth_ = 0.0f;
    int direction_ = -1;
    bool placeholder_ = true;
    std::string requestedEmotion_ = "normal";
    std::string resolvedEmotion_ = "normal";
    std::string warning_;

    void resolveEmotion();
    const std::vector<int>* emotionFrames(const std::string& emotion) const;
};

} // namespace ok
