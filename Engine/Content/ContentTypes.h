#pragma once

#include "Core/Types.h"
#include "Math/Math.h"
#include "Rendering/Renderer.h"

#include <map>
#include <string>
#include <vector>

namespace ok {

struct Brand {
    std::string id = "brand.main";
    std::string displayName = "Object Kart";
    std::string subtitle = "Object Kart Racing";
    std::string menuTheme = "default";
};

// Metadata describing where a character's frames live. Everything here comes
// from the character JSON so packs can use any atlas/frame dimensions.
struct SpriteSheet {
    int atlasWidth = 0;
    int atlasHeight = 0;
    int frameWidth = 0;
    int frameHeight = 0;
    int columns = 0;
    int rows = 0;

    std::vector<int> body;                              // 8 frame indices
    std::map<std::string, std::vector<int>> emotions;   // emotion -> 8 indices

    Vec2 pivot = Vec2(0.5f, 0.95f);

    // Optional per-cell draw scale, index-aligned with the frame grid. Source
    // art authored at a lower pixel resolution is packed at its native size
    // into a larger cell, so without this a direction would be drawn at a size
    // proportional to its pixel resolution instead of the authored height.
    // 1.0 (or a missing entry) means no change, so old sheets are unaffected.
    std::vector<f32> frameScale;

    f32 frameScaleAt(int index) const
    {
        if (index < 0 || static_cast<size_t>(index) >= frameScale.size()) return 1.0f;
        const f32 scale = frameScale[static_cast<size_t>(index)];
        return scale > 0.0f ? scale : 1.0f;
    }

    bool hasAtlas() const
    {
        return atlasWidth > 0 && atlasHeight > 0 && frameWidth > 0 && frameHeight > 0 &&
               columns > 0 && rows > 0;
    }

    // Normalized texture rectangle, top-left origin, flipped for the backend.
    Rect frameRect(int index) const;
    bool isValidFrame(int index) const;
};

struct CharacterDef {
    std::string id;
    std::string displayName;
    std::string description;
    std::string packId;
    std::string kartId;
    std::string defaultEmotion = "normal";
    std::string silhouette = "circle";

    Color color = Color(0.9f, 0.4f, 0.3f);
    f32 worldHeight = 1.15f;             // world units, per character
    // Tweak applied on top of the kart's seat point (KartDef::characterMount),
    // not a second seat height: the sprite's pivot sits on the seat. Raise y
    // only for art whose pivot is not its seat contact (it would float).
    Vec3 mountOffset = Vec3(0.0f, 0.1f, 0.1f);
    Vec2 pivot = Vec2(0.5f, 0.95f);
    f32 angularHysteresis = 0.55f;       // in 45-degree sector units
    f32 aiSkill = 1.0f;                  // AI top speed / acceleration multiplier
    f32 aiAggression = 1.0f;             // AI steering multiplier

    SpriteSheet sprite;

    // Optional real artwork: a single atlas PNG using the metadata above.
    // When it is missing the placeholder atlas is generated instead.
    std::string atlasFile;

    std::string rootPath;                // folder containing character.json
    std::string sourcePath;

    std::vector<std::string> emotions;

    const std::vector<std::string>& emotionList() const { return emotions; }
};

// Surface kinds shared by content (track zones) and physics. Keeping the enum
// here avoids a ContentTypes -> Gameplay include cycle.
enum class SurfaceType {
    Road,
    Curb,
    Grass,
    Dirt,
    Ice,
    BoostPad,
};

// Central handling configuration. Every value is data driven: the kart JSON
// may override any field under "physics", so balance changes never need a
// rebuild of gameplay code.
struct KartPhysicsDef {
    f32 maxSpeed = 27.0f;
    f32 acceleration = 20.0f;
    f32 braking = 32.0f;
    f32 reverseSpeed = 8.0f;
    f32 drag = 0.75f;
    f32 grip = 8.5f;
    f32 steerRate = 2.0f;
    f32 driftSteerRate = 2.50f;   // DriftHandling: how eagerly the nose turns in
    f32 offroadSpeedFactor = 0.55f;
    f32 boostFactor = 1.35f;
    f32 mass = 1.0f;

    // Feel tuning.
    f32 launchAssist = 1.55f;   // extra torque off the line (arcade punch)
    f32 accelFalloff = 0.55f;   // share of torque lost at top speed
    f32 coastDecel = 6.5f;      // engine braking when the throttle is released
    f32 reverseAccel = 12.0f;
    f32 reverseDelay = 0.18f;   // brake hold before reverse engages
    f32 steerResponse = 9.0f;   // steering ramp rate (1/s); smooths keyboard input
    f32 highSpeedSteer = 0.30f; // steering authority lost at top speed
    f32 airControl = 0.55f;
    f32 airGravity = 24.0f;

