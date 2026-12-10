#include "Content/ContentRegistry.h"

#include "Core/FileIO.h"
#include "Core/Json.h"
#include "Core/Log.h"
#include "Gameplay/KartPhysics.h"

#include <algorithm>
#include <set>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ok {

namespace {

// Sanity bounds for per-frame draw scales read from content.
constexpr f32 kMinFrameScale = 0.01f;
constexpr f32 kMaxFrameScale = 64.0f;

bool parseColor(const Json& json, Color& out)
{
    if (!json.isArray() || json.size() < 3) return false;
    out.r = clampf(json.at(0).asNumber(1.0f), 0.0f, 1.0f);
    out.g = clampf(json.at(1).asNumber(1.0f), 0.0f, 1.0f);
    out.b = clampf(json.at(2).asNumber(1.0f), 0.0f, 1.0f);
    out.a = json.size() >= 4 ? clampf(json.at(3).asNumber(1.0f), 0.0f, 1.0f) : 1.0f;
    return true;
}

Vec3 parseVec3(const Json& json, const Vec3& fallback)
{
    if (!json.isArray()) return fallback;
    if (json.size() >= 3) {
        return Vec3(json.at(0).asNumber(fallback.x), json.at(1).asNumber(fallback.y),
                    json.at(2).asNumber(fallback.z));
    }
    if (json.size() == 2) {
        // 2D tracks: X/Z with Y = 0.
        return Vec3(json.at(0).asNumber(fallback.x), 0.0f, json.at(1).asNumber(fallback.z));
    }
    return fallback;
}

bool parseIntArray(const Json& json, std::vector<int>& out)
{
    if (!json.isArray()) return false;
    out.clear();
    out.reserve(json.size());
    for (size_t i = 0; i < json.size(); ++i) out.push_back(json.at(i).asInt(-1));
    return true;
}

// Pack folders follow a simple layout (Characters/, Karts/, Tracks/, Items/).
// Walking them means a modder can drop a definition file in and see it without
// editing the manifest; explicit manifest lists remain supported for custom
// layouts and load first.
void collectJsonFiles(const std::string& dir, std::vector<std::string>& out)
{
    for (const fileio::DirEntry& entry : fileio::listDirectory(dir)) {
        if (entry.name == "." || entry.name == "..") continue;
        const std::string full = fileio::join(dir, entry.name);
        if (entry.isDirectory) {
            // A nested folder with its own manifest is a separate pack. Do not
            // pull its definitions into the parent pack by accident.
            if (fileio::exists(fileio::join(full, "manifest.json"))) continue;
            collectJsonFiles(full, out);
            continue;
        }
        if (entry.name == "manifest.json") continue;
        const std::string extension = fileio::extensionOf(entry.name);
        if (extension == "json" || extension == "JSON") out.push_back(full);
    }
}

Rect makeFrameRect(int index, const SpriteSheet& sheet)
{
    Rect rect;
    if (!sheet.hasAtlas() || index < 0) return rect;
    const int col = index % sheet.columns;
    const int row = index / sheet.columns;
    rect.x = static_cast<f32>(col * sheet.frameWidth) / static_cast<f32>(sheet.atlasWidth);
    rect.y = static_cast<f32>(row * sheet.frameHeight) / static_cast<f32>(sheet.atlasHeight);
    rect.w = static_cast<f32>(sheet.frameWidth) / static_cast<f32>(sheet.atlasWidth);
    rect.h = static_cast<f32>(sheet.frameHeight) / static_cast<f32>(sheet.atlasHeight);
    return rect;
}

} // namespace

Rect SpriteSheet::frameRect(int index) const
{
    return makeFrameRect(index, *this);
}

bool SpriteSheet::isValidFrame(int index) const
{
    return hasAtlas() && index >= 0 && index < columns * rows;
}

const char* itemBehaviourName(ItemBehaviour behaviour)
{
    switch (behaviour) {
    case ItemBehaviour::Projectile: return "projectile";
    case ItemBehaviour::Boost: return "boost";
    case ItemBehaviour::Shield: return "shield";
    }
    return "unknown";
}

