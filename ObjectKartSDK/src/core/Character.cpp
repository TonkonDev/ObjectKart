#include "core/Character.h"

#include "assets/ImageIO.h"
#include "platform/PathUtil.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>

namespace sdk {
namespace {

const char* kEmotionKeys[kEmotionCount] = {"normal", "happy", "scared", "sad"};
const char* kEmotionNames[kEmotionCount] = {"Normal", "Happy", "Scared", "Sad"};

const char* kDirectionNames[kDirectionCount] = {
    "Front",       "Front-right", "Front-right", "Front-right",
    "Right",       "Back-right",  "Back-right",  "Back-right",
    "Back",        "Back-left",   "Back-left",   "Back-left",
    "Left",        "Front-left",  "Front-left",  "Front-left",
};

double roundTo3(float value)
{
    return std::round(static_cast<double>(value) * 1000.0) / 1000.0;
}

std::string format(const char* fmt, ...)
{
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

} // namespace

const char* emotionKey(Emotion emotion)
{
    const int index = static_cast<int>(emotion);
    if (index < 0 || index >= kEmotionCount) return kEmotionKeys[0];
    return kEmotionKeys[index];
}

const char* emotionDisplayName(Emotion emotion)
{
    const int index = static_cast<int>(emotion);
    if (index < 0 || index >= kEmotionCount) return kEmotionNames[0];
    return kEmotionNames[index];
}

Emotion emotionFromKey(const std::string& key, bool& ok)
{
    for (int i = 0; i < kEmotionCount; ++i) {
        if (key == kEmotionKeys[i]) {
            ok = true;
            return static_cast<Emotion>(i);
        }
    }
    ok = false;
    return Emotion::Normal;
}

const DirectionInfo& directionInfo(int index)
{
    static DirectionInfo table[kDirectionCount];
    static bool initialised = false;
    if (!initialised) {
        for (int i = 0; i < kDirectionCount; ++i) {
            table[i].index = i;
            table[i].name = kDirectionNames[i];
            table[i].degrees = static_cast<float>(i) * kDegreesPerDirection;
        }
        initialised = true;
    }
    if (index < 0) index = 0;
    if (index >= kDirectionCount) index = kDirectionCount - 1;
    return table[index];
}

int directionForAzimuth(float azimuthDegrees)
{
    float angle = azimuthDegrees;
    while (angle < 0.0f) angle += 360.0f;
    while (angle >= 360.0f) angle -= 360.0f;
    const int index = static_cast<int>(angle / kDegreesPerDirection + 0.5f);
    return ((index % kDirectionCount) + kDirectionCount) % kDirectionCount;
}

SpriteSlot& Character::slot(Emotion emotion, int direction)
{
    int e = static_cast<int>(emotion);
    e = std::max(0, std::min(kEmotionCount - 1, e));
    const int d = std::max(0, std::min(kDirectionCount - 1, direction));
    return slots[static_cast<size_t>(e)][static_cast<size_t>(d)];
}

const SpriteSlot& Character::slot(Emotion emotion, int direction) const
{
    return const_cast<Character*>(this)->slot(emotion, direction);
}

int Character::importedCount() const
{
    int total = 0;
    for (int e = 0; e < kEmotionCount; ++e) {
        total += importedCount(static_cast<Emotion>(e));
    }
    return total;
}

int Character::importedCount(Emotion emotion) const
{
    int count = 0;
    for (int d = 0; d < kDirectionCount; ++d) {
        if (slot(emotion, d).hasSprite()) ++count;
    }
    return count;
}

void Character::applyDefaultPivotToAll()
{
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            SpriteSlot& s = slots[static_cast<size_t>(e)][static_cast<size_t>(d)];
            if (!s.pivotOverridden) {
                s.pivotU = defaultPivotU;
                s.pivotV = defaultPivotV;
            }
        }
    }
}

void Character::clearAllSprites()
{
    for (auto& emotionSlots : slots) {
        for (SpriteSlot& s : emotionSlots) s = SpriteSlot();
    }
}

float pivotU(const Character& character, const SpriteSlot& slot)
{
    return slot.pivotOverridden ? slot.pivotU : character.defaultPivotU;
}

