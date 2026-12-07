#pragma once

#include "Platform/Platform.h"

#include <SDL.h>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ok {

class SDLPlatform final : public Platform {
public:
    ~SDLPlatform() override;

    bool init(const PlatformConfig& config) override;
    void shutdown() override;

    // Open the audio device separately from video on 3DS so the first frame can
    // be presented before any DSP/audio work blocks the boot.
    bool initAudio();

    bool pumpEvents() override;
    void present() override;

    f64 timeSeconds() const override;
    void delay(f64 seconds) override;

    void setWindowTitle(const std::string& title) override;
    const InputState& input() const override { return input_; }

    PlatformKind kind() const override { return kind_; }
    const PlatformCaps& caps() const override { return caps_; }

    void* nativeWindow() override { return window_; }
    const std::string& contentRoot() const override { return contentRoot_; }
    void showError(const std::string& message) const override;

    int windowWidth() const override { return windowWidth_; }
    int windowHeight() const override { return windowHeight_; }
    void setWindowSize(int width, int height) override;
    void setFullscreen(bool enabled) override;
    bool isFullscreen() const override { return fullscreen_; }

    InputDeviceKind inputDeviceKind() const override { return deviceKind_; }
    const std::string& inputDeviceName() const override { return deviceName_; }
    InputPreset inputPreset() const override { return preset_; }
    void setInputPreset(InputPreset preset) override;

    void loadSound(const std::string& id, const std::string& path) override;
    void setBusVolume(AudioBus bus, f32 volume) override;
    void playSound(const char* id, f32 volume, AudioBus bus, f32 pitch = 1.0f) override;
    void playMusic(const char* id, f32 fadeSeconds = 0.45f) override;
    void stopMusic(f32 fadeSeconds = 0.35f) override;
    void setLoopVoice(int slot, const char* id, f32 volume, f32 pitch,
                      f32 pan = 0.0f) override;

    // Voice budget: fixed at compile time so the mixer never allocates and the
    // 3DS port can lower it without touching gameplay code.
    static constexpr int kMaxLoopVoices = 7;   // 1 engine + 1 tyre + 4 rivals + 1 wind
    static constexpr int kMaxOneShots = 10;

private:
    enum class Action {
        Accel,
        Brake,
        SteerLeft,
        SteerRight,
        Drift,
        Item,
        LookBehind,
        Pause,
        Restart,
        Debug,
        Pseudo3D,
        Confirm,
        Back,
        MenuUp,
        MenuDown,
        MenuLeft,
        MenuRight,
        Count,
    };
    static constexpr int kActionCount = static_cast<int>(Action::Count);

    SDL_Window* window_ = nullptr;
    SDL_GLContext context_ = nullptr;
    std::vector<SDL_GameController*> controllers_;
    InputState input_;
    PlatformCaps caps_;
    PlatformConfig config_;
    std::string contentRoot_;
    std::string bindingsPath_;
    std::string deviceName_ = "Keyboard";
    InputDeviceKind deviceKind_ = InputDeviceKind::Keyboard;
    InputPreset preset_ = InputPreset::MarioKart;
    int windowWidth_ = 0;
    int windowHeight_ = 0;
    bool fullscreen_ = false;
    PlatformKind kind_ = PlatformKind::PC;

    SDL_AudioDeviceID audioDevice_ = 0;
    SDL_AudioSpec audioSpec_ {};
    // Decoded samples are always mono at the device rate: channel layout and
    // spatial positioning belong to the mixer, so converting to stereo at load
    // must not double the playback rate or the pitch.
    struct SoundBuffer {
        std::vector<s16> samples;
        f32 gain = 1.0f;  // loudness-normalised once at load
        // Source rate divided by the device rate. The mixer already
        // interpolates between samples, so playing a 44.1 kHz file on a
        // 22.05 kHz device is just a step of 2.0 - no resampling at load time.
        f32 rateScale = 1.0f;
    };
    // A voice carries its own smoothed parameters. The audio thread moves them
    // toward their targets per sample, so control-rate updates never click.
    struct Voice {
        const SoundBuffer* buffer = nullptr;
        f64 position = 0.0;
        f32 gain = 0.0f;
        f32 gainTarget = 0.0f;
        f32 pitch = 1.0f;
        f32 pitchTarget = 1.0f;
        f32 pan = 0.0f;
        f32 panTarget = 0.0f;
        f32 smoothTime = 0.06f;
        f32 fadeOut = -1.0f;    // seconds left when force-stopping
        f32 fadeLength = 0.0f;  // initial length of that fade
        f32 lowpass = 0.0f;     // one-pole state (tyre / distant engines)
        f32 lowpassCoef = 1.0f; // 1 = bypass
        AudioBus bus = AudioBus::Sfx;
        bool loop = false;
        bool active = false;
    };
    struct LoopSlot {
        Voice current;
        Voice fading;  // previous loop while a new one crossfades in
        f32 crossfade = 0.12f;
    };
    static void audioCallback(void* userdata, Uint8* stream, int length);
    void mixVoices(Sint16* out, int frames);
    const SoundBuffer* findSound(const char* id) const;
    void addVoice(Voice& voice, f32* out, int frames, int channels, f32 sampleRate);

    std::map<std::string, SoundBuffer, std::less<>> sounds_;
    LoopSlot loops_[kMaxLoopVoices];
    Voice music_;
    Voice musicFading_;
    std::array<Voice, kMaxOneShots> oneShots_{};
    std::vector<f32> mixScratch_;

    f32 busTarget_[kAudioBusCount] = {};
    f32 busCurrent_[kAudioBusCount] = {};
    f32 busStart_[kAudioBusCount] = {};
    f32 busStep_[kAudioBusCount] = {};
    f32 masterTarget_ = 1.0f;
    f32 masterCurrent_ = 1.0f;
    size_t nextOneShot_ = 0;

    u64 startCounter_ = 0;
    u64 frequency_ = 1;
    bool quit_ = false;

    std::array<std::vector<SDL_Scancode>, kActionCount> keyBindings_{};
    std::array<bool, kActionCount> held_{};
    std::array<bool, kActionCount> previousHeld_{};
    bool stickUp_ = false;
    bool stickDown_ = false;
    bool stickLeft_ = false;
    bool stickRight_ = false;

    void setDefaultBindings();
    void loadBindings(const std::string& path);
    void saveBindings();
    void updateInput();
#ifdef OK_3DS
    void updateInput3DS();
#endif
    void openControllers();
    void closeController(SDL_JoystickID instanceId);
    void setDevice(InputDeviceKind kind, const std::string& name);
    InputDeviceKind kindForController(SDL_GameController* controller) const;
};

} // namespace ok