bool ContentRegistry::load(const std::string& contentRoot)
{
    contentRoot_ = contentRoot;
    brand_ = Brand();
    characters_.clear();
    karts_.clear();
    tracks_.clear();
    items_.clear();
    packs_.clear();
    errors_.clear();
    warnings_.clear();
    loaded_ = false;

    const std::string baseDir = fileio::join(contentRoot_, "Base");
    loadBrand(baseDir);
    loadPacks(baseDir);
    loadModPacks(fileio::join(contentRoot_, "Mods"));

    if (characters_.empty()) addError("no character definitions loaded");
    if (karts_.empty()) addError("no kart definitions loaded");
    if (tracks_.empty()) addError("no track definitions loaded");

    // Resolve kart references; fall back to the first kart instead of crashing.
    if (!karts_.empty()) {
        for (CharacterDef& character : characters_) {
            if (character.kartId.empty() || !findKart(character.kartId)) {
                if (!character.kartId.empty()) {
                    addWarning("character '" + character.id + "' references unknown kart '" +
                               character.kartId + "', using fallback");
                }
                character.kartId = karts_.front().id;
            }
        }
    }

    // Duplicate display names are legal, duplicate IDs are not: duplicate IDs
    // are rejected at insert time in each loader.

    loaded_ = !characters_.empty() && !karts_.empty() && !tracks_.empty();
    log::info("content loaded: " + std::to_string(characters_.size()) + " characters, " +
              std::to_string(karts_.size()) + " karts, " + std::to_string(tracks_.size()) +
              " tracks, " + std::to_string(items_.size()) + " items");
    for (const std::string& warning : warnings_) log::warn(warning);
    for (const std::string& error : errors_) log::error(error);
    return loaded_;
}

bool ContentRegistry::loadBrand(const std::string& baseDir)
{
    const std::string path = fileio::join(baseDir, "brand.json");
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        addError("brand: " + error + " (using built-in fallback brand)");
        return false;
    }
    if (!json.isObject()) {
        addError("brand: root must be an object");
        return false;
    }
    brand_.id = json.getString("id", "brand.main");
    brand_.displayName = json.getString("display_name", "Object Kart");
    brand_.subtitle = json.getString("subtitle", "Object Kart Racing");
    brand_.menuTheme = json.getString("menu_theme", "default");
    if (json.getInt("schema", 0) != 1) {
        addWarning("brand: unsupported schema version " + std::to_string(json.getInt("schema", 0)));
    }
    return true;
}

bool ContentRegistry::loadPacks(const std::string& baseDir)
{
    // Packs are auto-detected from Content/Packs so a copied/exported pack does
    // not need to be listed in Base/packs.json. The optional manifest list is
    // still honoured for packs stored outside that folder.
    std::set<std::string> packIds;
    std::set<std::string> loadedRoots;

    const std::string packsDir = fileio::join(contentRoot_, "Packs");
    for (const fileio::DirEntry& entry : fileio::listDirectory(packsDir)) {
        if (!entry.isDirectory) continue;
        if (entry.name == "." || entry.name == "..") continue;
        const std::string packRoot = fileio::join(packsDir, entry.name);
        if (!fileio::exists(fileio::join(packRoot, "manifest.json"))) continue;
        if (loadedRoots.count(packRoot) != 0) continue;
        if (loadPack(packRoot, packIds)) loadedRoots.insert(packRoot);
    }

    const std::string packsPath = fileio::join(baseDir, "packs.json");
    Json packsJson;
    std::string error;
    if (Json::parseFile(packsPath, packsJson, error) && packsJson.isObject()) {
        const Json& list = packsJson["packs"];
        if (list.isArray()) {
            for (size_t i = 0; i < list.size(); ++i) {
                const std::string relative = list.at(i).asString();
                if (relative.empty()) continue;
                const std::string packRoot = fileio::join(contentRoot_, relative);
                if (loadedRoots.count(packRoot) != 0) continue;
                if (!fileio::exists(fileio::join(packRoot, "manifest.json"))) continue;
                if (loadPack(packRoot, packIds)) loadedRoots.insert(packRoot);
            }
        }
    }

    if (packs_.empty()) {
        addError("packs: no pack manifests found under '" + packsDir + "'");
        return false;
    }
    return true;
}