float pivotV(const Character& character, const SpriteSlot& slot)
{
    return slot.pivotOverridden ? slot.pivotV : character.defaultPivotV;
}

std::string spriteRelativePath(Emotion emotion, int direction, const std::string& extension)
{
    const std::string ext = extension.empty() ? std::string("png") : extension;
    char number[8];
    std::snprintf(number, sizeof(number), "%02d", direction);
    return std::string("sprites/") + emotionKey(emotion) + "/" + emotionKey(emotion) + "_" + number + "." + ext;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

ValidationReport validateCharacter(const Character& character, const std::string& projectRoot)
{
    ValidationReport report;
    auto add = [&report](IssueSeverity severity, std::string message, int emotion, int direction) {
        ValidationIssue issue;
        issue.severity = severity;
        issue.message = std::move(message);
        issue.emotion = emotion;
        issue.direction = direction;
        report.issues.push_back(issue);
        if (severity == IssueSeverity::Error) ++report.errorCount;
        else ++report.warningCount;
    };

    if (character.id.empty()) add(IssueSeverity::Error, "Character identifier is empty.", -1, -1);
    if (character.name.empty()) add(IssueSeverity::Warning, "Character name is empty.", -1, -1);
    if (!character.iconFile.empty() && !projectRoot.empty() &&
        !fsx::exists(fsx::join(projectRoot, character.iconFile))) {
        add(IssueSeverity::Error, "Icon file is missing on disk (" + character.iconFile + ").", -1,
            -1);
    }
    if (character.worldHeight < kWorldHeightMin || character.worldHeight > kWorldHeightMax) {
        add(IssueSeverity::Warning,
            format("World height %.2f m is outside the usable range %.2f..%.2f m.",
                   static_cast<double>(character.worldHeight),
                   static_cast<double>(kWorldHeightMin),
                   static_cast<double>(kWorldHeightMax)),
            -1, -1);
    }
    if (character.defaultPivotU < 0.0f || character.defaultPivotU > 1.0f ||
        character.defaultPivotV < 0.0f || character.defaultPivotV > 1.0f) {
        add(IssueSeverity::Error, "Default pivot is outside the 0..1 image range.", -1, -1);
    }
    if (character.aiSkill < kAiSkillMin || character.aiSkill > kAiSkillMax) {
        add(IssueSeverity::Warning,
            format("AI skill %.3f is outside the engine range %.2f..%.2f.",
                   static_cast<double>(character.aiSkill), static_cast<double>(kAiSkillMin),
                   static_cast<double>(kAiSkillMax)),
            -1, -1);
    }
    if (character.aiAggression < kAiAggressionMin || character.aiAggression > kAiAggressionMax) {
        add(IssueSeverity::Warning,
            format("AI aggression %.3f is outside the engine range %.2f..%.2f.",
                   static_cast<double>(character.aiAggression),
                   static_cast<double>(kAiAggressionMin),
                   static_cast<double>(kAiAggressionMax)),
            -1, -1);
    }

    std::map<std::string, std::string> fileOwners;
    int totalImported = 0;

    for (int e = 0; e < kEmotionCount; ++e) {
        const Emotion emotion = static_cast<Emotion>(e);
        int missing = 0;
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& s = character.slot(emotion, d);
            if (!s.hasSprite()) {
                ++missing;
                continue;
            }
            ++totalImported;

            const std::string label = format("%s / %s", emotionDisplayName(emotion), directionInfo(d).name);

            if (s.sourceWidth <= 0 || s.sourceHeight <= 0) {
                add(IssueSeverity::Error,
                    label + ": image dimensions are missing from the metadata.", e, d);
            }
            if (pivotU(character, s) < 0.0f || pivotU(character, s) > 1.0f ||
                pivotV(character, s) < 0.0f || pivotV(character, s) > 1.0f) {
                add(IssueSeverity::Error, label + ": pivot is outside the 0..1 image range.", e, d);
            }

            const std::string ext = fsx::extension(s.relativePath);
            const bool supported = ext == "png" || ext == "tga" || ext == "bmp" || ext == "jpg" || ext == "jpeg";
            if (!supported) {
                add(IssueSeverity::Error,
                    label + ": unsupported image format '." + ext + "'.", e, d);
            }

            const std::string absolutePath = projectRoot.empty()
                                                 ? s.relativePath
                                                 : fsx::join(projectRoot, s.relativePath);
            if (!projectRoot.empty() && !fsx::exists(absolutePath)) {
                add(IssueSeverity::Error, label + ": file is missing on disk (" + s.relativePath + ").", e, d);
            } else if (!projectRoot.empty()) {
                int decodedWidth = 0;
                int decodedHeight = 0;
                if (!readImageSize(absolutePath, decodedWidth, decodedHeight)) {
                    add(IssueSeverity::Error,
                        label + ": image could not be decoded (corrupted or unsupported file).", e, d);
                } else if (s.sourceWidth > 0 && s.sourceHeight > 0 &&
                           (decodedWidth != s.sourceWidth || decodedHeight != s.sourceHeight)) {
                    add(IssueSeverity::Warning,
                        format("%s: file is %dx%d but the metadata says %dx%d.", label.c_str(),
                               decodedWidth, decodedHeight, s.sourceWidth, s.sourceHeight)
                            .c_str(),
                        e, d);
                }
            }

            const std::string key = fsx::absolute(absolutePath);
            auto found = fileOwners.find(key);
            if (found != fileOwners.end()) {
                add(IssueSeverity::Error,
                    label + ": same file is also used by " + found->second + ".", e, d);
            } else {
                fileOwners.emplace(key, label);
            }
        }
        if (missing > 0) {
            add(IssueSeverity::Warning,
                format("%s has %d of %d directions missing.", emotionDisplayName(emotion), missing, kDirectionCount),
                e, -1);
        }

        // Dimension consistency inside one emotion: drift is a warning only,
        // because images are never resized by the SDK.
        int width = 0;
        int height = 0;
        bool inconsistent = false;
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& s = character.slot(emotion, d);
            if (!s.hasSprite()) continue;
            if (width == 0) {
                width = s.sourceWidth;
                height = s.sourceHeight;
            } else if (s.sourceWidth != width || s.sourceHeight != height) {
                inconsistent = true;
            }
        }
        if (inconsistent) {
            add(IssueSeverity::Warning,
                format("%s mixes different image sizes. Images are kept as-is; the preview uses each "
                       "image's own aspect ratio.",
                       emotionDisplayName(emotion)),
                e, -1);
        }
    }

    if (totalImported == 0) {
        add(IssueSeverity::Warning, "No sprites imported yet.", -1, -1);
    } else if (totalImported < kSpriteSlotCount) {
        add(IssueSeverity::Warning,
            format("Character is incomplete (%d of %d sprites).", totalImported, kSpriteSlotCount),
            -1, -1);
    }

    return report;
}

