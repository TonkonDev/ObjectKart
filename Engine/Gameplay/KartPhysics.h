#pragma once

#include "Content/ContentTypes.h"
#include "Math/Math.h"

namespace ok {

struct KartInput {
    f32 steering = 0.0f;   // -1..1
    f32 throttle = 0.0f;   // 0..1
    f32 brake = 0.0f;      // 0..1
    bool drift = false;
    bool driftPressed = false;  // edge-triggered: starts the drift hop
    bool useItem = false;
    bool useItemHeld = false;  // level-triggered: true if the button is still held
    bool useItemBackwards = false;  // launch projectile backwards when held >= 1s
};

// Per-material handling modifiers. Values are deliberately small and readable
// so the feel of a surface is obvious without a spreadsheet.
struct SurfaceParams {
    f32 gripScale = 1.0f;
    f32 speedScale = 1.0f;
    f32 dragScale = 1.0f;
    f32 accelScale = 1.0f;
};

const SurfaceParams& surfaceParams(SurfaceType surface);
const char* surfaceName(SurfaceType surface);
bool surfaceFromName(const std::string& name, SurfaceType& out);

struct KartBody {
    Vec3 position;
    f32 yaw = 0.0f;
    Vec3 velocity;
    f32 forwardSpeed = 0.0f;
    f32 lateralSpeed = 0.0f;
    f32 acceleration = 0.0f;

    f32 driftCharge = 0.0f;
    f32 driftAngle = 0.0f;      // slip angle in radians (+ slides right of nose)
    int driftDirection = 0;     // -1 left, +1 right; locked when the drift starts
    int driftTier = 0;          // 0..3 while drifting, kept on the boost for HUD
    bool driftArmed = true;     // re-armed by releasing the drift button
    f32 driftRecoveryTimer = 0.0f; // exit blend back to normal grip
    int boostTier = 0;          // 0..3 strength of the active boost
    f32 boostTimer = 0.0f;

    f32 steerSmooth = 0.0f;     // smoothed steering input (debug/HUD)
    f32 reverseHold = 0.0f;     // how long brake has been held at standstill
    f32 airTime = 0.0f;

    // Short buffer for drift presses so a press that lands a few frames before
    // the kart is ready (or just after a hop) is not lost. MK8DX-style input
    // buffering for the drift button.
    f32 driftPressBuffer = 0.0f;

    f32 verticalVelocity = 0.0f;
    f32 landingSquash = 0.0f;   // visual only, spikes on touchdown
    bool drifting = false;
    bool boosting = false;
    bool airborne = false;
    SurfaceType surface = SurfaceType::Road;

    // Hit reactions (spin-out / stun / invulnerability). All timers are in
    // seconds and counted down by KartController::step; while > 0 they reduce
    // control and apply a visual spin. Invulnerability absorbs further hits.
    f32 spinTimer = 0.0f;
    f32 stunTimer = 0.0f;
    f32 invulnTimer = 0.0f;
    int spinDir = 0;

    // One-frame events consumed by Race (never read by physics decisions).
    bool eventBoost = false;
    bool eventLanding = false;
    f32 landingImpact = 0.0f;

    // Visual-only state derived from physics, never fed back into simulation.
    f32 wheelSpin = 0.0f;
    f32 steerVisual = 0.0f;
    f32 bodyLean = 0.0f;
    f32 bodyPitch = 0.0f;
};

struct TrackQuery;

// Arcade kart model: forward/lateral velocity split, speed-dependent steering,
// grip-limited sliding, a directional drift with charge tiers and mini-turbo.
// Fixed timestep only; all rates are per-second so 60 and 120 Hz agree.
class KartController {
public:
    void reset(const Vec3& position, f32 yaw);

    void step(const KartInput& input, const KartPhysicsDef& def, SurfaceType surface, f32 dt);

    // Pushes the kart back inside the barriers and damps the outward velocity.
    // bodyRadius keeps the kart body and wheels from sinking into the walls.
    // Returns true when a wall was hit this step.
    bool resolveBarriers(const TrackQuery& query, f32 halfWidthLimit, f32 bodyRadius = 0.0f);

    // Immediately grants a boost (used by items and boost pads).
    void applyBoost(const KartPhysicsDef& def, int tier);

    KartBody& body() { return body_; }
    const KartBody& body() const { return body_; }
    const KartBody& previousBody() const { return prevBody_; }

    f32 speedKmh() const;
    f32 forwardSpeed() const { return body_.forwardSpeed; }

private:
    KartBody body_;
    KartBody prevBody_;
};

} // namespace ok