bool ContentRegistry::loadModPacks(const std::string& modsDir)
{
    std::set<std::string> packIds;
    for (const auto& p : packs_) packIds.insert(p.id);
    for (const fileio::DirEntry& entry : fileio::listDirectory(modsDir)) {
        if (!entry.isDirectory) continue;
        if (entry.name == "." || entry.name == "..") continue;
        const std::string packRoot = fileio::join(modsDir, entry.name);
        if (!fileio::exists(fileio::join(packRoot, "manifest.json"))) continue;
        loadPack(packRoot, packIds);
    }
    return true;
}

bool ContentRegistry::loadPack(const std::string& packRoot, std::set<std::string>& packIds)
{
    const std::string manifestPath = fileio::join(packRoot, "manifest.json");
        Json manifest;
        std::string manifestError;
        if (!Json::parseFile(manifestPath, manifest, manifestError)) {
            addError("pack: " + manifestError);
            return false;
        }

        PackDef pack;
        pack.id = manifest.getString("id");
        pack.name = manifest.getString("name", pack.id);
        pack.version = manifest.getString("version", "0.0.0");
        pack.gameVersion = manifest.getString("game_version", "0.0.0");
        pack.rootPath = packRoot;
        if (pack.id.empty()) {
            addError(manifestPath + ": missing pack id");
            return false;
        }
        if (!packIds.insert(pack.id).second) {
            addError(manifestPath + ": duplicate pack id '" + pack.id + "'");
            return false;
        }
        if (manifest.getInt("schema", 0) != 1) {
            addWarning(manifestPath + ": unknown schema version, continuing");
        }
        const Json& deps = manifest["dependencies"];
        if (deps.isArray()) {
            for (size_t d = 0; d < deps.size(); ++d) pack.dependencies.push_back(deps.at(d).asString());
        }
        packs_.push_back(pack);

        std::set<std::string> characterFiles;
        auto loadCharacterOnce = [&](const std::string& path) {
            if (characterFiles.insert(path).second) loadCharacter(path, pack.id);
        };
        const Json& characterList = manifest["characters"];
        if (characterList.isArray()) {
            for (size_t c = 0; c < characterList.size(); ++c) {
                const std::string entry = characterList.at(c).asString();
                if (entry.empty()) {
                    addError(manifestPath + ": characters[" + std::to_string(c) + "] is not a string");
                    continue;
                }
                loadCharacterOnce(fileio::join(packRoot, entry));
            }
        }
        std::vector<std::string> autoCharacters;
        collectJsonFiles(fileio::join(packRoot, "Characters"), autoCharacters);
        std::sort(autoCharacters.begin(), autoCharacters.end());
        for (const std::string& path : autoCharacters) loadCharacterOnce(path);

        std::set<std::string> kartFiles;
        auto loadKartOnce = [&](const std::string& path) {
            if (kartFiles.insert(path).second) loadKart(path, pack.id);
        };
        const Json& kartList = manifest["karts"];
        if (kartList.isArray()) {
            for (size_t c = 0; c < kartList.size(); ++c) {
                const std::string entry = kartList.at(c).asString();
                if (entry.empty()) continue;
                loadKartOnce(fileio::join(packRoot, entry));
            }
        }
        std::vector<std::string> autoKarts;
        collectJsonFiles(fileio::join(packRoot, "Karts"), autoKarts);
        std::sort(autoKarts.begin(), autoKarts.end());
        for (const std::string& path : autoKarts) loadKartOnce(path);

        std::set<std::string> trackFiles;
        auto loadTrackOnce = [&](const std::string& path) {
            if (trackFiles.insert(path).second) loadTrack(path, pack.id);
        };
        const Json& trackList = manifest["tracks"];
        if (trackList.isArray()) {
            for (size_t c = 0; c < trackList.size(); ++c) {
                const std::string entry = trackList.at(c).asString();
                if (entry.empty()) continue;
                loadTrackOnce(fileio::join(packRoot, entry));
            }
        }
        std::vector<std::string> autoTracks;
        collectJsonFiles(fileio::join(packRoot, "Tracks"), autoTracks);
        std::sort(autoTracks.begin(), autoTracks.end());
        for (const std::string& path : autoTracks) loadTrackOnce(path);

        std::set<std::string> itemFiles;
        auto loadItemOnce = [&](const std::string& path) {
            if (itemFiles.insert(path).second) loadItem(path, pack.id);
        };
        const Json& itemList = manifest["items"];
        if (itemList.isArray()) {
            for (size_t c = 0; c < itemList.size(); ++c) {
                const std::string entry = itemList.at(c).asString();
                if (entry.empty()) continue;
                loadItemOnce(fileio::join(packRoot, entry));
            }
        }
        std::vector<std::string> autoItems;
        collectJsonFiles(fileio::join(packRoot, "Items"), autoItems);
        std::sort(autoItems.begin(), autoItems.end());
        for (const std::string& path : autoItems) loadItemOnce(path);
    return true;
}

