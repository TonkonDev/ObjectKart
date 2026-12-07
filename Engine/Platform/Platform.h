#pragma once

#include "Audio/AudioMix.h"
#include "Core/Types.h"

#include <string>

namespace ok {

enum class PlatformKind {
    PC,
    Nintendo3DSOriginal,
    Nintendo3DSNew,
};

// Which physical pad family is active. Gameplay asks for logical glyphs; the
// platform layer decides which labels to show, so no UI hardcodes "RB".
enum class InputDeviceKind {
    Keyboard,
    Generic,
    Xbox,
    PlayStation,
    Nintendo,
};

enum class InputGlyph {
    Accelerate,
    Brake,
    Drift,
    Item,
    LookBehind,
    Pause,
    Confirm,
    Cancel,
    Debug,
    Restart,
};

// Layout presets: Mario Kart style face buttons (the default this prototype
// shipped with) or the universal trigger layout.
enum class InputPreset {
    MarioKart,
    Triggers,
};

// Abstract actions. Gameplay never reads SDL scancodes or libctru buttons.
struct InputState {
    f32 steering = 0.0f;   // -1 left .. +1 right
    f32 throttle = 0.0f;   // 0..1
    f32 brake = 0.0f;      // 0..1
    bool drift = false;
    bool driftPressed = false;
    bool useItem = false;       // edge-triggered
    bool useItemHeld = false;   // level-triggered (keeps item activation reliable)

    bool lookBehind = false;

    bool pausePressed = false;
    bool restartPressed = false;
    bool confirmPressed = false;
    bool backPressed = false;
    bool upPressed = false;
    bool downPressed = false;
    bool leftPressed = false;
    bool rightPressed = false;
    bool toggleDebugPressed = false;
    bool togglePseudo3DPressed = false;
    bool quitRequested = false;

    // Level-triggered helpers for held menu navigation.
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
};

struct PlatformCaps {
    int maxTextureSize = 2048;
    int maxMeshVertices = 65535;
    bool supportsHardwareShaders = true;
    bool supportsStereoscopic3D = false;
    bool touchInput = false;
    int targetFps = 60;
};

struct PlatformConfig {
    std::string title = "ObjectKart";
    int width = 1280;
    int height = 720;
    bool vsync = true;
    std::string contentRoot = "Content";
};

class Platform {
public:
    virtual ~Platform() = default;

    virtual bool init(const PlatformConfig& config) = 0;
    virtual void shutdown() = 0;

    // Returns false when the application should quit.
    virtual bool pumpEvents() = 0;
    virtual void present() = 0;

    virtual f64 timeSeconds() const = 0;
    virtual void delay(f64 seconds) = 0;

    virtual void setWindowTitle(const std::string& title) = 0;
    virtual const InputState& input() const = 0;

    virtual PlatformKind kind() const = 0;
    virtual const PlatformCaps& caps() const = 0;

    virtual void* nativeWindow() = 0;
    virtual const std::string& contentRoot() const = 0;
    virtual void showError(const std::string& message) const = 0;

    // Same resolution rules as the renderer: used by the UI layer.
    virtual int windowWidth() const = 0;
    virtual int windowHeight() const = 0;

    // PC-only window controls. Default no-ops keep 3DS builds compiling.
    virtual void setWindowSize(int width, int height) { (void)width; (void)height; }
    virtual void setFullscreen(bool enabled) { (void)enabled; }
    virtual bool isFullscreen() const { return false; }

    // Input device introspection for prompts. Platforms without a gamepad can
    // keep the defaults (keyboard).
    virtual InputDeviceKind inputDeviceKind() const { return InputDeviceKind::Keyboard; }
    virtual const std::string& inputDeviceName() const
    {
        static const std::string none = "keyboard";
        return none;
    }
    virtual InputPreset inputPreset() const { return InputPreset::MarioKart; }
    virtual void setInputPreset(InputPreset) {}

    // Audio hooks. Default no-ops keep non-PC (and 3DS) builds compiling.
    // Ids are plain C strings resolved once per call; loop voices never build
    // a std::string per frame, which matters on the 3DS memory budget.
    virtual void loadSound(const std::string& /*id*/, const std::string& /*path*/) {}
    // Category gains. The backend smooths changes, so a settings slider or a
    // gameplay duck never produces a step in the mix.
    virtual void setBusVolume(AudioBus /*bus*/, f32 /*volume*/) {}
    // `volume` scales this one shot; engine loops use setLoopVoice instead.
    virtual void playSound(const char* /*id*/, f32 /*volume*/, AudioBus /*bus*/,
                           f32 /*pitch*/ = 1.0f)
    {}
    virtual void playMusic(const char* /*id*/, f32 /*fadeSeconds*/ = 0.45f) {}
    virtual void stopMusic(f32 /*fadeSeconds*/ = 0.35f) {}
    // Continuous loop updated every frame. slot 0 is the player's engine, 1 the
    // player's tyres and 2+ opponent engines. An empty id fades the slot out;
    // sending the same id only moves its parameters, so a loop is never
    // restarted while it is still the right sound.
    virtual void setLoopVoice(int /*slot*/, const char* /*id*/, f32 /*volume*/, f32 /*pitch*/,
                              f32 /*pan*/ = 0.0f)
    {}
};

const char* platformKindName(PlatformKind kind);
const char* inputDeviceKindName(InputDeviceKind kind);
const char* inputPresetName(InputPreset preset);
// Button label for the active pad family, e.g. "RB" / "R1" / "R".
const char* inputGlyphLabel(InputDeviceKind kind, InputGlyph glyph,
                           InputPreset preset = InputPreset::MarioKart);

struct RendererProfile {
    const char* name = "PC";
    int maxTextureSize = 8192;
    int maxVerticesPerMesh = 2000000;
    bool supportsBakedLighting = true;
    bool supportsStereoscopic3D = false;
    f32 targetFrameMs = 16.67f;
};

// The original 3DS profile is the shared baseline; New 3DS only raises limits.
RendererProfile profileFor(PlatformKind kind);

} // namespace ok
