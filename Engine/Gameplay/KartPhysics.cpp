#include "Gameplay/KartPhysics.h"

#include "Gameplay/Track.h"

#include <cmath>

namespace ok {

namespace {
constexpr f32 kWheelRadius = 0.30f;

int tierForCharge(const KartPhysicsDef& def, f32 charge)
{
    if (charge >= def.ultraMiniTurboThreshold) return 3;
    if (charge >= def.superMiniTurboThreshold) return 2;
    if (charge >= def.miniTurboThreshold) return 1;
    return 0;
}

f32 boostDurationFor(const KartPhysicsDef& def, int tier)
{
    return tier <= 1 ? def.miniTurboDuration
                     : (tier == 2 ? def.superMiniTurboDuration : def.ultraMiniTurboDuration);
}

f32 boostStrengthFor(const KartPhysicsDef& def, int tier)
{
    return tier <= 1 ? def.miniTurboStrength
                     : (tier == 2 ? def.superMiniTurboStrength : def.ultraMiniTurboStrength);
}

} // namespace

const SurfaceParams& surfaceParams(SurfaceType surface)
{
    // Road is the baseline. Off-road surfaces trade speed for slip, ice keeps
    // speed but removes grip, boost pads behave like road (the boost itself is
    // applied by the race layer).
    static const SurfaceParams road = {1.00f, 1.00f, 1.00f, 1.00f};
    static const SurfaceParams curb = {0.94f, 0.97f, 1.10f, 1.00f};
    static const SurfaceParams grass = {0.60f, 0.60f, 2.60f, 0.72f};
    static const SurfaceParams dirt = {0.74f, 0.80f, 1.90f, 0.86f};
    static const SurfaceParams ice = {0.42f, 1.02f, 0.70f, 0.55f};
    static const SurfaceParams boostPad = {1.00f, 1.00f, 0.90f, 1.00f};

    switch (surface) {
    case SurfaceType::Road: return road;
    case SurfaceType::Curb: return curb;
    case SurfaceType::Grass: return grass;
    case SurfaceType::Dirt: return dirt;
    case SurfaceType::Ice: return ice;
    case SurfaceType::BoostPad: return boostPad;
    }
    return road;
}

const char* surfaceName(SurfaceType surface)
{
    switch (surface) {
    case SurfaceType::Road: return "road";
    case SurfaceType::Curb: return "curb";
    case SurfaceType::Grass: return "grass";
    case SurfaceType::Dirt: return "dirt";
    case SurfaceType::Ice: return "ice";
    case SurfaceType::BoostPad: return "boost";
    }
    return "unknown";
}

bool surfaceFromName(const std::string& name, SurfaceType& out)
{
    if (name == "road" || name == "asphalt") out = SurfaceType::Road;
    else if (name == "curb" || name == "kerb") out = SurfaceType::Curb;
    else if (name == "grass" || name == "mud" || name == "sand") out = SurfaceType::Grass;
    else if (name == "dirt") out = SurfaceType::Dirt;
    else if (name == "ice") out = SurfaceType::Ice;
    else if (name == "boost" || name == "boost_pad" || name == "boostpad") out = SurfaceType::BoostPad;
    else return false;
    return true;
}

void KartController::reset(const Vec3& position, f32 yaw)
{
    body_ = KartBody();
    body_.position = position;
    body_.yaw = wrapPi(yaw);
    body_.surface = SurfaceType::Road;
    prevBody_ = body_;
}

void KartController::applyBoost(const KartPhysicsDef& def, int tier)
{
    tier = tier < 1 ? 1 : (tier > 3 ? 3 : tier);
    if (body_.boostTimer <= 0.0f || tier > body_.boostTier) body_.boostTier = tier;
    body_.boostTimer = maxf(body_.boostTimer, boostDurationFor(def, tier));
    const Vec3 forward(std::sin(body_.yaw), 0.0f, std::cos(body_.yaw));
    const f32 kick = boostStrengthFor(def, tier);
    body_.velocity += forward * kick;
    body_.forwardSpeed += kick;
    body_.eventBoost = true;
}

void KartController::step(const KartInput& input, const KartPhysicsDef& def, SurfaceType surface,
                          f32 dt)
{
    if (dt <= 0.0f) return;
    // Keep the pre-step state so the renderer can interpolate between sim
    // steps instead of snapping on every fixed 60 Hz tick (visible jitter).
    prevBody_ = body_;
    body_.surface = surface;
    const SurfaceParams& sp = surfaceParams(surface);

    // Count down hit-reaction timers. While spinning, the kart auto-rotates
    // and ignores (most) driver input; while stunned it keeps rolling but
    // cannot accelerate/steer; invulnerability simply absorbs further hits.
    if (body_.spinTimer > 0.0f) body_.spinTimer = maxf(0.0f, body_.spinTimer - dt);
    if (body_.stunTimer > 0.0f) body_.stunTimer = maxf(0.0f, body_.stunTimer - dt);
    if (body_.invulnTimer > 0.0f) body_.invulnTimer = maxf(0.0f, body_.invulnTimer - dt);
    if (body_.spinTimer <= 0.0f) body_.spinDir = 0;
    if (body_.driftRecoveryTimer > 0.0f) {
        body_.driftRecoveryTimer = maxf(0.0f, body_.driftRecoveryTimer - dt);
    }

    const Vec3 forward(std::sin(body_.yaw), 0.0f, std::cos(body_.yaw));
    const Vec3 right(std::cos(body_.yaw), 0.0f, -std::sin(body_.yaw));
    f32 fSpeed = dot(body_.velocity, forward);
    f32 lSpeed = dot(body_.velocity, right);

    f32 steering = clampf(input.steering, -1.0f, 1.0f);
    f32 throttle = clampf(input.throttle, 0.0f, 1.0f);
    f32 brake = clampf(input.brake, 0.0f, 1.0f);
    // Hit reactions override driver input.
    if (body_.spinTimer > 0.0f) {
        steering = 0.0f;
        throttle = 0.0f;
        brake = 0.0f;
    } else if (body_.stunTimer > 0.0f) {
        throttle *= 0.35f;
        steering *= 0.5f;
    }

    const f32 maxSpeed = maxf(1.0f, def.maxSpeed);
    const bool grounded = body_.position.y <= 0.0001f && body_.verticalVelocity <= 0.0f;
    const f32 absSpeed = std::fabs(fSpeed);

    body_.eventBoost = false;
    body_.eventLanding = false;

    // ---- boost timer -----------------------------------------------------
    if (body_.boostTimer > 0.0f) {
        body_.boostTimer = maxf(0.0f, body_.boostTimer - dt);
        if (body_.boostTimer <= 0.0f) body_.boostTier = 0;
    }
    const f32 boostMul = body_.boostTimer > 0.0f ? def.boostFactor : 1.0f;

    auto grantBoost = [&](int tier) {
        tier = tier < 1 ? 1 : (tier > 3 ? 3 : tier);
        if (body_.boostTimer <= 0.0f || tier > body_.boostTier) body_.boostTier = tier;
        body_.boostTimer = maxf(body_.boostTimer, boostDurationFor(def, tier));
        // Instant kick so the boost is felt on the same frame it is released.
        fSpeed += boostStrengthFor(def, tier);
        body_.eventBoost = true;
    };

    // ---- drift entry / direction lock ------------------------------------
    // The direction is taken from the steering input at entry. Entry only needs
    // the button to be held with some steering once the kart is fast enough, so
    // press order and a slow build-up no longer make the drift fail. Releasing
    // the button re-arms it; a drift cancelled by counter-steering does not
    // restart until then.
    const f32 steerMag = std::fabs(steering);
    const bool driftSpeedOk = absSpeed > def.driftEntrySpeed && surface != SurfaceType::Grass;
    bool startedDrift = false;
    auto beginDrift = [&](int dir) {
        body_.drifting = true;
        body_.driftDirection = dir;
        body_.driftCharge = 0.0f;
        body_.driftTier = 0;
        body_.driftAngle = 0.0f;
        body_.driftRecoveryTimer = 0.0f;
        body_.driftArmed = false;
        startedDrift = true;
    };
    // Buffer drift presses briefly so a press that lands during a hop or a
    // frame before the kart is ready is not dropped (MK8DX-style buffering).
    if (input.driftPressed) body_.driftPressBuffer = 0.12f;
    body_.driftPressBuffer = maxf(0.0f, body_.driftPressBuffer - dt);
    if (!input.drift) body_.driftArmed = true;
    const bool wantsDrift = input.drift || body_.driftPressBuffer > 0.0f;
    if (!body_.drifting && wantsDrift && body_.driftArmed && !body_.airborne && driftSpeedOk &&
        steerMag > def.driftEntrySteer) {
        beginDrift(steering > 0.0f ? 1 : -1);
        body_.driftPressBuffer = 0.0f;
    }

    // ---- vertical (drift hop, jumps, landing) ----------------------------
    if (startedDrift && grounded) {
        body_.verticalVelocity = def.driftHopStrength;
        body_.position.y = 0.01f;
        body_.airborne = true;
        body_.airTime = 0.0f;
    }
    if (body_.airborne) {
        body_.airTime += dt;
        body_.verticalVelocity -= def.airGravity * dt;
        body_.position.y += body_.verticalVelocity * dt;
        if (body_.position.y <= 0.0f) {
            const f32 impact = -body_.verticalVelocity;
            body_.position.y = 0.0f;
            body_.verticalVelocity = 0.0f;
            body_.airborne = false;
            body_.landingSquash = clampf(impact / 7.0f, 0.25f, 1.0f);
            body_.landingImpact = impact;
            body_.eventLanding = true;
            body_.airTime = 0.0f;
        }
    } else {
        body_.landingSquash = maxf(0.0f, body_.landingSquash - dt * 5.0f);
    }

    // ---- drift state -----------------------------------------------------
    if (body_.drifting) {
        // Reversing the steering no longer drops the drift: Mario Kart keeps
        // the slide alive and only straightens it, so a quick opposite flick
        // to hold a line does not cost the charge. Only releasing the button
        // (or falling out of the drift speed window) ends it.
        const bool tooSlow = absSpeed < 2.5f || surface == SurfaceType::Grass;
        const bool released = !input.drift;
        if (released || tooSlow) {
            const int tier = body_.driftTier;
            if (released && !tooSlow && tier > 0) grantBoost(tier);
            body_.drifting = false;
            body_.driftDirection = 0;
            body_.driftTier = 0;
            body_.driftCharge = 0.0f;
            body_.driftAngle = 0.0f;
            body_.driftRecoveryTimer = def.driftRecoveryDuration;
        }
    }
    if (body_.drifting) {
        // Charge rewards a sustained, fast drift. Steering into the turn adds a
        // modest commitment bonus; a soft input still charges, only slower.
        const f32 along = clampf(body_.steerSmooth * static_cast<f32>(body_.driftDirection),
                                 -1.0f, 1.0f);
        const f32 pace = clampf(absSpeed / maxf(6.0f, maxSpeed * 0.45f), 0.0f, 1.0f);
        const f32 commitment =
            0.65f + def.driftSteeringChargeMultiplier * clampf(along, 0.0f, 1.0f);
        const f32 quality = body_.airborne ? 0.0f : pace * commitment;
        // Charge keeps filling after the top tier so the HUD bar can reach
        // full; the tier itself is already capped at 3.
        body_.driftCharge =
            minf(body_.driftCharge + dt * def.driftChargeRate * quality, def.driftChargeMax);
        body_.driftTier = tierForCharge(def, body_.driftCharge);
    }

    // ---- steering input shaping -----------------------------------------
    // Digital keys become an analog ramp, so keyboard steering does not snap
    // the kart sideways; releasing recentres faster than turning in.
    const f32 response =
        def.steerResponse * (std::fabs(steering) < std::fabs(body_.steerSmooth) ? 1.8f : 1.0f);
    body_.steerSmooth += clampf(steering - body_.steerSmooth, -response * dt, response * dt);
    body_.steerSmooth = clampf(body_.steerSmooth, -1.0f, 1.0f);

    // ---- yaw -------------------------------------------------------------
    const f32 lowSpeedFactor = clampf(absSpeed / 3.0f, 0.0f, 1.0f);
    f32 yawDelta = 0.0f;
    if (body_.drifting) {
        // Steering into the drift tightens the line; easing off widens it.
        // Authority never reverses, so the drift direction stays locked.
        // Full steering-into-the-corner gives a tighter line than normal
        // driving; easing off opens the arc. The spread is deliberately modest
        // so the nose does not whip toward the inside wall.
        const f32 along = clampf(body_.steerSmooth * static_cast<f32>(body_.driftDirection),
                                 -1.0f, 1.0f);
        // Counter-steering bleeds the turn rate toward zero instead of
        // reversing it: the kart straightens its line for as long as the slide
        // angle is large, then resumes turning once the slide is gone. It is
        // never enough to flip the direction of the drift.
        const f32 slipRatio =
            clampf(std::fabs(body_.driftAngle) / maxf(0.02f, def.driftMaxAngle), 0.0f, 1.0f);
        const f32 counter = clampf(-along, 0.0f, 1.0f) * slipRatio;
        // Counter-steering used to bleed the turn rate all the way to zero,
        // which made a resisting drift run dead straight. It now keeps a small
        // amount of the arc so the line still curves while resisting.
        const f32 authority =
            clampf(0.30f + 0.45f * along - 0.38f * counter, 0.18f, 0.75f);
        yawDelta = static_cast<f32>(body_.driftDirection) * def.driftSteerRate *
                   def.driftSteeringSensitivity * authority * lowSpeedFactor * dt;
        if (body_.airborne) yawDelta *= def.airControl;
    } else {
        const f32 speedAuthority =
            1.0f - def.highSpeedSteer * clampf(absSpeed / maxSpeed, 0.0f, 1.0f);
        yawDelta = body_.steerSmooth * def.steerRate * lowSpeedFactor * speedAuthority * dt;
        if (body_.airborne) yawDelta *= def.airControl;
    }
    if (body_.spinTimer > 0.0f) {
        yawDelta = static_cast<f32>(body_.spinDir == 0 ? 1 : body_.spinDir) * 6.0f * dt;
    }
    body_.yaw = wrapPi(body_.yaw + yawDelta);

    // After a drift the nose is still angled into the corner. Blend it back onto
    // the travel direction so the exit does not aim the kart at the wall.
    if (!body_.drifting && body_.driftRecoveryTimer > 0.0f) {
        const f32 travelSpeed2 = body_.velocity.x * body_.velocity.x +
                                 body_.velocity.z * body_.velocity.z;
        if (travelSpeed2 > 4.0f) {
            const f32 travelYaw = std::atan2(body_.velocity.x, body_.velocity.z);
            const f32 k = clampf(def.driftAngleRecovery * dt, 0.0f, 1.0f);
            body_.yaw = wrapPi(body_.yaw + wrapPi(travelYaw - body_.yaw) * k);
        }
    }

    // ---- longitudinal forces --------------------------------------------
    if (brake > 0.01f) {
        if (fSpeed > 0.5f) {
            fSpeed = maxf(0.0f, fSpeed - def.braking * brake * dt);
            body_.reverseHold = 0.0f;
        } else {
            body_.reverseHold += dt;
            if (body_.reverseHold >= def.reverseDelay || fSpeed < -0.2f) {
                fSpeed = maxf(fSpeed - def.reverseAccel * brake * dt, -def.reverseSpeed);
            } else {
                fSpeed = maxf(fSpeed, 0.0f);
            }
        }
    } else {
        body_.reverseHold = 0.0f;
    }

    if (throttle > 0.01f) {
        if (fSpeed < -0.1f) {
            // Throttle first cancels reverse, then drives forward.
            fSpeed = minf(0.0f, fSpeed + def.braking * throttle * dt);
        } else {
            const f32 ratio = clampf(fSpeed / maxSpeed, 0.0f, 1.5f);
            f32 torque =
                def.acceleration * throttle * sp.accelScale * (1.0f - def.accelFalloff * ratio);
            const f32 launch = clampf(1.0f - absSpeed / (0.45f * maxSpeed), 0.0f, 1.0f);
            torque *= 1.0f + (def.launchAssist - 1.0f) * launch;
            fSpeed += torque * dt;
        }
    } else if (brake <= 0.01f) {
        const f32 decel = def.coastDecel * dt;
        fSpeed -= signf(fSpeed) * minf(std::fabs(fSpeed), decel);
    }

    fSpeed -= fSpeed * def.drag * sp.dragScale * 0.35f * dt;

    // Soft speed ceiling: exceeding it is bled off instead of clamped, so the
    // kart settles into top speed rather than hitting an invisible wall.
    const f32 surfaceCap = surface == SurfaceType::Grass ? def.offroadSpeedFactor : sp.speedScale;
    const f32 cap = maxSpeed * surfaceCap * boostMul;
    if (fSpeed > cap) {
        fSpeed -= (fSpeed - cap) * (1.0f - std::exp(-4.5f * dt));
    }
    fSpeed = maxf(fSpeed, -def.reverseSpeed);

    // ---- slide + grip ----------------------------------------------------
    // The kart's velocity is kept in world space, so rotating the body creates
    // a real slip angle. Tyre grip then pulls the velocity back toward the nose.
    const Vec3 worldVelocity = forward * fSpeed + right * lSpeed;
    const Vec3 newForward(std::sin(body_.yaw), 0.0f, std::cos(body_.yaw));
    const Vec3 newRight(std::cos(body_.yaw), 0.0f, -std::sin(body_.yaw));
    f32 fwd = dot(worldVelocity, newForward);
    f32 lat = dot(worldVelocity, newRight);

    // Low lateral grip while drifting lets the velocity point wider than the
    // nose. The body angle still comes from steering, so the player controls
    // the turn radius instead of riding a rail.
    const f32 driftGripBase = def.grip * def.driftGripMultiplier;
    f32 grip;
    if (body_.drifting) {
        const f32 along = clampf(body_.steerSmooth * static_cast<f32>(body_.driftDirection),
                                 -1.0f, 1.0f);
        // Counter-steering adds grip, which pulls the velocity back onto the
        // nose so the drift straightens out instead of snapping off; steering
        // into the drift keeps the lower grip so the kart keeps sliding.
        grip = (driftGripBase +
                def.driftLateralFriction *
                    (1.0f - 0.6f * clampf(along, 0.0f, 1.0f) +
                     0.55f * clampf(-along, 0.0f, 1.0f))) *
               sp.gripScale;
    } else if (body_.driftRecoveryTimer > 0.0f) {
        // Blend the grip back over DriftRecoveryDuration so the exit never
        // snaps the velocity direction.
        const f32 duration = maxf(0.01f, def.driftRecoveryDuration);
        const f32 blend = 1.0f - clampf(body_.driftRecoveryTimer / duration, 0.0f, 1.0f);
        grip = lerpf(driftGripBase, def.grip, blend) * sp.gripScale;
    } else {
        grip = def.grip * sp.gripScale;
    }
    if (body_.airborne) grip *= 0.10f;

    const f32 speedBeforeGrip = std::sqrt(fwd * fwd + lat * lat);
    lat *= std::exp(-grip * dt);

    // Hard cap on the slip angle: prevents a spin-out from steering alone.
    // Speed removed by the cap is fed back into forward motion so a long
    // drift keeps its momentum instead of scrubbing to a crawl.
    if ((body_.drifting || body_.driftRecoveryTimer > 0.0f) && !body_.airborne) {
        const f32 maxLat = std::tan(def.driftMaxAngle) * maxf(2.0f, std::fabs(fwd));
        const f32 beforeClamp = lat;
        lat = clampf(lat, -maxLat, maxLat);
        const f32 removed = std::fabs(beforeClamp) - std::fabs(lat);
        if (removed > 0.0f) fwd += removed * def.driftMomentumKeep;
    }

    if ((body_.drifting || body_.driftRecoveryTimer > 0.0f) && !body_.airborne &&
        throttle > 0.01f) {
        // Arcade concession: a driven drift keeps most of its momentum. Without
        // this the tyre scrub (grip absorbing the whole slip angle) slows a
        // full-lock drift from top speed to walking pace in two seconds.
        const f32 speedAfterGrip = std::sqrt(fwd * fwd + lat * lat);
        fwd += maxf(0.0f, speedBeforeGrip - speedAfterGrip) * def.driftMomentumKeep;
    }

    // A very large slide scrubs speed, so drifting costs something unless the
    // exit boost is earned.
    if (body_.drifting && !body_.airborne) {
        const f32 slip = std::fabs(lat) / maxf(1.0f, std::fabs(fwd));
        if (slip > 0.60f) fwd *= 1.0f - dt * 0.5f * (slip - 0.60f);
    }

    body_.velocity = newForward * fwd + newRight * lat;
    body_.position += body_.velocity * dt;
    if (body_.position.y < 0.0f) body_.position.y = 0.0f;

    body_.acceleration = (fwd - body_.forwardSpeed) / dt;
    body_.forwardSpeed = fwd;
    body_.lateralSpeed = lat;
    body_.driftAngle = std::atan2(lat, maxf(2.0f, std::fabs(fwd)));
    body_.boosting = body_.boostTimer > 0.0f;
    if (!body_.drifting) body_.driftAngle = 0.0f;

    // ---- derived visual state -------------------------------------------
    // Half-rate spin: full physical speed strobes at 60 Hz with 12-segment wheels.
    body_.wheelSpin += (fwd * dt) / kWheelRadius * 0.5f;
    if (body_.wheelSpin > TAU) body_.wheelSpin -= TAU;
    if (body_.wheelSpin < -TAU) body_.wheelSpin += TAU;
    body_.steerVisual = lerpf(body_.steerVisual, steering, clampf(dt * 12.0f, 0.0f, 1.0f));

    const f32 slipRatio = clampf(std::fabs(body_.driftAngle) / 0.35f, 0.0f, 1.0f);
    const f32 targetLean =
        body_.drifting ? -static_cast<f32>(body_.driftDirection) * (0.10f + 0.06f * slipRatio)
                       : -body_.steerSmooth * 0.05f;
    body_.bodyLean = lerpf(body_.bodyLean, targetLean, clampf(dt * 8.0f, 0.0f, 1.0f));

    const f32 accelPitch = clampf(-body_.acceleration * 0.006f, -0.045f, 0.045f);
    const f32 targetPitch =
        body_.airborne ? clampf(-body_.verticalVelocity * 0.035f, -0.16f, 0.16f) : accelPitch;
    body_.bodyPitch = lerpf(body_.bodyPitch, targetPitch, clampf(dt * 10.0f, 0.0f, 1.0f));
}

bool KartController::resolveBarriers(const TrackQuery& query, f32 halfWidthLimit, f32 bodyRadius)
{
    const f32 limit = maxf(0.3f, halfWidthLimit - bodyRadius);
    if (std::fabs(query.lateral) <= limit) return false;

    const f32 clamped = clampf(query.lateral, -limit, limit);
    body_.position = query.nearest + query.right * clamped;
    body_.position.y = 0.0f;

    const f32 lateralVelocity = dot(body_.velocity, query.right);
    // Remove most of the outward velocity, with a small bounce back.
    body_.velocity -= query.right * lateralVelocity * 1.35f;
    body_.velocity *= 0.88f;

    // Nudge the kart parallel to the wall so it does not stick.
    const f32 wallYaw = std::atan2(query.forward.x, query.forward.z);
    body_.yaw = lerpAngle(body_.yaw, wallYaw, 0.08f);
    body_.forwardSpeed *= 0.88f;

    // A wall hit cancels a drift: keeping the charge would reward wall riding.
    if (body_.drifting) {
        body_.drifting = false;
        body_.driftCharge = 0.0f;
        body_.driftTier = 0;
        body_.driftDirection = 0;
        body_.driftAngle = 0.0f;
        body_.driftRecoveryTimer = 0.0f;
    }
    return true;
}

f32 KartController::speedKmh() const
{
    return std::fabs(body_.forwardSpeed) * 3.6f;
}

} // namespace ok