bool ContentRegistry::loadCharacter(const std::string& path, const std::string& packId)
{
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        addError("character: " + error);
        return false;
    }
    if (!json.isObject()) {
        addError(path + ": character root must be an object");
        return false;
    }

    CharacterDef def;
    def.id = json.getString("id");
    def.sourcePath = path;
    def.packId = packId;
    if (def.id.empty()) {
        addError(path + ": character is missing 'id'");
        return false;
    }
    if (findCharacter(def.id)) {
        addError(path + ": duplicate character id '" + def.id + "'");
        return false;
    }
    if (json.getInt("schema", 0) != 1) {
        addWarning(path + ": unknown schema version");
    }

    def.displayName = json.getString("display_name", def.id);
    def.description = json.getString("description", "");
    def.kartId = json.getString("kart", "");
    def.defaultEmotion = json.getString("default_emotion", "normal");
    def.silhouette = json.getString("silhouette", "circle");
    def.worldHeight = maxf(0.2f, json.getNumber("height", 1.15f));
    def.angularHysteresis = maxf(0.05f, json.getNumber("view_hysteresis", 0.55f));
    def.mountOffset = parseVec3(json["mount"], def.mountOffset);
    def.color = Color(0.9f, 0.4f, 0.3f);
    parseColor(json["color"], def.color);

    def.aiSkill = clampf(json.getNumber("ai_skill", def.aiSkill), 0.75f, 1.05f);
    def.aiAggression = clampf(json.getNumber("ai_aggression", def.aiAggression), 0.7f, 1.3f);

    const Json& sprites = json["sprites"];
    if (sprites.isObject()) {
        def.sprite.atlasWidth = sprites.getInt("atlas_width", def.sprite.atlasWidth);
        def.sprite.atlasHeight = sprites.getInt("atlas_height", def.sprite.atlasHeight);
        def.sprite.frameWidth = sprites.getInt("frame_width", def.sprite.frameWidth);
        def.sprite.frameHeight = sprites.getInt("frame_height", def.sprite.frameHeight);
        def.sprite.columns = sprites.getInt("columns", def.sprite.columns);
        if (def.sprite.atlasHeight > 0 && def.sprite.frameHeight > 0 && def.sprite.columns > 0) {
            def.sprite.rows = def.sprite.atlasHeight / def.sprite.frameHeight;
        }
        parseIntArray(sprites["body"], def.sprite.body);

        const Json& pivot = sprites["pivot"];
        if (pivot.isArray() && pivot.size() >= 2) {
            def.sprite.pivot = Vec2(pivot.at(0).asNumber(0.5f), pivot.at(1).asNumber(0.95f));
        }
        // Per-cell draw scale: keeps frames authored at a lower pixel resolution
        // the same world size as the rest of the sheet.
        const Json& frameScale = sprites["frame_scale"];
        if (frameScale.isArray()) {
            def.sprite.frameScale.clear();
            for (size_t i = 0; i < frameScale.size(); ++i) {
                def.sprite.frameScale.push_back(
                    clampf(frameScale.at(i).asNumber(1.0f), kMinFrameScale, kMaxFrameScale));
            }
        }
        def.atlasFile = sprites.getString("atlas_file", "");
        if (!def.atlasFile.empty()) {
            def.atlasFile = fileio::join(fileio::directoryOf(path), def.atlasFile);
        }

        const Json& emotionsJson = sprites["emotions"];
        if (emotionsJson.isObject()) {
            for (const auto& member : emotionsJson.members()) {
                std::vector<int> frames;
                parseIntArray(member.second, frames);
                if (!def.sprite.body.empty() && frames.size() != def.sprite.body.size()) {
                    addWarning(path + ": emotion '" + member.first + "' has " +
                               std::to_string(frames.size()) + " frames, expected " +
                               std::to_string(def.sprite.body.size()) + " view directions");
                }
                def.sprite.emotions[member.first] = frames;
            }
        }

        if (!def.sprite.hasAtlas()) {
            addWarning(path + ": sprite atlas metadata incomplete, placeholder layout will be used");
        }
        if (def.sprite.body.size() < 4 || (def.sprite.body.size() % 2) != 0) {
            addWarning(path + ": 'body' must list an even number of view frames (8, 16, ...)");
        }
        // Validate frame indices against atlas dimensions.
        for (int index : def.sprite.body) {
            if (!def.sprite.isValidFrame(index)) {
                addError(path + ": body frame index " + std::to_string(index) +
                         " is outside the atlas");
                def.sprite.body.clear();
                break;
            }
        }
        for (const auto& emotion : def.sprite.emotions) {
            for (int index : emotion.second) {
                if (!def.sprite.isValidFrame(index)) {
                    addError(path + ": emotion '" + emotion.first + "' frame " +
                             std::to_string(index) + " is outside the atlas");
                    def.sprite.emotions[emotion.first].clear();
                    break;
                }
            }
        }
    } else {
        addWarning(path + ": no 'sprites' object, placeholder layout will be used");
    }

    // Emotion list: explicit list wins, otherwise derive from sprite metadata.
    const Json& emotionList = json["emotions"];
    if (emotionList.isArray()) {
        for (size_t i = 0; i < emotionList.size(); ++i) {
            const std::string name = emotionList.at(i).asString();
            if (!name.empty()) def.emotions.push_back(name);
        }
    } else {
        for (const auto& member : def.sprite.emotions) def.emotions.push_back(member.first);
    }
    if (def.emotions.empty()) def.emotions.push_back("normal");
    if (std::find(def.emotions.begin(), def.emotions.end(), def.defaultEmotion) == def.emotions.end()) {
        def.defaultEmotion = def.emotions.front();
    }

    characters_.push_back(def);
    return true;
}

