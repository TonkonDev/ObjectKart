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
        std::string oktexPath = def.atlasFile;
        size_t dot = oktexPath.find_last_of('.');
        if (dot != std::string::npos) oktexPath = oktexPath.substr(0, dot) + ".oktex";
        else oktexPath += ".oktex";
        TextureDesc desc;
        std::string loadError;
        bool loaded = loadTextureFile(oktexPath, desc, loadError);
        if (!loaded) loaded = loadTextureFile(def.atlasFile, desc, loadError);
        if (loaded) {
            if (desc.width != sheet_.atlasWidth || desc.height != sheet_.atlasHeight) {
                if (!warning_.empty()) warning_ += "; ";
                warning_ += "sprite atlas size does not match metadata for '" + def.id + "'";
            }
            atlas_ = renderer.createTexture(desc);
            if (atlas_ != kInvalidTexture) {
                placeholder_ = false;
                textureReady = true;
            } else {
                ImageRGBA image;
                std::string imgErr;
                if (loadImageRGBA(def.atlasFile, image, imgErr)) {
                    atlas_ = renderer.createTexture(image.pixels.data(), image.width, image.height);
                    if (atlas_ != kInvalidTexture) { placeholder_ = false; textureReady = true; }
                    else warning_ += "; failed to upload sprite atlas";
                } else {
                    warning_ += "; " + imgErr + " (using placeholder)";
                }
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

void CharacterVisual::update(const Vec3& kartPosition, f32 kartYaw, const Vec3& cameraEye)
{
    if (!def_) return;

    forward_ = Vec3(std::sin(kartYaw), 0.0f, std::cos(kartYaw));
    right_ = Vec3(std::cos(kartYaw), 0.0f, -std::sin(kartYaw));
    anchor_ = kartPosition + right_ * mount_.x + Vec3(0.0f, mount_.y, 0.0f) + forward_ * mount_.z;

    const Vec3 toViewer = cameraEye - anchor_;
    const f32 angle = relativeViewAngle(forward_, right_, toViewer);
    direction_ = selectViewDirection(angle, direction_, def_->angularHysteresis,
                                     static_cast<int>(sheet_.body.size()));
}

void CharacterVisual::render(Renderer& renderer) const
{
    if (!def_ || atlas_ == kInvalidTexture) return;
    if (direction_ < 0 || static_cast<size_t>(direction_) >= sheet_.body.size()) return;

    const f32 height = def_->worldHeight;

    {
        const int frame = sheet_.body[static_cast<size_t>(direction_)];
        const Vec2 size = frameDrawSize(sheet_, frame, height);
        const Vec2 pivot = framePivot(sheet_, frame, sheet_.pivot);
        const Rect bodyRect = sheet_.frameRect(frame);
        renderer.drawBillboard(atlas_, anchor_, size.x, size.y, pivot, bodyRect,
                               Color(1.0f, 1.0f, 1.0f, 1.0f), 0.0f, false);
    }

    if (const std::vector<int>* frames = emotionFrames(resolvedEmotion_)) {
        const int frame = (*frames)[static_cast<size_t>(direction_)];
        const Vec2 size = frameDrawSize(sheet_, frame, height);
        const Vec2 pivot = framePivot(sheet_, frame, sheet_.pivot);
        const Rect faceRect = sheet_.frameRect(frame);
        // Emotion layer shares the anchor so the drawings line up exactly.
        renderer.drawBillboard(atlas_, anchor_, size.x, size.y, pivot, faceRect,
                               Color(1.0f, 1.0f, 1.0f, 1.0f), 0.0f, false);
    }

}

} // namespace ok
