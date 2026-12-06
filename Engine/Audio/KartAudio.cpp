#include "Audio/KartAudio.h"

#include "Gameplay/Race.h"

#include <cmath>

namespace ok {

namespace {

constexpr int kCandidatePool = 16; // 8 racers today; headroom costs nothing

const char* gearLoopId(int gear)
{
    switch (gear) {
    case 0: return "engine_gear0";
    case 1: return "engine_gear1";
    case 2: return "engine_gear2";
    case 3: return "engine_gear3";
    case 4: return "engine_gear4";
    case 5: return "engine_gear5";
    default: return "engine_gear6";
    }
}

const char* shiftId(int gear)
{
    switch (gear) {
    case 1: return "gearshift_1";
    case 2: return "gearshift_2";
    case 3: return "gearshift_3";
    case 4: return "gearshift_4";
    default: return "gearshift_5";
    }
}

int clampGear(int gear) { return gear < 0 ? 0 : (gear > 6 ? 6 : gear); }

f32 slipFromDrive(const DriveState& drive, f32 brake)
{
    if (drive.airborne) return 0.0f;

    f32 slip = 0.0f;
    if (drive.drifting) {
        const f32 angle = clampf(std::fabs(drive.driftAngle) / 0.45f, 0.0f, 1.0f);
        slip = maxf(slip, 0.40f + 0.60f * angle);
    }
    if (drive.spinTimer > 0.0f) slip = 1.0f;
    if (brake > 0.25f) slip = maxf(slip, 0.30f + 0.45f * clampf(brake, 0.0f, 1.0f));
    // Off-road surfaces rub rather than squeal.
    if (drive.surface != SurfaceType::Road) slip *= 0.45f;
    return clampf(slip, 0.0f, 1.0f);
}

} // namespace

f32 tyreSlipAmount(const KartBody& body, f32 brake)
{
    DriveState drive;
    drive.forwardSpeed = body.forwardSpeed;
    drive.driftAngle = body.driftAngle;
    drive.driftTier = body.driftTier;
    drive.drifting = body.drifting;
    drive.airborne = body.airborne;
    drive.surface = body.surface;
    drive.spinTimer = body.spinTimer;
    return slipFromDrive(drive, brake);
}

void KartAudio::init(AudioSink* sink, const KartAudioTuning& tuning)
{
    sink_ = sink;
    tuning_ = tuning;
    // Defaults match the saved settings a fresh install starts with.
    mix_.applyUserVolumes(0.90f, 0.70f, 0.80f, 0.85f);
    reset();
}

void KartAudio::setMix(const AudioMixSettings& mix)
{
    mix_ = mix;
    appliedBuses_ = false; // force a resend after a settings change
    applyBusVolumes();
}

void KartAudio::reset()
{
    rpm_ = 0.0f;
    throttleSmooth_ = 0.0f;
    wobblePhase_ = 0.0f;
    tyreVolume_ = 0.0f;
    windVolume_ = 0.0f;
    engineVolume_ = 0.0f;
    enginePitch_ = 1.0f;
    engineGear_ = -1;
    shiftCooldown_ = 0.0f;
    chargeCueCooldown_ = 0.0f;
    driftStartCooldown_ = 0.0f;
    wallCooldown_ = 0.0f;
    bumpCooldown_ = 0.0f;
    duck_ = 1.0f;
    duckHoldTimer_ = 0.0f;
    for (OpponentVoice& voice : opponents_) voice = OpponentVoice();
    debug_ = DebugState();
    appliedBuses_ = false;

    if (!sink_) return;
    for (int slot = 0; slot <= kPlayerWindSlot; ++slot) {
        sink_->setLoopVoice(slot, "", 0.0f, 1.0f, 0.0f);
    }
    applyBusVolumes();
}

void KartAudio::applyBusVolumes()
{
    if (!sink_) return;
    // Only push a bus when it actually moves: sending nine gains every frame
    // would take the backend's audio lock nine times per frame for nothing.
    for (int i = 0; i < kAudioBusCount; ++i) {
        const AudioBus bus = static_cast<AudioBus>(i);
        f32 gain = mix_.bus[i];
        if (bus == AudioBus::Opponents || bus == AudioBus::Ambience) gain *= duck_;
        if (appliedBuses_ && gain == appliedBus_[i]) continue;
        sink_->setBusVolume(bus, gain);
        appliedBus_[i] = gain;
    }
    appliedBuses_ = true;
}

f32 KartAudio::randomSigned()
{
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return (static_cast<f32>(rngState_ & 0xFFFFu) / 32768.0f) - 1.0f;
}

void KartAudio::update(f32 dt, const Race* race, bool active, f32 throttle, f32 brake)
{
    if (!race || race->racers().empty()) {
        static const std::vector<DriveState> kNoStates;
        updateFromStates(dt, kNoStates, 0, false, false, 0.0f, 0.0f);
        return;
    }

    // Snapshot the racers once: the mix below only needs these numbers, which
    // is also what lets the replay feed it recorded bodies instead.
    driveScratch_.clear();
    driveScratch_.reserve(race->racers().size());
    for (const Racer& racer : race->racers()) {
        const KartBody& body = racer.controller.body();
        DriveState drive;
        drive.position = body.position;
        drive.yaw = body.yaw;
        drive.forwardSpeed = body.forwardSpeed;
        drive.maxSpeed = maxf(8.0f, racer.physics.maxSpeed);
        drive.driftAngle = body.driftAngle;
        drive.driftTier = body.driftTier;
        drive.drifting = body.drifting;
        drive.boosting = body.boosting;
        drive.airborne = body.airborne;
        drive.finished = racer.finished;
        drive.surface = body.surface;
        drive.spinTimer = body.spinTimer;
        driveScratch_.push_back(drive);
    }

    const bool racing = race->state() == RaceState::Racing;
    updateFromStates(dt, driveScratch_, race->playerIndex(), active, racing,
                     racing ? throttle : 0.0f, racing ? brake : 0.0f);
}

void KartAudio::updateFromStates(f32 dt, const std::vector<DriveState>& states, int playerIndex,
                                 bool active, bool racing, f32 throttle, f32 brake)
{
    if (!sink_) return;
    const f32 frameDt = clampf(dt, 0.0f, 0.1f);

    wallCooldown_ = maxf(0.0f, wallCooldown_ - frameDt);
    bumpCooldown_ = maxf(0.0f, bumpCooldown_ - frameDt);
    shiftCooldown_ = maxf(0.0f, shiftCooldown_ - frameDt);
    chargeCueCooldown_ = maxf(0.0f, chargeCueCooldown_ - frameDt);
    driftStartCooldown_ = maxf(0.0f, driftStartCooldown_ - frameDt);

    // Ducking only ever touches competing categories, never the player engine.
    duckHoldTimer_ = maxf(0.0f, duckHoldTimer_ - frameDt);
    const f32 duckTarget = duckHoldTimer_ > 0.0f ? tuning_.duckGain : 1.0f;
    duck_ = smoothTowards(duck_, duckTarget, tuning_.duckRelease, frameDt);
    applyBusVolumes();

    if (!active || playerIndex < 0 || playerIndex >= static_cast<int>(states.size())) {
        for (int slot = 0; slot <= kPlayerWindSlot; ++slot) {
            sink_->setLoopVoice(slot, "", 0.0f, 1.0f, 0.0f);
        }
        for (OpponentVoice& voice : opponents_) voice = OpponentVoice();
        rpm_ = 0.0f;
        engineVolume_ = 0.0f;
        tyreVolume_ = 0.0f;
        windVolume_ = 0.0f;
        engineGear_ = -1;
        debug_ = DebugState();
        debug_.duck = duck_;
        return;
    }

    updatePlayer(frameDt, states, playerIndex, racing ? clampf(throttle, 0.0f, 1.0f) : 0.0f,
                 racing ? clampf(brake, 0.0f, 1.0f) : 0.0f);
    updateOpponents(states, playerIndex, racing);

    debug_.rpm = rpm_;
    debug_.gear = engineGear_;
    debug_.engineVolume = engineVolume_;
    debug_.enginePitch = enginePitch_;
    debug_.tyreVolume = tyreVolume_;
    debug_.duck = duck_;
}

void KartAudio::updatePlayer(f32 dt, const std::vector<DriveState>& drives, int playerIndex,
                             f32 throttle, f32 brake)
{
    if (playerIndex < 0 || playerIndex >= static_cast<int>(drives.size())) return;

    const DriveState& body = drives[static_cast<size_t>(playerIndex)];
    const f32 maxSpeed = maxf(8.0f, body.maxSpeed);
    const f32 speed = std::fabs(body.forwardSpeed);
    const f32 speedRatio = clampf(speed / maxSpeed, 0.0f, 1.0f);

    // ---- Engine speed ------------------------------------------------
    // A simulated rpm, not a raw speed lookup: throttle adds load, releasing
    // it lets the engine fall back with a longer time constant, so the sound
    // follows the kart instead of snapping between states.
    throttleSmooth_ = smoothTowards(
        throttleSmooth_, throttle,
        throttle > throttleSmooth_ ? tuning_.engineAttack : tuning_.engineRelease, dt);

    // Speed dominates the rpm, not throttle: the engine note has to rise and
    // fall with the kart, otherwise it reads as a static loop.
    f32 rpmTarget = 0.08f + 0.86f * speedRatio + 0.08f * throttleSmooth_;
    if (body.boosting) rpmTarget += 0.06f;
    if (body.airborne) rpmTarget += 0.04f;
    rpmTarget = clampf(rpmTarget, 0.0f, 1.0f);
    rpm_ = smoothTowards(rpm_, rpmTarget,
                         rpmTarget > rpm_ ? tuning_.engineAttack : tuning_.engineRelease, dt);

    // ---- Gear and pitch ----------------------------------------------
    constexpr f32 kBand = 1.0f / 6.0f;
    int gear = clampGear(static_cast<int>(rpm_ * 5.999f) + 1);
    if (speedRatio < 0.03f && throttleSmooth_ < 0.05f) gear = 0;

    // Hysteresis on the shift points: a kart sitting exactly on a band edge
    // would otherwise flip loops (and restart them) every frame.
    if (engineGear_ > 0 && gear != engineGear_) {
        // Compare against the *current* gear's edges, not the candidate's: the
        // old check made an upshift almost impossible and left the kart in a
        // single gear for the whole race.
        const f32 currentBottom = kBand * static_cast<f32>(engineGear_);
        const f32 currentTop = currentBottom + kBand;
        if (gear > engineGear_ && rpm_ < currentTop + 0.015f) {
            gear = engineGear_;
        } else if (gear < engineGear_ && rpm_ > currentBottom - 0.015f) {
            gear = engineGear_;
        }
    }

    const f32 within = gear == 0 ? 0.0f : clampf((rpm_ - kBand * gear) / kBand, 0.0f, 1.0f);
    const f32 targetPitch =
        (gear == 0 ? 0.98f : 0.88f + 0.20f * within) +
        tuning_.engineSpeedPitch * speedRatio + (body.boosting ? 0.05f : 0.0f);
    // Pitch glides across a gear change instead of stepping: the loop
    // crossfade covers the timbre, this covers the rate.
    enginePitch_ = smoothTowards(enginePitch_, targetPitch, 0.06f, dt);

    // ---- Level -------------------------------------------------------
    f32 targetVolume =
        tuning_.engineIdleVolume + (tuning_.engineFullVolume - tuning_.engineIdleVolume) * rpm_;
    targetVolume *= lerpf(1.0f, 1.0f + tuning_.engineThrottleGain, throttleSmooth_);
    if (brake > 0.25f) {
        targetVolume *= lerpf(1.0f, tuning_.engineBrakeGain, clampf(brake, 0.0f, 1.0f));
    }

    // A completely steady loop reads as a tape being played back. A slow,
    // tiny level drift keeps it alive without becoming audible modulation.
    wobblePhase_ += dt * 0.9f;
    if (wobblePhase_ > TAU) wobblePhase_ -= TAU;
    targetVolume *= 1.0f + tuning_.engineWobble * std::sin(wobblePhase_);

    engineVolume_ = smoothTowards(
        engineVolume_, clampf(targetVolume, 0.0f, 1.0f),
        engineVolume_ < targetVolume ? tuning_.engineGainAttack : tuning_.engineGainRelease, dt);

    const char* loopId = gear == 0
                             ? (throttleSmooth_ > 0.05f ? "engine_gear0_accel" : "engine_gear0")
                             : gearLoopId(gear);
    sink_->setLoopVoice(kPlayerEngineSlot, loopId, engineVolume_, enginePitch_, 0.0f);

    // Upshift cue only: downshifts are covered by the loop crossfade, and a
    // click every time the player lifts off would be worse than silence.
    if (engineGear_ >= 1 && gear > engineGear_ && shiftCooldown_ <= 0.0f) {
        sink_->playOneShot(shiftId(gear),
                           tuning_.shiftVolume * (0.55f + 0.45f * throttleSmooth_),
                           AudioBus::Engine, 1.0f + 0.03f * randomSigned());
        shiftCooldown_ = tuning_.shiftCooldown;
    }
    engineGear_ = gear;

    // ---- Tyres: drift scrub, brake scrub and spin-outs share one loop --
    const f32 slip = slipFromDrive(body, speedRatio > 0.18f ? brake : 0.0f);
    const f32 speedGate = clampf((speed - 2.0f) / 6.0f, 0.0f, 1.0f);
    // Keep a small amount of tyre noise whenever the kart is moving so the
    // tyres are audible even before a full drift scrub builds up.
    const f32 tyreTarget = (0.18f + 0.82f * slip) * speedGate * tuning_.tyreVolume;
    tyreVolume_ = smoothTowards(tyreVolume_, tyreTarget,
                                tyreTarget > tyreVolume_ ? tuning_.tyreAttack : tuning_.tyreRelease, dt);
    const f32 tyrePitch = 0.80f + 0.12f * slip;
    sink_->setLoopVoice(kPlayerTyreSlot, "tyre_loop", tyreVolume_, tyrePitch, 0.0f);

    // ---- Wind rush ------------------------------------------------------
    // The same "windloop" asset, levelled by speed squared so it stays quiet
    // at cruising pace and only swells near top speed. A boost adds a spike,
    // which is the whoosh; the loop then settles back into the new speed.
    const f32 speedSq = speedRatio * speedRatio;
    f32 windTarget = clampf(speedSq * tuning_.windVolume, 0.0f, 1.0f);
    if (body.boosting) windTarget = minf(1.0f, windTarget + 0.32f);
    if (body.airborne) windTarget *= 0.55f;
    windVolume_ = smoothTowards(windVolume_, windTarget, tuning_.windAttack, dt);
    const f32 windPitch = tuning_.windPitchBase + tuning_.windPitchRange * speedRatio +
                          (body.boosting ? 0.10f : 0.0f);
    sink_->setLoopVoice(kPlayerWindSlot, "windloop", windVolume_, windPitch, 0.0f);
}

void KartAudio::updateOpponents(const std::vector<DriveState>& drives, int playerIndex, bool racing)
{
    const int maxVoices = tuning_.opponentVoices < 0
                              ? 0
                              : (tuning_.opponentVoices > kMaxOpponentVoices
                                     ? kMaxOpponentVoices
                                     : tuning_.opponentVoices);

    struct Candidate {
        int racer = -1;
        f32 gain = 0.0f;
        f32 speedRatio = 0.0f;
        f32 pan = 0.0f;
        f32 identity = 1.0f;
        int band = 0;
    };
    Candidate pool[kCandidatePool];
    int poolCount = 0;

    if (racing && playerIndex >= 0 && playerIndex < static_cast<int>(drives.size())) {
        const DriveState& player = drives[static_cast<size_t>(playerIndex)];
        const Vec3 forward(std::sin(player.yaw), 0.0f, std::cos(player.yaw));
        const Vec3 right(std::cos(player.yaw), 0.0f, -std::sin(player.yaw));
        const f32 maxDistance = maxf(1.0f, tuning_.opponentMaxDistance);

        for (int i = 0; i < static_cast<int>(drives.size()) && poolCount < kCandidatePool; ++i) {
            if (i == playerIndex) continue;
            const DriveState& body = drives[static_cast<size_t>(i)];
            const Vec3 offset = body.position - player.position;
            const f32 distance = length(offset);
            // Distance is checked before anything else: a far kart costs one
            // subtraction and one length, and produces no audio at all.
            if (distance > maxDistance) continue;

            // Smooth falloff with no cliff at the cutoff distance.
            const f32 t = clampf(1.0f - distance / maxDistance, 0.0f, 1.0f);
            const f32 attenuation = t * t * (0.35f + 0.65f * t);
            const Vec3 direction =
                distance > 0.001f ? offset * (1.0f / distance) : Vec3(0.0f, 0.0f, 0.0f);
            const f32 forwardness = dot(direction, forward);
            const f32 behind = lerpf(tuning_.opponentBehindGain, 1.0f, forwardness * 0.5f + 0.5f);

            const f32 speedRatio =
                clampf(std::fabs(body.forwardSpeed) / maxf(8.0f, body.maxSpeed), 0.0f, 1.0f);

            Candidate candidate;
            candidate.racer = i;
            candidate.speedRatio = speedRatio;
            candidate.gain = attenuation * tuning_.opponentVolume * behind;
            candidate.pan = clampf(dot(direction, right) * tuning_.opponentPanSpread, -1.0f, 1.0f);
            // Stable per-racer detune and band spread: eight identical loops
            // in phase would sound like one loud kart, not a field.
            candidate.identity =
                1.0f + tuning_.opponentPitchVariance *
                           (static_cast<f32>((i * 5) % 7) - 3.0f) / 3.0f;
            candidate.band = speedRatio < 0.45f ? 0 : 1;
            if (body.finished) candidate.gain *= 0.6f;
            pool[poolCount++] = candidate;
        }
    }

    // Pick the closest/most relevant voices; everything else is virtualised
    // (silent) until it becomes relevant again.
    Candidate chosen[kMaxOpponentVoices];
    int chosenCount = 0;
    for (int n = 0; n < maxVoices; ++n) {
        int bestIndex = -1;
        for (int i = 0; i < poolCount; ++i) {
            bool taken = false;
            for (int c = 0; c < chosenCount; ++c) {
                if (chosen[c].racer == pool[i].racer) taken = true;
            }
            if (taken) continue;
            if (bestIndex < 0 || pool[i].gain > pool[bestIndex].gain) bestIndex = i;
        }
        if (bestIndex < 0) break;
        chosen[chosenCount++] = pool[bestIndex];
    }

    // Keep a racer on its existing slot while it is still chosen: moving it
    // would restart the loop, which is exactly the chopping we want to avoid.
    for (int slot = 0; slot < kMaxOpponentVoices; ++slot) {
        bool keep = false;
        for (int c = 0; c < chosenCount; ++c) {
            if (chosen[c].racer == opponents_[slot].racer) keep = true;
        }
        if (!keep) opponents_[slot].racer = -1;
    }
    for (int c = 0; c < chosenCount; ++c) {
        bool assigned = false;
        for (int slot = 0; slot < maxVoices; ++slot) {
            if (opponents_[slot].racer == chosen[c].racer) assigned = true;
        }
        if (assigned) continue;
        for (int slot = 0; slot < maxVoices; ++slot) {
            if (opponents_[slot].racer >= 0) continue;
            opponents_[slot].racer = chosen[c].racer;
            opponents_[slot].band = chosen[c].band;
            break;
        }
    }

    // Resolve every slot once, apply the global budget, then send. Re-sending
    // a voice with different parameters in one frame would restart its
    // smoothing and defeat the crossfades.
    const char* ids[kMaxOpponentVoices] = {};
    f32 gains[kMaxOpponentVoices] = {};
    f32 pitches[kMaxOpponentVoices] = {};
    f32 pans[kMaxOpponentVoices] = {};
    f32 total = 0.0f;

    for (int slot = 0; slot < kMaxOpponentVoices; ++slot) {
        if (slot >= maxVoices || opponents_[slot].racer < 0) continue;

        const Candidate* candidate = nullptr;
        for (int c = 0; c < chosenCount; ++c) {
            if (chosen[c].racer == opponents_[slot].racer) candidate = &chosen[c];
        }
        if (!candidate) continue;

        // Two engine bands with hysteresis: enough to follow speed, few enough
        // that a nearby rival does not crossfade its loop constantly.
        int band = candidate->band;
        if (opponents_[slot].band == 1 && candidate->speedRatio < 0.40f) band = 0;
        else if (opponents_[slot].band == 0 && candidate->speedRatio > 0.50f) band = 1;
        opponents_[slot].band = band;

        const f32 within = band == 0
                               ? clampf(candidate->speedRatio / 0.50f, 0.0f, 1.0f)
                               : clampf((candidate->speedRatio - 0.50f) / 0.50f, 0.0f, 1.0f);
        ids[slot] = band == 0 ? "engine_gear2" : "engine_gear5";
        pitches[slot] = (0.92f + 0.16f * within) * candidate->identity;
        gains[slot] = candidate->gain;
        pans[slot] = candidate->pan;
        total += candidate->gain;
    }

    // Global opponent ceiling: several karts close together must not add up to
    // a wall of engine noise that buries the player's own kart. The player is
    // never ducked to make room.
    if (total > tuning_.opponentBudget && total > 0.0001f) {
        const f32 scale = tuning_.opponentBudget / total;
        for (int slot = 0; slot < kMaxOpponentVoices; ++slot) gains[slot] *= scale;
        total = tuning_.opponentBudget;
    }

    for (int slot = 0; slot < kMaxOpponentVoices; ++slot) {
        const bool voiced = ids[slot] != nullptr;
        sink_->setLoopVoice(kFirstOpponentSlot + slot, voiced ? ids[slot] : "", gains[slot],
                            voiced ? pitches[slot] : 1.0f, pans[slot]);
        debug_.opponentVolume[slot] = gains[slot];
        debug_.opponentPan[slot] = pans[slot];
    }

    debug_.opponentCount = chosenCount;
    debug_.opponentTotal = total;
}

void KartAudio::impact(f32 strength)
{
    if (!sink_ || wallCooldown_ > 0.0f) return;
    wallCooldown_ = 0.10f;

    const f32 amount = clampf(strength, 0.0f, 1.0f);
    const f32 volume = clampf(0.30f + 0.45f * amount, 0.0f, 0.85f);
    const f32 pitch = 1.0f + 0.04f * randomSigned();
    sink_->playOneShot(randomSigned() < 0.0f ? "wall_hit" : "wall_hit2", volume,
                       AudioBus::Sfx, pitch);
    duckHoldTimer_ = tuning_.duckHold;
}

void KartAudio::bump(f32 strength)
{
    if (!sink_ || bumpCooldown_ > 0.0f) return;
    bumpCooldown_ = 0.09f;

    const f32 amount = clampf(strength, 0.0f, 1.0f);
    sink_->playOneShot("collision2", clampf(0.18f + 0.30f * amount, 0.0f, 0.55f),
                       AudioBus::Sfx, 1.0f + 0.06f * randomSigned());
}

void KartAudio::chargeStage(int tier)
{
    if (!sink_ || chargeCueCooldown_ > 0.0f || tier <= 0) return;
    chargeCueCooldown_ = 0.05f;

    // Recorded gear-change click, raised a step per charge stage: a mechanical
    // "clack" that reads as the drift charging without a synth blip.
    const int index = tier > 3 ? 3 : tier;
    const char* id = index == 1 ? "gearshift_1"
                     : index == 2 ? "gearshift_2"
                                  : "gearshift_3";
    sink_->playOneShot(id, tuning_.chargeCueVolume, AudioBus::Items,
                       1.0f + 0.10f * static_cast<f32>(tier - 1));
}

void KartAudio::driftStart()
{
    if (!sink_ || driftStartCooldown_ > 0.0f) return;
    driftStartCooldown_ = 0.45f;

    // A short tyre screech at drift entry. The continuous tyre loop already
    // carries the scrub, so this is only the entry accent.
    static const char* const kDriftSounds[] = {
        "Tire_Screech-001", "Tire_Screech-002",
        "Tire_Screech-003", "Tire_Screech-004"};
    const int pick = static_cast<int>(std::fabs(randomSigned()) * 3.999f);
    sink_->playOneShot(kDriftSounds[pick < 0 ? 0 : (pick > 3 ? 3 : pick)],
                       0.45f, AudioBus::Sfx, 0.95f + 0.10f * randomSigned());
}

} // namespace ok