    // ---- Directional drift + mini-turbo (central handling config) --------
    // Entry: hold drift + steer; a short hop starts the slide. The button and
    // steering may arrive in either order: the drift engages as soon as both
    // are held with enough speed, and only a release re-arms it.
    f32 driftEntrySpeed = 8.0f;          // m/s required to start/keep a drift
    f32 driftHopStrength = 3.2f;         // vertical kick of the entry hop
    f32 driftEntrySteer = 0.10f;         // steering magnitude that starts it
    // Slide model: low lateral grip lets the velocity point wider than the
    // nose, a controlled slip angle rather than a rail.
    f32 driftGripMultiplier = 0.30f;     // fraction of normal grip while drifting
    f32 driftLateralFriction = 1.25f;    // 1/s lateral velocity damping in a drift
    f32 driftSteeringSensitivity = 1.0f; // analog steering authority multiplier
    f32 driftMaxAngle = 0.32f;           // rad; hard cap on the slip angle
    f32 driftAngleRecovery = 2.6f;       // 1/s the body re-aligns after release
    // Charge: duration is the main factor; steering into the drift adds a
    // modest bonus. Levels are preserved until the drift is released.
    f32 driftChargeRate = 1.0f;          // charge/second at full pace & steering
    f32 driftChargeMax = 3.6f;           // stops accumulating at the top tier
    f32 driftSteeringChargeMultiplier = 0.7f; // extra charge from commitment
    f32 driftMomentumKeep = 0.92f;       // scrub returned as forward drive
    f32 miniTurboThreshold = 0.85f;
    f32 superMiniTurboThreshold = 1.7f;
    f32 ultraMiniTurboThreshold = 2.9f;
    // Boost: same top-speed factor for every tier; the tiers differ mainly in
    // duration, so a long drift is not automatically the best choice.
    f32 miniTurboDuration = 0.7f;
    f32 superMiniTurboDuration = 1.1f;
    f32 ultraMiniTurboDuration = 1.6f;
    f32 miniTurboStrength = 3.0f;         // instant (m/s) kick on release
    f32 superMiniTurboStrength = 4.2f;
    f32 ultraMiniTurboStrength = 5.5f;
    f32 driftRecoveryDuration = 0.35f;    // grip blend back to normal
};

struct KartDef {
    std::string id;
    std::string displayName;
    std::string description;
    std::string packId;
    std::string sourcePath;

    KartPhysicsDef physics;

    Vec3 collisionHalfExtents = Vec3(0.8f, 0.5f, 1.25f);
    f32 collisionRadius = 1.1f;
    Vec3 wheelOffsets[4] = {Vec3(-0.72f, 0.28f, 0.75f), Vec3(0.72f, 0.28f, 0.75f),
                            Vec3(-0.78f, 0.32f, -0.72f), Vec3(0.78f, 0.32f, -0.72f)};
    Vec3 characterMount = Vec3(0.0f, 0.52f, 0.05f);
    f32 visualScale = 1.0f;
    Color bodyColor = Color(0.85f, 0.25f, 0.2f);
    Color accentColor = Color(0.2f, 0.2f, 0.22f);

    // Reserved for the future Blender/asset pipeline.
    std::string modelPath;
};

// A boost pad painted on the racing surface. Arc is measured along the
// centerline; lateral is offset from it.
struct BoostPadDef {
    f32 arc = 0.0f;
    f32 at = -1.0f;   // optional 0..1 fraction of the lap; resolved by Track
    f32 lateral = 0.0f;
    f32 halfLength = 4.0f;
    f32 halfWidth = 2.5f;
};

// A patch of a different material inside a lap (dirt, ice, ...). Zones are
// resolved before the default road/curb/grass split, so a track can carve a
// low-grip section out of the asphalt.
struct SurfaceZoneDef {
    f32 arcStart = 0.0f;
    f32 arcEnd = 0.0f;
    f32 atStart = -1.0f;   // optional 0..1 lap fractions; resolved by Track
    f32 atEnd = -1.0f;
    f32 lateralMin = -100.0f;
    f32 lateralMax = 100.0f;
    SurfaceType surface = SurfaceType::Dirt;
};

struct TrackDef {
    std::string id;
    std::string displayName;
    std::string packId;
    std::string sourcePath;

    f32 width = 14.0f;
    int laps = 3;
    int checkpoints = 16;
    f32 wallInset = 1.7f;

    std::vector<Vec3> points;
    std::vector<BoostPadDef> boostPads;
    std::vector<SurfaceZoneDef> surfaceZones;
    int scenerySeed = 7;

    Color roadColor = Color(0.30f, 0.31f, 0.35f);
    Color curbColorA = Color(0.92f, 0.92f, 0.94f);
    Color curbColorB = Color(0.82f, 0.20f, 0.18f);
    Color wallColor = Color(0.95f, 0.72f, 0.22f);
    Color grassColor = Color(0.30f, 0.62f, 0.30f);
    Color dirtColor = Color(0.45f, 0.33f, 0.20f);
    Color iceColor = Color(0.58f, 0.79f, 0.93f);
    Color boostColorA = Color(0.20f, 0.55f, 1.00f);
    Color boostColorB = Color(0.95f, 0.90f, 0.25f);

    // Reserved for the future Blender exporter / lightmap baker.
    std::string geometryPath;
    std::string collisionPath;
    std::string lightmapPath;
    std::string musicPath;
};

enum class ItemBehaviour {
    Projectile,
    Boost,
    Shield,
};

struct ItemDef {
    std::string id;
    std::string displayName;
    std::string packId;
    std::string sourcePath;
    std::string iconPath;
    std::string modelPath;
    ItemBehaviour behaviour = ItemBehaviour::Boost;
    f32 duration = 1.5f;
    f32 speed = 30.0f;
    int count = 1;
};

struct PackDef {
    std::string id;
    std::string name;
    std::string version;
    std::string gameVersion;
    std::vector<std::string> dependencies;
    std::string rootPath;
};

const char* itemBehaviourName(ItemBehaviour behaviour);

} // namespace ok
