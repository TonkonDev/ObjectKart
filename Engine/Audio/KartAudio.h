#pragma once

#include "Audio/AudioMix.h"
#include "Audio/AudioSink.h"
#include "Gameplay/KartPhysics.h"

namespace ok {

class Race;

// 0..1 how hard the tyres are scrubbing right now: drift angle, brake force
// and spin-outs all feed the same value, so one loop covers every case.
// Exposed so the mapping can be checked without driving a whole race.
f32 tyreSlipAmount(const KartBody& body, f32 brake);

// Every number the mix is balanced with. The loader normalises loudness, so
// these are relative positions in the mix, not "how hot the file was".
struct KartAudioTuning {
    // ---- Player engine -------------------------------------------------
    f32 engineIdleVolume = 0.52f;
    f32 engineFullVolume = 0.95f;
    f32 engineThrottleGain = 0.18f;   // extra level while on the throttle
    f32 engineBrakeGain = 0.74f;      // engine stays clearly audible braking
    f32 engineAttack = 0.10f;         // s, rpm rise
    f32 engineRelease = 0.24f;        // s, rpm fall (never an instant switch)
    f32 engineGainAttack = 0.07f;     // s, level rise
    f32 engineGainRelease = 0.18f;    // s, level fall
    f32 engineWobble = 0.015f;        // +-1.5% level drift so it is not static
    f32 shiftVolume = 0.26f;
    f32 shiftCooldown = 0.30f;

    // ---- Tyres: one loop covers drift, brake scrub and spin-outs -------
    f32 tyreVolume = 0.75f;
    f32 tyreAttack = 0.05f;
    f32 tyreRelease = 0.13f;
    f32 chargeCueVolume = 0.22f;

    // ---- Opponents -----------------------------------------------------
    f32 opponentVolume = 0.46f;       // per-voice ceiling
    f32 opponentBudget = 0.80f;       // ceiling for all opponent voices
    f32 opponentMaxDistance = 62.0f;
    f32 opponentPanSpread = 0.80f;
    f32 opponentBehindGain = 0.80f;   // behind is quieter, never louder
    int opponentVoices = 4;           // 3DS: 2
    f32 opponentPitchVariance = 0.025f;

    // ---- Dynamic mix ---------------------------------------------------
    f32 duckGain = 0.62f;             // opponent/ambience level during impacts
    f32 duckHold = 0.10f;
    f32 duckRelease = 0.35f;
};

// Turns gameplay state into continuous audio parameters. Pure gameplay code:
// no files, no threads, no allocation. The backend owns playback, smoothing
// and limiting; this owns the intent.
class KartAudio {
public:
    static constexpr int kPlayerEngineSlot = 0;
    static constexpr int kPlayerTyreSlot = 1;
    static constexpr int kFirstOpponentSlot = 2;
    static constexpr int kMaxOpponentVoices = 4;

    struct DebugState {
        f32 rpm = 0.0f;
        int gear = -1;
        f32 engineVolume = 0.0f;
        f32 enginePitch = 1.0f;
        f32 tyreVolume = 0.0f;
        int opponentCount = 0;
        f32 opponentTotal = 0.0f;
        f32 opponentVolume[kMaxOpponentVoices] = {};
        f32 opponentPan[kMaxOpponentVoices] = {};
        f32 duck = 1.0f;
    };

    void init(AudioSink* sink, const KartAudioTuning& tuning = KartAudioTuning());
    void setSink(AudioSink* sink) { sink_ = sink; }
    void setMix(const AudioMixSettings& mix);
    void setTuning(const KartAudioTuning& tuning) { tuning_ = tuning; }
    const KartAudioTuning& tuning() const { return tuning_; }

    // Silence every loop (race start, menu, shutdown) without a click.
    void reset();

    // Once per frame. `active` false fades the driving audio out when the
    // player leaves the race, `throttle`/`brake` are the player's inputs.
    void update(f32 dt, const Race* race, bool active, f32 throttle, f32 brake);

    // Event cues. Each has its own short cooldown and slight pitch variation
    // so repeated hits never stack into a peak or sound identical.
    void impact(f32 strength);
    void bump(f32 strength);
    void chargeStage(int tier);

    const DebugState& debug() const { return debug_; }

private:
    struct OpponentVoice {
        int racer = -1;
        int band = -1;
    };

    void updatePlayer(f32 dt, const Race& race, f32 throttle, f32 brake);
    void updateOpponents(const Race& race, bool racing);
    void applyBusVolumes();
    f32 randomSigned();

    AudioSink* sink_ = nullptr;
    KartAudioTuning tuning_;
    AudioMixSettings mix_;
    DebugState debug_;
    // Last bus gains actually sent, so an unchanged mix costs nothing.
    bool appliedBuses_ = false;
    f32 appliedBus_[kAudioBusCount] = {};

    // Player engine model.
    f32 rpm_ = 0.0f;
    f32 throttleSmooth_ = 0.0f;
    f32 wobblePhase_ = 0.0f;
    f32 tyreVolume_ = 0.0f;
    f32 engineVolume_ = 0.0f;
    f32 enginePitch_ = 1.0f;
    int engineGear_ = -1;
    f32 shiftCooldown_ = 0.0f;
    f32 chargeCueCooldown_ = 0.0f;

    // Impact cues.
    f32 wallCooldown_ = 0.0f;
    f32 bumpCooldown_ = 0.0f;

    // Dynamic mix.
    f32 duck_ = 1.0f;
    f32 duckHoldTimer_ = 0.0f;

    OpponentVoice opponents_[kMaxOpponentVoices];

    u32 rngState_ = 0x51ed270bu;
};

} // namespace ok
