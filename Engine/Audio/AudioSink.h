#pragma once

#include "Audio/AudioMix.h"
#include "Platform/Platform.h"

namespace ok {

// The only surface the gameplay audio director needs. Keeping it this small
// means the director has no idea whether it is talking to SDL, a 3DS DSP or a
// test recorder, and it never allocates or does I/O itself.
class AudioSink {
public:
    virtual ~AudioSink() {}
    virtual void setBusVolume(AudioBus bus, f32 volume) = 0;
    // slot 0 = player engine, 1 = player tyres, 2+ = opponent engines.
    // An empty id fades the slot out; the same id only updates parameters.
    virtual void setLoopVoice(int slot, const char* id, f32 volume, f32 pitch, f32 pan) = 0;
    virtual void playOneShot(const char* id, f32 volume, AudioBus bus, f32 pitch) = 0;
};

// Adapter for a platform backend. Null-safe so headless builds and platforms
// without audio keep working unchanged.
class PlatformAudioSink final : public AudioSink {
public:
    void setPlatform(Platform* platform) { platform_ = platform; }

    void setBusVolume(AudioBus bus, f32 volume) override
    {
        if (platform_) platform_->setBusVolume(bus, volume);
    }
    void setLoopVoice(int slot, const char* id, f32 volume, f32 pitch, f32 pan) override
    {
        if (platform_) platform_->setLoopVoice(slot, id, volume, pitch, pan);
    }
    void playOneShot(const char* id, f32 volume, AudioBus bus, f32 pitch) override
    {
        if (platform_) platform_->playSound(id, volume, bus, pitch);
    }

private:
    Platform* platform_ = nullptr;
};

} // namespace ok