// ---------------------------------------------------------------------------
// Serialisation
// ---------------------------------------------------------------------------

std::string characterToJson(const Character& character)
{
    nlohmann::ordered_json root;
    root["schema_version"] = character.schemaVersion;
    root["id"] = character.id;
    root["name"] = character.name;
    root["description"] = character.description;
    if (!character.iconFile.empty()) root["icon"] = character.iconFile;
    root["height"] = roundTo3(character.worldHeight);
    root["ai_skill"] = roundTo3(character.aiSkill);
    root["ai_aggression"] = roundTo3(character.aiAggression);

    nlohmann::ordered_json defaultPivot;
    defaultPivot["u"] = character.defaultPivotU;
    defaultPivot["v"] = character.defaultPivotV;
    root["default_pivot"] = defaultPivot;

    nlohmann::ordered_json directions = nlohmann::ordered_json::array();
    for (int d = 0; d < kDirectionCount; ++d) {
        nlohmann::ordered_json entry;
        entry["index"] = d;
        entry["name"] = directionInfo(d).name;
        entry["degrees"] = directionInfo(d).degrees;
        directions.push_back(entry);
    }
    root["directions"] = directions;

    nlohmann::ordered_json emotions = nlohmann::ordered_json::object();
    for (int e = 0; e < kEmotionCount; ++e) {
        const Emotion emotion = static_cast<Emotion>(e);
        nlohmann::ordered_json spriteArray = nlohmann::ordered_json::array();
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& s = character.slot(emotion, d);
            if (!s.hasSprite()) continue;
            nlohmann::ordered_json entry;
            entry["index"] = d;
            entry["file"] = s.relativePath;
            entry["width"] = s.sourceWidth;
            entry["height"] = s.sourceHeight;
            nlohmann::ordered_json pivot;
            pivot["u"] = pivotU(character, s);
            pivot["v"] = pivotV(character, s);
            entry["pivot"] = pivot;
            entry["pivot_override"] = s.pivotOverridden;
            spriteArray.push_back(entry);
        }
        emotions[emotionKey(emotion)] = spriteArray;
    }
    root["sprites"] = emotions;

    return root.dump(2) + "\n";
}

