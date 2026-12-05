#pragma once

#include "Content/ContentTypes.h"
#include "Math/Math.h"

namespace ok {

// View directions per character sprite sheet. Content may still ship 8 (legacy)
// or any other even count; the helpers below take the count from the sheet.
constexpr int kDefaultDirectionCount = 16;

struct SpriteLayout {
    SpriteSheet sheet;
    bool needsPlaceholder = true;
    bool describedByContent = false;
    std::string warning;
};

// Fills in any missing sprite metadata from the character definition so that
// content authors only need to override what differs from the defaults.
// Never hardcodes one atlas size: every value comes from the definition.
SpriteLayout resolveSpriteLayout(const CharacterDef& def);

// Billboard size in metres for one frame. It depends only on the authored
// world height, the frame's pixel aspect and the sheet's per-frame scale, never
// on the frame's pixel resolution: a direction authored at 125 px draws the
// same size as one authored at 2000 px.
Vec2 frameDrawSize(const SpriteSheet& sheet, int frameIndex, f32 worldHeight);

// Pivot in cell space for a frame drawn with a per-frame scale. The pivot is
// authored against the source image, which sits bottom-centred inside a cell
// that is `frameScale` times larger; without this adjustment the anchor would
// drift by (scale - 1) x the authored offset.
Vec2 framePivot(const SpriteSheet& sheet, int frameIndex, const Vec2& imagePivot);

// Angle between the kart's forward axis and the direction to the viewer,
// measured around +Y. 0 means the viewer is in front of the character.
f32 relativeViewAngle(const Vec3& kartForward, const Vec3& kartRight, const Vec3& toViewer);

// Nearest view sector (0 = front, directions/4 = right, directions/2 = back).
int sectorFromAngle(f32 angleRadians, int directions = kDefaultDirectionCount);
f32 directionCenterAngle(int direction, int directions = kDefaultDirectionCount);

// Angular hysteresis keeps billboards from flickering between adjacent
// drawings when the camera sits near a sector boundary.
int selectViewDirection(f32 angleRadians, int currentDirection, f32 hysteresis,
                        int directions = kDefaultDirectionCount);

const char* directionName(int direction, int directions = kDefaultDirectionCount);

} // namespace ok