bool ContentRegistry::loadKart(const std::string& path, const std::string& packId)
{
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        addError("kart: " + error);
        return false;
    }
    if (!json.isObject()) {
        addError(path + ": kart root must be an object");
        return false;
    }

    KartDef def;
    def.id = json.getString("id");
    def.sourcePath = path;
    def.packId = packId;
    if (def.id.empty()) {
        addError(path + ": kart is missing 'id'");
        return false;
    }
    if (findKart(def.id)) {
        addError(path + ": duplicate kart id '" + def.id + "'");
        return false;
    }
    def.displayName = json.getString("display_name", def.id);
    def.description = json.getString("description", "");
    def.visualScale = maxf(0.1f, json.getNumber("visual_scale", 1.0f));
    const std::string rawModel = json.getString("model", "");
    if (!rawModel.empty()) {
        def.modelPath = fileio::join(fileio::directoryOf(path), rawModel);
    } else {
        def.modelPath.clear();
    }
    def.characterMount = parseVec3(json["character_mount"], def.characterMount);
    parseColor(json["body_color"], def.bodyColor);
    parseColor(json["accent_color"], def.accentColor);

    const Json& physics = json["physics"];
    if (physics.isObject()) {
        KartPhysicsDef& p = def.physics;
        p.maxSpeed = maxf(4.0f, physics.getNumber("max_speed", p.maxSpeed));
        p.acceleration = maxf(1.0f, physics.getNumber("acceleration", p.acceleration));
        p.braking = maxf(1.0f, physics.getNumber("braking", p.braking));
        p.reverseSpeed = maxf(1.0f, physics.getNumber("reverse_speed", p.reverseSpeed));
        p.drag = maxf(0.0f, physics.getNumber("drag", p.drag));
        p.grip = maxf(0.5f, physics.getNumber("grip", p.grip));
        p.steerRate = maxf(0.1f, physics.getNumber("steer_rate", p.steerRate));
        p.driftSteerRate = maxf(0.1f, physics.getNumber("drift_steer_rate", p.driftSteerRate));
        p.mass = clampf(physics.getNumber("mass", p.mass), 0.3f, 3.0f);
        p.offroadSpeedFactor = clampf(physics.getNumber("offroad_speed_factor",
                                                       p.offroadSpeedFactor), 0.1f, 1.0f);
        p.boostFactor = maxf(1.0f, physics.getNumber("boost_factor", p.boostFactor));
        p.launchAssist = clampf(physics.getNumber("launch_assist", p.launchAssist), 1.0f, 2.5f);
        p.accelFalloff = clampf(physics.getNumber("accel_falloff", p.accelFalloff), 0.0f, 0.9f);
        p.coastDecel = maxf(0.0f, physics.getNumber("coast_decel", p.coastDecel));
        p.reverseAccel = maxf(1.0f, physics.getNumber("reverse_accel", p.reverseAccel));
        p.reverseDelay = clampf(physics.getNumber("reverse_delay", p.reverseDelay), 0.0f, 0.6f);
        p.steerResponse = maxf(1.0f, physics.getNumber("steer_response", p.steerResponse));
        p.highSpeedSteer =
            clampf(physics.getNumber("high_speed_steer", p.highSpeedSteer), 0.0f, 0.85f);
        p.airControl = clampf(physics.getNumber("air_control", p.airControl), 0.0f, 1.0f);
        p.airGravity = maxf(1.0f, physics.getNumber("air_gravity", p.airGravity));
        // Drift feel (new names; old keys remain valid for existing packs).
        p.driftEntrySpeed =
            maxf(1.0f, physics.getNumber("drift_entry_speed", p.driftEntrySpeed));
        p.driftHopStrength = maxf(
            0.0f, physics.getNumber("drift_hop_strength",
                                    physics.getNumber("hop_strength", p.driftHopStrength)));
        p.driftEntrySteer = clampf(
            physics.getNumber("drift_entry_steer", p.driftEntrySteer), 0.02f, 0.6f);
        p.driftGripMultiplier = clampf(
            physics.getNumber("drift_grip_multiplier", p.driftGripMultiplier), 0.05f, 1.0f);
        p.driftLateralFriction = maxf(
            0.05f, physics.getNumber("drift_lateral_friction", p.driftLateralFriction));
        p.driftSteeringSensitivity =
            clampf(physics.getNumber("drift_steering_sensitivity", p.driftSteeringSensitivity),
                   0.2f, 2.0f);
        p.driftMaxAngle =
            clampf(physics.getNumber("drift_max_angle", p.driftMaxAngle), 0.05f, 0.7f);
        p.driftAngleRecovery =
            maxf(0.1f, physics.getNumber("drift_angle_recovery", p.driftAngleRecovery));
        p.driftChargeRate = maxf(0.05f, physics.getNumber("drift_charge_rate", p.driftChargeRate));
        p.driftSteeringChargeMultiplier = maxf(
            0.0f, physics.getNumber("drift_steering_charge_multiplier",
                                    p.driftSteeringChargeMultiplier));
        p.driftMomentumKeep =
            clampf(physics.getNumber("drift_momentum_keep", p.driftMomentumKeep), 0.0f, 0.99f);
        p.driftChargeMax = maxf(0.2f, physics.getNumber("drift_charge_max", p.driftChargeMax));
        p.miniTurboThreshold =
            maxf(0.05f, physics.getNumber("mini_turbo_threshold", p.miniTurboThreshold));
        p.superMiniTurboThreshold = maxf(
            p.miniTurboThreshold + 0.01f,
            physics.getNumber("super_mini_turbo_threshold",
                              physics.getNumber("drift_tier_2", p.superMiniTurboThreshold)));
        p.ultraMiniTurboThreshold = maxf(
            p.superMiniTurboThreshold + 0.01f,
            physics.getNumber("ultra_mini_turbo_threshold",
                              physics.getNumber("drift_tier_3", p.ultraMiniTurboThreshold)));
        p.driftChargeMax = maxf(p.driftChargeMax, p.ultraMiniTurboThreshold);
        p.miniTurboDuration =
            maxf(0.05f, physics.getNumber("mini_turbo_duration", p.miniTurboDuration));
        p.superMiniTurboDuration = maxf(
            0.05f, physics.getNumber("super_mini_turbo_duration",
                                     physics.getNumber("boost_time_2", p.superMiniTurboDuration)));
        p.ultraMiniTurboDuration = maxf(
            0.05f, physics.getNumber("ultra_mini_turbo_duration",
                                     physics.getNumber("boost_time_3", p.ultraMiniTurboDuration)));
        p.miniTurboStrength = maxf(
            0.0f, physics.getNumber("mini_turbo_strength",
                                    physics.getNumber("boost_kick_1", p.miniTurboStrength)));
        p.superMiniTurboStrength = maxf(
            0.0f, physics.getNumber("super_mini_turbo_strength",
                                    physics.getNumber("boost_kick_2", p.superMiniTurboStrength)));
        p.ultraMiniTurboStrength = maxf(
            0.0f, physics.getNumber("ultra_mini_turbo_strength",
                                    physics.getNumber("boost_kick_3", p.ultraMiniTurboStrength)));
        p.driftRecoveryDuration = maxf(
            0.05f, physics.getNumber("drift_recovery_duration", p.driftRecoveryDuration));
    } else {
        addWarning(path + ": no 'physics' object, using defaults");
    }

    const Json& collision = json["collision"];
    if (collision.isObject()) {
        def.collisionHalfExtents = parseVec3(collision["half_extents"], def.collisionHalfExtents);
        def.collisionRadius = maxf(0.2f, collision.getNumber("radius", def.collisionRadius));
    }

    const Json& wheels = json["wheels"];
    if (wheels.isArray() && wheels.size() >= 4) {
        for (int i = 0; i < 4; ++i) {
            def.wheelOffsets[i] = parseVec3(wheels.at(static_cast<size_t>(i)), def.wheelOffsets[i]);
        }
    }

    karts_.push_back(def);
    return true;
}

