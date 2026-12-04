#include "Gameplay/CharacterVisual.h"

#include "Core/Log.h"
#include "Gameplay/PlaceholderArt.h"
#include "Resources/ImageLoader.h"

#include <cmath>

namespace ok {

bool CharacterVisual::init(Renderer& renderer, const CharacterDef& def, const Vec3& mountPoint,
                           std::string& error)
{
    def_ = &def;
    mount_ = mountPoint;
    requestedEmotion_ = def.defaultEmotion;

    const SpriteLayout layout = resolveSpriteLayout(def);
    sheet_ = layout.sheet;
    warning_ = layout.warning;
    resolveEmotion();

    bool textureReady = false;
    if (!def.atlasFile.empty()) {
        ImageRGBA image;
        std::string loadError;
        if (loadImageRGBA(def.atlasFile, image, loadError)) {
            if (image.width != sheet_.atlasWidth || image.height != sheet_.atlasHeight) {
                if (!warning_.empty()) warning_ += "; ";
                warning_ += "sprite atlas size does not match metadata for '" + def.id + "'";
            }
            atlas_ = renderer.createTexture(image.pixels.data(), image.width, image.height);
            if (atlas_ != kInvalidTexture) {
                placeholder_ = false;
                textureReady = true;
            } else {
                warning_ += "; failed to upload sprite atlas";
            }
        } else {
            if (!warning_.empty()) warning_ += "; ";
            warning_ += loadError + " (using placeholder)";
        }
    }

    if (!textureReady) {
        AtlasImage generated;
        std::string generateError;
        if (!generatePlaceholderAtlas(def, sheet_, generated, generateError)) {
            error = "character '" + def.id + "': " + generateError;
            return false;
        }
        atlas_ = renderer.createTexture(generated.pixels.data(), generated.width, generated.height);
        if (atlas_ == kInvalidTexture) {
            error = "character '" + def.id + "': failed to upload placeholder atlas";
            return false;
        }
        placeholder_ = true;
    }

    if (!warning_.empty()) log::warn("character '" + def.id + "': " + warning_);
    return true;
}

void CharacterVisual::shutdown(Renderer& renderer)
{
    if (atlas_ != kInvalidTexture) {
        renderer.destroyTexture(atlas_);
        atlas_ = kInvalidTexture;
    }
}

void CharacterVisual::setEmotion(const std::string& emotion)
{
    requestedEmotion_ = emotion;
    resolveEmotion();
}

const std::vector<int>* CharacterVisual::emotionFrames(const std::string& emotion) const
{
    const auto it = sheet_.emotions.find(emotion);
    if (it == sheet_.emotions.end() || it->second.size() != sheet_.body.size()) return nullptr;
    return &it->second;
}

void CharacterVisual::resolveEmotion()
{
    if (emotionFrames(requestedEmotion_)) {
        resolvedEmotion_ = requestedEmotion_;
        return;
    }
    if (def_ && emotionFrames(def_->defaultEmotion)) {
        resolvedEmotion_ = def_->defaultEmotion;
        return;
    }
    if (!sheet_.emotions.empty()) {
        resolvedEmotion_ = sheet_.emotions.begin()->first;
    } else {
        resolvedEmotion_ = "normal";
    }
}

void CharacterVisual::update(f32 dt, const Vec3& kartPosition, f32 kartYaw, const Vec3& cameraEye,
                             f32 steering)
{
    if (!def_) return;

    forward_ = Vec3(std::sin(kartYaw), 0.0f, std::cos(kartYaw));
    right_ = Vec3(std::cos(kartYaw), 0.0f, -std::sin(kartYaw));
    anchor_ = kartPosition + right_ * mount_.x + Vec3(0.0f, mount_.y, 0.0f) + forward_ * mount_.z;

    const Vec3 toViewer = cameraEye - anchor_;
    const f32 angle = relativeViewAngle(forward_, right_, toViewer);
    direction_ = selectViewDirection(angle, direction_, def_->angularHysteresis,
                                     static_cast<int>(sheet_.body.size()));

    steerSmooth_ = lerpf(steerSmooth_, clampf(steering, -1.0f, 1.0f),
                         clampf(dt * 11.0f, 0.0f, 1.0f));
}

void CharacterVisual::render(Renderer& renderer) const
{
    if (!def_ || atlas_ == kInvalidTexture) return;
    if (direction_ < 0 || static_cast<size_t>(direction_) >= sheet_.body.size()) return;

    const f32 frameAspect = sheet_.frameHeight > 0
                                ? static_cast<f32>(sheet_.frameWidth) /
                                      static_cast<f32>(sheet_.frameHeight)
                                : 1.0f;
    const f32 height = def_->worldHeight;
    const f32 width = height * frameAspect;

    {
        const Rect bodyRect = sheet_.frameRect(sheet_.body[static_cast<size_t>(direction_)]);
        renderer.drawBillboard(atlas_, anchor_, width, height, sheet_.pivot, bodyRect,
                               Color(1.0f, 1.0f, 1.0f, 1.0f), 0.0f, false);
    }

    if (const std::vector<int>* frames = emotionFrames(resolvedEmotion_)) {
        const Rect faceRect = sheet_.frameRect((*frames)[static_cast<size_t>(direction_)]);
        // Emotion layer shares the anchor so the drawings line up exactly.
        renderer.drawBillboard(atlas_, anchor_, width, height, sheet_.pivot, faceRect,
                               Color(1.0f, 1.0f, 1.0f, 1.0f), 0.0f, false);
    }

    if (sheet_.isValidFrame(sheet_.wheelFrame)) {
        const Rect wheelRect = sheet_.frameRect(sheet_.wheelFrame);
        const f32 wheelSize = height * def_->wheelScale;
        const Vec3 wheelAnchor = anchor_ + Vec3(0.0f, def_->wheelOffsetY, 0.0f);
        renderer.drawBillboard(atlas_, wheelAnchor, wheelSize, wheelSize, Vec2(0.5f, 0.5f),
                               wheelRect, Color(1.0f, 1.0f, 1.0f, 1.0f),
                               -steerSmooth_ * def_->wheelRotationScale, false);
    }
}

} // namespace ok
