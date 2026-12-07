#pragma once

#include <array>
#include <string>

// Runtime loader for character packages exported by the Character SDK.
//
// Two layouts are understood:
//
//   * Engine pack (preferred): one sprite-sheet PNG plus the grid metadata the
//     ObjectKart loader uses (atlas_width/height, frame_width/height, columns,
//     body + emotion frame indices). Every slot then reports the frame index and
//     the normalized rectangle inside the sheet.
//   * Legacy package: one PNG per direction, described by the per-slot "file"
//     entries. The rectangle is the whole image and frameIndex stays -1.
//
// Usage:
//   ok::CharacterSpriteSet character;
//   character.Load("Content/Packs/my_pack/Characters/my_character");
//   const ok::SpriteInfo& front = character.GetSprite(ok::Emotion::Normal, 0);
//   draw(atlas, front.u0, front.v0, front.u1, front.v1, front.pivotU, front.pivotV);
//
// Direction convention (identical to the editor):
//   index 0 = front, numbering advances clockwise in 22.5 degree steps.
//   A camera azimuth measured from the character's front, positive toward its
//   right, maps to round(azimuth / 22.5) % 16.
namespace ok {

enum class Emotion : int { Normal = 0, Happy = 1, Scared = 2, Sad = 3 };

constexpr int kCharacterDirections = 16;
constexpr int kCharacterEmotions = 4;

struct SpriteInfo {
    bool present = false;
    std::string file;         // sheet file (or per-image file for legacy packages)
    std::string absolutePath; // resolved path
    int frameIndex = -1;      // atlas cell; -1 for per-image packages
    int width = 0;            // frame width in pixels
    int height = 0;           // frame height in pixels

    // Normalized rectangle inside the sheet, top-left origin.
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;

    float pivotU = 0.5f; // 0 = left edge
    float pivotV = 1.0f; // 0 = top edge, 1 = bottom edge

    // Drawn size multiplier for this frame (the pack's "frame_scale"). Multiply
    // the billboard size by it so art authored at a lower pixel resolution is
    // drawn at the same world size as the rest of the sheet (1.0 = no change).
    float scale = 1.0f;
};

class CharacterSpriteSet {
public:
    bool Load(const std::string& characterDirectory, std::string* error = nullptr);

    const SpriteInfo& GetSprite(Emotion emotion, int direction) const;
    int LoadedCount() const;

    // Direction of the sprite actually returned by GetSprite when the requested
    // slot is missing (the closest present slot). -1 when the slot itself is
    // present or no sprite is available at all.
    int ResolvedDirection(Emotion emotion, int direction) const;
    const std::string& Root() const { return root_; }
    const std::string& Name() const { return name_; }
    const std::string& Description() const { return description_; }
    // Drawn height in metres (the engine's CharacterDef::height).
    float WorldHeight() const { return worldHeight_; }

    // Sprite sheet. AtlasPath() is empty for legacy per-image packages.
    bool HasAtlas() const { return !atlasPath_.empty(); }
    const std::string& AtlasPath() const { return atlasPath_; }
    const std::string& AtlasFile() const { return atlasFile_; }
    int AtlasWidth() const { return atlasWidth_; }
    int AtlasHeight() const { return atlasHeight_; }
    int FrameWidth() const { return frameWidth_; }
    int FrameHeight() const { return frameHeight_; }
    int Columns() const { return columns_; }
    int Rows() const { return rows_; }

    // Personality / AI traits authored in the editor. Feed these into the AI
    // driver (the engine's CharacterDef::aiSkill / aiAggression): skill scales
    // top speed and acceleration, aggression scales steering and risk taking.
    // The player's kart is never scaled by them.
    float AiSkill() const { return aiSkill_; }
    float AiAggression() const { return aiAggression_; }

private:
    std::string root_;
    std::string name_;
    std::string description_;
    std::string atlasPath_;
    std::string atlasFile_;
    int atlasWidth_ = 0;
    int atlasHeight_ = 0;
    int frameWidth_ = 0;
    int frameHeight_ = 0;
    int columns_ = 0;
    int rows_ = 0;
    float aiSkill_ = 1.0f;
    float aiAggression_ = 1.0f;
    float worldHeight_ = 1.15f;
    SpriteInfo missing_;
    std::array<std::array<SpriteInfo, kCharacterDirections>, kCharacterEmotions> sprites_{};
};

} // namespace ok
