#include "CharacterSpriteSet.h"

#include "nlohmann/json.hpp"

#include <fstream>
#include <sstream>
#include <vector>

namespace ok {
namespace {

const char* kEmotionKeys[kCharacterEmotions] = {"normal", "happy", "scared", "sad"};

std::vector<int> readFrameArray(const nlohmann::json& value)
{
    std::vector<int> frames;
    if (!value.is_array()) return frames;
    for (const auto& entry : value) {
        if (entry.is_number_integer()) frames.push_back(entry.get<int>());
    }
    return frames;
}

} // namespace

bool CharacterSpriteSet::Load(const std::string& characterDirectory, std::string* error)
{
    auto fail = [error](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    if (characterDirectory.empty()) return fail("character directory is empty");

    std::string base = characterDirectory;
    while (!base.empty() && (base.back() == '/' || base.back() == '\\')) base.pop_back();
    const char separator =
#ifdef _WIN32
        '\\';
#else
        '/';
#endif

    // A project folder uses character.json; an engine pack names the file after
    // the character folder (<id>/<id>.json).
    std::string metadata = base + separator + "character.json";
    {
        std::ifstream probe(metadata, std::ios::binary);
        if (!probe) {
            const size_t slash = base.find_last_of("/\\");
            const std::string folder = slash == std::string::npos ? base : base.substr(slash + 1);
            metadata = base + separator + folder + ".json";
        }
    }

    std::ifstream input(metadata, std::ios::binary);
    if (!input) return fail("cannot open " + metadata);
    std::ostringstream buffer;
    buffer << input.rdbuf();

    nlohmann::json root = nlohmann::json::parse(buffer.str(), nullptr, false);
    if (root.is_discarded() || !root.is_object()) return fail("character JSON is not valid");

    for (auto& emotion : sprites_) {
        for (SpriteInfo& info : emotion) info = SpriteInfo();
    }
    root_ = base;
    name_ = root.value("display_name", root.value("name", std::string()));
    description_ = root.value("description", std::string());
    aiSkill_ = root.value("ai_skill", 1.0f);
    aiAggression_ = root.value("ai_aggression", 1.0f);
    worldHeight_ = root.value("height", 1.15f);
    atlasPath_.clear();
    atlasFile_.clear();
    atlasWidth_ = 0;
    atlasHeight_ = 0;
    frameWidth_ = 0;
    frameHeight_ = 0;
    columns_ = 0;
    rows_ = 0;

    const float defaultU = root.contains("default_pivot") && root["default_pivot"].is_object()
                               ? root["default_pivot"].value("u", 0.5f)
                               : 0.5f;
    const float defaultV = root.contains("default_pivot") && root["default_pivot"].is_object()
                               ? root["default_pivot"].value("v", 1.0f)
                               : 1.0f;

    if (!root.contains("sprites") || !root["sprites"].is_object()) {
        if (error) error->clear();
        return true;
    }

    const nlohmann::json& sprites = root["sprites"];
    const std::string atlasFile = sprites.value("atlas_file", std::string());

    if (!atlasFile.empty()) {
        // Sprite sheet: indices point into a grid of identical frames.
        atlasFile_ = atlasFile;
        atlasPath_ = base + separator + atlasFile;
        atlasWidth_ = sprites.value("atlas_width", 0);
        atlasHeight_ = sprites.value("atlas_height", 0);
        frameWidth_ = sprites.value("frame_width", 0);
        frameHeight_ = sprites.value("frame_height", 0);
        columns_ = sprites.value("columns", 0);
        rows_ = frameHeight_ > 0 ? atlasHeight_ / frameHeight_ : 0;

        float pivotU = 0.5f;
        float pivotV = 1.0f;
        if (sprites.contains("pivot") && sprites["pivot"].is_array() &&
            sprites["pivot"].size() >= 2) {
            if (sprites["pivot"][0].is_number()) pivotU = sprites["pivot"][0].get<float>();
            if (sprites["pivot"][1].is_number()) pivotV = sprites["pivot"][1].get<float>();
        }

        // Optional per-cell draw scale written by the exporter.
        std::vector<float> frameScales;
        if (sprites.contains("frame_scale") && sprites["frame_scale"].is_array()) {
            for (const auto& entry : sprites["frame_scale"]) {
                frameScales.push_back(entry.is_number() ? entry.get<float>() : 1.0f);
            }
        }

        const int cells = columns_ * rows_;
        auto fillFrames = [&](int emotion, const std::vector<int>& frames) {
            for (int d = 0; d < kCharacterDirections && d < static_cast<int>(frames.size()); ++d) {
                const int index = frames[static_cast<size_t>(d)];
                if (columns_ <= 0 || rows_ <= 0 || frameWidth_ <= 0 || frameHeight_ <= 0 ||
                    atlasWidth_ <= 0 || atlasHeight_ <= 0 || index < 0 || index >= cells) {
                    continue;
                }
                SpriteInfo& info = sprites_[static_cast<size_t>(emotion)][static_cast<size_t>(d)];
                info.present = true;
                info.frameIndex = index;
                info.file = atlasFile_;
                info.absolutePath = atlasPath_;
                info.width = frameWidth_;
                info.height = frameHeight_;
                const int column = index % columns_;
                const int row = index / columns_;
                info.u0 = static_cast<float>(column * frameWidth_) / static_cast<float>(atlasWidth_);
                info.u1 = static_cast<float>((column + 1) * frameWidth_) /
                          static_cast<float>(atlasWidth_);
                info.v0 = static_cast<float>(row * frameHeight_) / static_cast<float>(atlasHeight_);
                info.v1 = static_cast<float>((row + 1) * frameHeight_) /
                          static_cast<float>(atlasHeight_);
                info.pivotU = pivotU;
                info.pivotV = pivotV;
                const float scale =
                    index < static_cast<int>(frameScales.size())
                        ? frameScales[static_cast<size_t>(index)]
                        : 1.0f;
                info.scale = scale > 0.0f ? scale : 1.0f;
            }
        };

        if (sprites.contains("emotions") && sprites["emotions"].is_object()) {
            for (int e = 0; e < kCharacterEmotions; ++e) {
                const std::string key = kEmotionKeys[e];
                if (!sprites["emotions"].contains(key)) continue;
                fillFrames(e, readFrameArray(sprites["emotions"][key]));
            }
        }
        if (sprites.contains("body") && sprites["body"].is_array() &&
            !sprites_[0][0].present) {
            fillFrames(0, readFrameArray(sprites["body"]));
        }

        if (error) error->clear();
        return true;
    }

    // Legacy package: one image per direction.
    for (int e = 0; e < kCharacterEmotions; ++e) {
        const std::string key = kEmotionKeys[e];
        if (!sprites.contains(key) || !sprites[key].is_array()) continue;
        for (const auto& entry : sprites[key]) {
            if (!entry.is_object()) continue;
            const int direction = entry.value("index", -1);
            if (direction < 0 || direction >= kCharacterDirections) continue;
            SpriteInfo& info = sprites_[static_cast<size_t>(e)][static_cast<size_t>(direction)];
            info.file = entry.value("file", std::string());
            if (info.file.empty()) continue;
            info.present = true;
            info.width = entry.value("width", 0);
            info.height = entry.value("height", 0);
            info.pivotU = entry.contains("pivot") && entry["pivot"].is_object()
                              ? entry["pivot"].value("u", defaultU)
                              : defaultU;
            info.pivotV = entry.contains("pivot") && entry["pivot"].is_object()
                              ? entry["pivot"].value("v", defaultV)
                              : defaultV;
            info.absolutePath = base + separator + info.file;
        }
    }

    if (error) error->clear();
    return true;
}

namespace {

int nearestPresentDirection(const std::array<SpriteInfo, kCharacterDirections>& slots,
                            int direction)
{
    for (int radius = 0; radius <= kCharacterDirections / 2; ++radius) {
        const int before = (direction - radius + kCharacterDirections) % kCharacterDirections;
        if (slots[static_cast<size_t>(before)].present) return before;
        const int after = (direction + radius) % kCharacterDirections;
        if (slots[static_cast<size_t>(after)].present) return after;
    }
    return -1;
}

} // namespace

const SpriteInfo& CharacterSpriteSet::GetSprite(Emotion emotion, int direction) const
{
    const int e = static_cast<int>(emotion);
    if (e < 0 || e >= kCharacterEmotions) return missing_;
    if (direction < 0 || direction >= kCharacterDirections) return missing_;
    const SpriteInfo& slot = sprites_[static_cast<size_t>(e)][static_cast<size_t>(direction)];
    if (slot.present) return slot;

    // The character does not have a sprite for this exact angle: reuse the
    // closest one it does have, so an incomplete character still draws every
    // view instead of a hole.
    const int nearest = nearestPresentDirection(sprites_[static_cast<size_t>(e)], direction);
    if (nearest >= 0) {
        return sprites_[static_cast<size_t>(e)][static_cast<size_t>(nearest)];
    }
    return missing_;
}

int CharacterSpriteSet::ResolvedDirection(Emotion emotion, int direction) const
{
    const int e = static_cast<int>(emotion);
    if (e < 0 || e >= kCharacterEmotions) return -1;
    if (direction < 0 || direction >= kCharacterDirections) return -1;
    if (sprites_[static_cast<size_t>(e)][static_cast<size_t>(direction)].present) return -1;
    const int nearest = nearestPresentDirection(sprites_[static_cast<size_t>(e)], direction);
    if (nearest >= 0) return nearest;
    return -1;
}

int CharacterSpriteSet::LoadedCount() const
{
    int total = 0;
    for (const auto& emotion : sprites_) {
        for (const SpriteInfo& info : emotion) {
            if (info.present) ++total;
        }
    }
    return total;
}

} // namespace ok
