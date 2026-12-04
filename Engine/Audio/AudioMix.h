#pragma once

#include "Math/Math.h"

namespace ok {

// Mix buses. The order is also the priority order used by the director, so a
// constrained platform can drop low-priority buses first (3DS port).
enum class AudioBus : int {
    Master = 0,
    Music,
    Engine,
    Opponents,
    Tire,
    Sfx,
    Items,
    Ambience,
    Ui,
    Count,
};

constexpr int kAudioBusCount = static_cast<int>(AudioBus::Count);

const char* audioBusName(AudioBus bus);

// One description of the whole mix. Gameplay never sets a bus directly: it
// hands the four player-facing volumes here and the derived balance is kept in
// a single place so screens cannot drift apart.
struct AudioMixSettings {
    f32 bus[kAudioBusCount] = {};

    void applyUserVolumes(f32 master, f32 music, f32 soundEffects, f32 engine);
    f32 gain(AudioBus which) const { return bus[static_cast<int>(which)]; }
};

// Frame-rate independent approach to a target. `timeConstant` is the time to
// cover ~63% of the distance, so the same value behaves identically at 30, 60
// or 144 FPS.
inline f32 smoothTowards(f32 current, f32 target, f32 timeConstant, f32 dt)
{
    if (timeConstant <= 0.0001f || dt <= 0.0f) return target;
    const f32 k = 1.0f - std::exp(-dt / timeConstant);
    return current + (target - current) * k;
}

} // namespace ok
