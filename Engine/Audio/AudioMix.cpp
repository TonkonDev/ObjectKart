#include "Audio/AudioMix.h"

namespace ok {

const char* audioBusName(AudioBus bus)
{
    switch (bus) {
    case AudioBus::Master: return "master";
    case AudioBus::Music: return "music";
    case AudioBus::Engine: return "engine";
    case AudioBus::Opponents: return "opponents";
    case AudioBus::Tire: return "tire";
    case AudioBus::Sfx: return "sfx";
    case AudioBus::Items: return "items";
    case AudioBus::Ambience: return "ambience";
    case AudioBus::Ui: return "ui";
    case AudioBus::Count: break;
    }
    return "unknown";
}

void AudioMixSettings::applyUserVolumes(f32 master, f32 music, f32 soundEffects, f32 engine)
{
    const f32 m = clampf(master, 0.0f, 1.0f);
    const f32 mus = clampf(music, 0.0f, 1.0f);
    const f32 sfx = clampf(soundEffects, 0.0f, 1.0f);
    const f32 eng = clampf(engine, 0.0f, 1.0f);

    bus[static_cast<int>(AudioBus::Master)] = m;
    // Every decoded buffer is loudness-normalised to the same RMS at load, so
    // these bus ratios *are* the balance. Keep the player engine on top, but
    // close enough that music survives under it. Opponents are trimmed harder:
    // four rival loops stack on the player engine and bury music a second time.
    bus[static_cast<int>(AudioBus::Music)] = mus * 0.80f;
    bus[static_cast<int>(AudioBus::Engine)] = eng * 0.86f;
    bus[static_cast<int>(AudioBus::Opponents)] = eng * 0.48f;
    bus[static_cast<int>(AudioBus::Tire)] = sfx * 0.72f;
    bus[static_cast<int>(AudioBus::Sfx)] = sfx * 0.85f;
    bus[static_cast<int>(AudioBus::Items)] = sfx * 0.80f;
    bus[static_cast<int>(AudioBus::Ambience)] = sfx * 0.40f;
    bus[static_cast<int>(AudioBus::Ui)] = sfx * 0.55f;
}

} // namespace ok