bool ContentRegistry::loadTrack(const std::string& path, const std::string& packId)
{
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        addError("track: " + error);
        return false;
    }
    if (!json.isObject()) {
        addError(path + ": track root must be an object");
        return false;
    }

    TrackDef def;
    def.id = json.getString("id");
    def.sourcePath = path;
    def.packId = packId;
    if (def.id.empty()) {
        addError(path + ": track is missing 'id'");
        return false;
    }
    if (findTrack(def.id)) {
        addError(path + ": duplicate track id '" + def.id + "'");
        return false;
    }
    def.displayName = json.getString("display_name", def.id);
    def.width = maxf(4.0f, json.getNumber("width", def.width));
    def.laps = json.getInt("laps", def.laps);
    if (def.laps < 1) def.laps = 1;
    def.checkpoints = json.getInt("checkpoints", def.checkpoints);
    if (def.checkpoints < 4) def.checkpoints = 4;
    def.wallInset = maxf(0.2f, json.getNumber("wall_inset", def.wallInset));
    def.scenerySeed = json.getInt("scenery_seed", def.scenerySeed);
    def.geometryPath = json.getString("geometry", "");
    def.collisionPath = json.getString("collision", "");
    def.lightmapPath = json.getString("lightmap", "");
    def.musicPath = json.getString("music", "");
    parseColor(json["road_color"], def.roadColor);
    parseColor(json["curb_color_a"], def.curbColorA);
    parseColor(json["curb_color_b"], def.curbColorB);
    parseColor(json["wall_color"], def.wallColor);
    parseColor(json["grass_color"], def.grassColor);
    parseColor(json["dirt_color"], def.dirtColor);
    parseColor(json["ice_color"], def.iceColor);
    parseColor(json["boost_color_a"], def.boostColorA);
    parseColor(json["boost_color_b"], def.boostColorB);

    const Json& pads = json["boost_pads"];
    if (pads.isArray()) {
        for (size_t i = 0; i < pads.size(); ++i) {
            const Json& entry = pads.at(i);
            if (!entry.isObject()) {
                addWarning(path + ": boost_pads[" + std::to_string(i) + "] is not an object");
                continue;
            }
            BoostPadDef pad;
            pad.arc = maxf(0.0f, entry.getNumber("arc", pad.arc));
            pad.at = entry.getNumber("at", -1.0f);
            pad.lateral = entry.getNumber("lateral", pad.lateral);
            pad.halfLength = clampf(entry.getNumber("length", 8.0f) * 0.5f, 0.5f, 40.0f);
            pad.halfWidth = clampf(entry.getNumber("width", 5.0f) * 0.5f, 0.5f, 20.0f);
            def.boostPads.push_back(pad);
        }
    }

    const Json& zones = json["surface_zones"];
    if (zones.isArray()) {
        for (size_t i = 0; i < zones.size(); ++i) {
            const Json& entry = zones.at(i);
            if (!entry.isObject()) {
                addWarning(path + ": surface_zones[" + std::to_string(i) + "] is not an object");
                continue;
            }
            SurfaceZoneDef zone;
            zone.arcStart = entry.getNumber("arc_start", 0.0f);
            zone.arcEnd = entry.getNumber("arc_end", 0.0f);
            zone.atStart = entry.getNumber("at_start", -1.0f);
            zone.atEnd = entry.getNumber("at_end", -1.0f);
            zone.lateralMin = entry.getNumber("lateral_min", zone.lateralMin);
            zone.lateralMax = entry.getNumber("lateral_max", zone.lateralMax);
            const std::string name = entry.getString("surface", "dirt");
            if (!surfaceFromName(name, zone.surface)) {
                addWarning(path + ": unknown surface '" + name + "', using dirt");
                zone.surface = SurfaceType::Dirt;
            }
            if (zone.atStart < 0.0f && zone.atEnd < 0.0f && zone.arcEnd <= zone.arcStart) {
                addWarning(path + ": surface zone " + std::to_string(i) +
                           " has an empty arc range, ignoring");
                continue;
            }
            def.surfaceZones.push_back(zone);
        }
    }

    const Json& points = json["centerline"];
    if (!points.isArray() || points.size() < 3) {
        addError(path + ": 'centerline' must contain at least 3 points");
        return false;
    }
    for (size_t i = 0; i < points.size(); ++i) {
        const Json& point = points.at(i);
        if (!point.isArray() || point.size() < 2) {
            addError(path + ": centerline point " + std::to_string(i) + " is invalid");
            return false;
        }
        def.points.push_back(parseVec3(point, Vec3(0, 0, 0)));
    }

    tracks_.push_back(def);
    return true;
}

