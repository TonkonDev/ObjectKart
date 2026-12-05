#include "Gameplay/CharacterSprite.h"

#include <cmath>
#include <cstdio>

namespace ok {

namespace {

const char* kDefaultEmotions[] = {"normal", "happy", "surprised", "angry", "scared"};

int defaultFrameSize(f32 worldHeight)
{
    // Placeholder resolution is a content default, not an engine assumption.
    (void)worldHeight;
    return 64;
}

bool framesFit(const SpriteSheet& sheet, const std::vector<int>& frames)
{
    for (int index : frames) {
        if (!sheet.isValidFrame(index)) return false;
    }
    return true;
}

bool validDirectionCount(size_t count)
{
    return count >= 4 && count <= 32 && (count % 2) == 0;
}

} // namespace

SpriteLayout resolveSpriteLayout(const CharacterDef& def)
{
    SpriteLayout layout;
    SpriteSheet sheet = def.sprite;

    if (sheet.frameWidth <= 0) sheet.frameWidth = defaultFrameSize(def.worldHeight);
    if (sheet.frameHeight <= 0) sheet.frameHeight = sheet.frameWidth;
    if (sheet.columns <= 0) sheet.columns = kDefaultDirectionCount;

    // Emotion rows: use the definition's list, keeping at least one.
    std::vector<std::string> emotions = def.emotions;
    if (emotions.empty()) {
        for (const char* name : kDefaultEmotions) emotions.push_back(name);
    }
    if (emotions.size() > 5) emotions.resize(5);

    if (sheet.rows <= 0) sheet.rows = 1 + static_cast<int>(emotions.size());
    if (sheet.rows < 1) sheet.rows = 1;
    if (sheet.atlasWidth <= 0) sheet.atlasWidth = sheet.columns * sheet.frameWidth;
    if (sheet.atlasHeight <= 0) sheet.atlasHeight = sheet.rows * sheet.frameHeight;
    if (sheet.frameWidth > 0) sheet.rows = sheet.atlasHeight / sheet.frameHeight;

    if (!validDirectionCount(sheet.body.size())) {
        layout.warning = "character body frame count is not an even view count; using defaults";
        sheet.body.clear();
        for (int i = 0; i < kDefaultDirectionCount; ++i) sheet.body.push_back(i);
    }
    if (!framesFit(sheet, sheet.body)) {
        layout.warning = "character body frames exceed atlas dimensions; using defaults";
        sheet.body.clear();
        for (int i = 0; i < kDefaultDirectionCount; ++i) sheet.body.push_back(i);
    }
    const int directions = static_cast<int>(sheet.body.size());

    if (sheet.emotions.empty()) {
        int row = 1;
        for (const std::string& emotion : emotions) {
            std::vector<int> frames;
            for (int i = 0; i < directions; ++i) frames.push_back(row * sheet.columns + i);
            sheet.emotions[emotion] = frames;
            ++row;
        }
    }
    for (auto it = sheet.emotions.begin(); it != sheet.emotions.end();) {
        if (it->second.size() != static_cast<size_t>(directions) || !framesFit(sheet, it->second)) {
            if (layout.warning.empty()) {
                layout.warning = "emotion '" + it->first +
                                 "' frames are invalid; emotion will fall back to default";
            }
            it = sheet.emotions.erase(it);
        } else {
            ++it;
        }
    }
    if (sheet.emotions.empty()) {
        std::vector<int> frames;
        for (int i = 0; i < directions; ++i) frames.push_back(i);
        sheet.emotions["normal"] = frames;
    }

    // No steering wheel layer: the wheel is painted into the character art and
    // stays static with it, so a sheet is only body rows plus emotion rows.
    if (sheet.pivot.x <= 0.0f && sheet.pivot.y <= 0.0f) sheet.pivot = Vec2(0.5f, 0.95f);

    layout.sheet = sheet;
    layout.describedByContent = def.sprite.hasAtlas();
    layout.needsPlaceholder = def.atlasFile.empty();
    return layout;
}

Vec2 frameDrawSize(const SpriteSheet& sheet, int frameIndex, f32 worldHeight)
{
    const f32 aspect = sheet.frameHeight > 0
                           ? static_cast<f32>(sheet.frameWidth) / static_cast<f32>(sheet.frameHeight)
                           : 1.0f;
    // Per-frame scale compensates for source art authored at a different pixel
    // resolution than the sheet's frame.
    const f32 height = worldHeight * sheet.frameScaleAt(frameIndex);
    return Vec2(height * aspect, height);
}

Vec2 framePivot(const SpriteSheet& sheet, int frameIndex, const Vec2& imagePivot)
{
    const f32 scale = sheet.frameScaleAt(frameIndex);
    if (std::fabs(scale - 1.0f) < 1e-4f) return imagePivot;
    // The image occupies the bottom-centre 1/scale of the cell.
    return Vec2(0.5f + (imagePivot.x - 0.5f) / scale, 1.0f - (1.0f - imagePivot.y) / scale);
}

f32 relativeViewAngle(const Vec3& kartForward, const Vec3& kartRight, const Vec3& toViewer)
{
    const f32 x = dot(toViewer, kartRight);
    const f32 z = dot(toViewer, kartForward);
    return std::atan2(x, z);
}

namespace {

int normalizedDirections(int directions)
{
    if (directions < 4 || directions > 32 || (directions % 2) != 0) {
        return kDefaultDirectionCount;
    }
    return directions;
}

} // namespace

int sectorFromAngle(f32 angleRadians, int directions)
{
    directions = normalizedDirections(directions);
    const f32 step = TAU / static_cast<f32>(directions);
    int sector = static_cast<int>(std::lround(angleRadians / step));
    sector %= directions;
    if (sector < 0) sector += directions;
    return sector;
}

f32 directionCenterAngle(int direction, int directions)
{
    directions = normalizedDirections(directions);
    return wrapPi(static_cast<f32>(direction) * (TAU / static_cast<f32>(directions)));
}

int selectViewDirection(f32 angleRadians, int currentDirection, f32 hysteresis, int directions)
{
    directions = normalizedDirections(directions);
    if (currentDirection < 0 || currentDirection >= directions) {
        return sectorFromAngle(angleRadians, directions);
    }
    const f32 step = TAU / static_cast<f32>(directions);
    const f32 center = directionCenterAngle(currentDirection, directions);
    const f32 threshold = (0.5f + clampf(hysteresis, 0.0f, 1.0f) * 0.35f) * step;
    if (std::fabs(wrapPi(angleRadians - center)) <= threshold) return currentDirection;
    return sectorFromAngle(angleRadians, directions);
}

const char* directionName(int direction, int directions)
{
    static const char* names[8] = {"front", "front-right", "right", "back-right",
                                   "back", "back-left", "left", "front-left"};
    directions = normalizedDirections(directions);
    if (direction < 0 || direction >= directions) return "unknown";
    if (directions == 8) return names[direction];
    static char label[32];
    const int degrees = static_cast<int>(
        std::lround(static_cast<f32>(direction) * (360.0f / static_cast<f32>(directions))));
    std::snprintf(label, sizeof(label), "dir %d (%d deg)", direction, degrees);
    return label;
}

} // namespace ok