LoadResult characterFromJson(const std::string& jsonText, Character& out)
{
    LoadResult result;
    nlohmann::json root = nlohmann::json::parse(jsonText, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        result.error = "character.json is not valid JSON.";
        return result;
    }

    Character character;
    character.schemaVersion = root.value("schema_version", 1);
    if (character.schemaVersion > 1) {
        result.warnings.push_back("File uses a newer schema version; unknown fields were ignored.");
    }
    character.id = root.value("id", std::string());
    character.name = root.value("name", std::string());
    character.description = root.value("description", std::string());
    character.iconFile = root.value("icon", std::string());
    character.worldHeight =
        std::max(kWorldHeightMin, std::min(kWorldHeightMax, root.value("height", kWorldHeightDefault)));

    const float rawSkill = root.value("ai_skill", kAiSkillDefault);
    const float rawAggression = root.value("ai_aggression", kAiAggressionDefault);
    character.aiSkill = std::max(kAiSkillMin, std::min(kAiSkillMax, rawSkill));
    character.aiAggression =
        std::max(kAiAggressionMin, std::min(kAiAggressionMax, rawAggression));
    if (rawSkill != character.aiSkill) {
        result.warnings.push_back(format("ai_skill %.3f was outside %.2f..%.2f and was clamped.",
                                         static_cast<double>(rawSkill),
                                         static_cast<double>(kAiSkillMin),
                                         static_cast<double>(kAiSkillMax)));
    }
    if (rawAggression != character.aiAggression) {
        result.warnings.push_back(
            format("ai_aggression %.3f was outside %.2f..%.2f and was clamped.",
                   static_cast<double>(rawAggression), static_cast<double>(kAiAggressionMin),
                   static_cast<double>(kAiAggressionMax)));
    }

    if (root.contains("default_pivot") && root["default_pivot"].is_object()) {
        const auto& pivot = root["default_pivot"];
        character.defaultPivotU = pivot.value("u", 0.5f);
        character.defaultPivotV = pivot.value("v", 1.0f);
    }

    if (root.contains("sprites") && root["sprites"].is_object()) {
        for (int e = 0; e < kEmotionCount; ++e) {
            const Emotion emotion = static_cast<Emotion>(e);
            const std::string key = emotionKey(emotion);
            if (!root["sprites"].contains(key)) continue;
            const auto& array = root["sprites"][key];
            if (!array.is_array()) continue;
            for (const auto& entry : array) {
                if (!entry.is_object()) continue;
                const int direction = entry.value("index", -1);
                if (direction < 0 || direction >= kDirectionCount) {
                    result.warnings.push_back("Ignored a sprite entry with an invalid direction index.");
                    continue;
                }
                SpriteSlot& s = character.slot(emotion, direction);
                s.relativePath = entry.value("file", std::string());
                s.sourceWidth = entry.value("width", 0);
                s.sourceHeight = entry.value("height", 0);
                if (entry.contains("pivot") && entry["pivot"].is_object()) {
                    s.pivotU = entry["pivot"].value("u", character.defaultPivotU);
                    s.pivotV = entry["pivot"].value("v", character.defaultPivotV);
                }
                s.pivotOverridden = entry.value("pivot_override", false);
                if (!s.pivotOverridden) {
                    s.pivotU = character.defaultPivotU;
                    s.pivotV = character.defaultPivotV;
                }
            }
        }
    }

    if (character.id.empty()) {
        result.error = "character.json has no 'id' field.";
        return result;
    }

    out = character;
    result.ok = true;
    return result;
}

} // namespace sdk