bool ContentRegistry::loadItem(const std::string& path, const std::string& packId)
{
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        addError("item: " + error);
        return false;
    }

    ItemDef def;
    def.id = json.getString("id");
    def.sourcePath = path;
    def.packId = packId;
    if (def.id.empty()) {
        addError(path + ": item is missing 'id'");
        return false;
    }
    if (findItem(def.id)) {
        addError(path + ": duplicate item id '" + def.id + "'");
        return false;
    }
    def.displayName = json.getString("display_name", def.id);
    def.iconPath = json.getString("icon", "");
    def.modelPath = json.getString("model", "");
    def.duration = maxf(0.1f, json.getNumber("duration", def.duration));
    def.speed = maxf(1.0f, json.getNumber("speed", def.speed));
    def.count = json.getInt("count", def.count);

    const std::string behaviour = json.getString("behaviour", "boost");
    if (behaviour == "projectile") def.behaviour = ItemBehaviour::Projectile;
    else if (behaviour == "boost") def.behaviour = ItemBehaviour::Boost;
    else if (behaviour == "shield") def.behaviour = ItemBehaviour::Shield;
    else {
        addWarning(path + ": unknown item behaviour '" + behaviour + "', using boost");
        def.behaviour = ItemBehaviour::Boost;
    }

    items_.push_back(def);
    return true;
}

const CharacterDef* ContentRegistry::findCharacter(const std::string& id) const
{
    for (const CharacterDef& def : characters_) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

const KartDef* ContentRegistry::findKart(const std::string& id) const
{
    for (const KartDef& def : karts_) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

const TrackDef* ContentRegistry::findTrack(const std::string& id) const
{
    for (const TrackDef& def : tracks_) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

const ItemDef* ContentRegistry::findItem(const std::string& id) const
{
    for (const ItemDef& def : items_) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

} // namespace ok
