#pragma once

#include <array>
#include <string>
#include <vector>

namespace sdk {

// ---------------------------------------------------------------------------
// Sprite organisation
//
// A character is 16 viewing directions x 4 emotions = 64 independent images.
// There are no atlases and no animation frames.
//
// DIRECTION NUMBERING (explicit, do not rely on engine defaults):
//   index 0 is FRONT (12 o'clock) and the numbering advances clockwise.
//   angle = index * 22.5 degrees.
//
//   Camera azimuth used by the 3D preview is measured from the character's
//   front axis, positive toward the character's right (world +X when the
//   character faces +Z). Sprite selection is round(azimuth / 22.5) mod 16,
//   so azimuth 0 -> index 0, 90 -> index 4 (Right), 180 -> index 8 (Back).
//
// The runtime loader documents the same convention; a game engine whose
// positive yaw runs the other way must negate the yaw before looking up a
// sprite instead of renumbering the assets.
// ---------------------------------------------------------------------------

constexpr int kDirectionCount = 16;
constexpr int kEmotionCount = 4;
constexpr int kSpriteSlotCount = kDirectionCount * kEmotionCount;
constexpr float kDegreesPerDirection = 22.5f;

// AI personality ranges. These mirror the engine, which clamps the same values
// when it loads a character, so the editor never writes something the game will
// silently change.
constexpr float kAiSkillMin = 0.75f;
constexpr float kAiSkillMax = 1.05f;
constexpr float kAiAggressionMin = 0.70f;
constexpr float kAiAggressionMax = 1.30f;
constexpr float kAiSkillDefault = 1.0f;
constexpr float kAiAggressionDefault = 1.0f;

// World height in metres, the same value the engine's CharacterDef::height uses.
// The sprite is drawn this tall, so it is also what makes a character the right
// size next to a kart (a kart body is about 1 m tall and 2.5 m long).
constexpr float kWorldHeightDefault = 1.15f;
constexpr float kWorldHeightMin = 0.30f;
constexpr float kWorldHeightMax = 3.00f;

enum class Emotion : int {
    Normal = 0,
    Happy = 1,
    Scared = 2,
    Sad = 3,
};

const char* emotionKey(Emotion emotion);        // "normal" (used in paths + JSON)
const char* emotionDisplayName(Emotion emotion); // "Normal"
Emotion emotionFromKey(const std::string& key, bool& ok);

struct DirectionInfo {
    int index = 0;
    const char* name = "";
    float degrees = 0.0f;
};

const DirectionInfo& directionInfo(int index);
// Maps a camera azimuth in degrees to a sprite direction index.
int directionForAzimuth(float azimuthDegrees);

// ---------------------------------------------------------------------------
// Sprite slot
// ---------------------------------------------------------------------------

struct SpriteSlot {
    // Path relative to the character project root, always using '/' separators.
    // Empty when the slot has no sprite.
    std::string relativePath;
    int sourceWidth = 0;
    int sourceHeight = 0;

    // Pivot in normalised image coordinates: (0,0) is the top-left corner of
    // the original image and (1,1) the bottom-right corner, so the default
    // bottom-centre pivot is (0.5, 1.0). The value is stored, not baked into
    // the image.
    float pivotU = 0.5f;
    float pivotV = 1.0f;
    bool pivotOverridden = false;

    bool hasSprite() const { return !relativePath.empty(); }
};

struct SpriteKey {
    Emotion emotion = Emotion::Normal;
    int direction = 0;
};

// ---------------------------------------------------------------------------
// Character
// ---------------------------------------------------------------------------

struct Character {
    int schemaVersion = 1;
    std::string id;    // folder-safe identifier, e.g. "my_character"
    std::string name;  // display name, free text

    // Shown on the race setup screen by the engine (display_name / description).
    std::string description;

    // Optional icon, relative to the project root (e.g. "icon.png"). Exported
    // with the pack and referenced from the character JSON as "icon".
    std::string iconFile;

    // Drawn height in metres; exported as "height".
    float worldHeight = kWorldHeightDefault;

    // Personality / AI traits, stored with the engine's own field names.
    // skill scales an AI racer's top speed and acceleration, aggression scales
    // its steering gain, corner commitment and willingness to take risks. These
    // only affect computer-controlled racers; the player's kart is unchanged.
    float aiSkill = kAiSkillDefault;
    float aiAggression = kAiAggressionDefault;

    // Shared default pivot, applied to every slot that has no override.
    float defaultPivotU = 0.5f;
    float defaultPivotV = 1.0f;

    std::array<std::array<SpriteSlot, kDirectionCount>, kEmotionCount> slots{};

    SpriteSlot& slot(Emotion emotion, int direction);
    const SpriteSlot& slot(Emotion emotion, int direction) const;

    int importedCount() const;
    int importedCount(Emotion emotion) const;

    // Applies the default pivot to every slot without an override.
    void applyDefaultPivotToAll();
    void clearAllSprites();
};

// A slot's effective pivot: its override when present, otherwise the default.
float pivotU(const Character& character, const SpriteSlot& slot);
float pivotV(const Character& character, const SpriteSlot& slot);

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

enum class IssueSeverity { Warning, Error };

struct ValidationIssue {
    IssueSeverity severity = IssueSeverity::Warning;
    std::string message;
    int emotion = -1;   // -1 when the issue is character-wide
    int direction = -1;
    bool hasSlot() const { return emotion >= 0 && direction >= 0; }
};

struct ValidationReport {
    std::vector<ValidationIssue> issues;
    int errorCount = 0;
    int warningCount = 0;
    bool ok() const { return errorCount == 0; }
};

// `projectRoot` may be empty to skip on-disk checks.
ValidationReport validateCharacter(const Character& character, const std::string& projectRoot);

// ---------------------------------------------------------------------------
// Serialisation (metadata/CharacterMetadata.h + .cpp)
// ---------------------------------------------------------------------------

struct LoadResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
};

std::string characterToJson(const Character& character);
LoadResult characterFromJson(const std::string& jsonText, Character& out);

// "sprites/normal/normal_04.png"
std::string spriteRelativePath(Emotion emotion, int direction, const std::string& extension);

} // namespace sdk
