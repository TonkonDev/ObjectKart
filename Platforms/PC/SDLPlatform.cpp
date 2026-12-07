#include "SDLPlatform.h"

#include "Core/FileIO.h"
#include "Core/Json.h"
#include "Audio/AudioMath.h"
#include "OggDecoder.h"
#include "Core/Log.h"
#include "Math/Math.h"

#ifdef __EMSCRIPTEN__
#include "WebInput.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

#ifdef OK_3DS
#include <3ds.h>
#include <3ds/services/cfgu.h>
#endif

namespace ok {

namespace {

struct KeyName {
    const char* name;
    SDL_Scancode code;
};

const KeyName kKeyNames[] = {
    {"A", SDL_SCANCODE_A},           {"B", SDL_SCANCODE_B},
    {"C", SDL_SCANCODE_C},           {"D", SDL_SCANCODE_D},
    {"E", SDL_SCANCODE_E},           {"F", SDL_SCANCODE_F},
    {"G", SDL_SCANCODE_G},           {"H", SDL_SCANCODE_H},
    {"I", SDL_SCANCODE_I},           {"J", SDL_SCANCODE_J},
    {"K", SDL_SCANCODE_K},           {"L", SDL_SCANCODE_L},
    {"M", SDL_SCANCODE_M},           {"N", SDL_SCANCODE_N},
    {"O", SDL_SCANCODE_O},           {"P", SDL_SCANCODE_P},
    {"Q", SDL_SCANCODE_Q},           {"R", SDL_SCANCODE_R},
    {"S", SDL_SCANCODE_S},           {"T", SDL_SCANCODE_T},
    {"U", SDL_SCANCODE_U},           {"V", SDL_SCANCODE_V},
    {"W", SDL_SCANCODE_W},           {"X", SDL_SCANCODE_X},
    {"Y", SDL_SCANCODE_Y},           {"Z", SDL_SCANCODE_Z},
    {"0", SDL_SCANCODE_0},           {"1", SDL_SCANCODE_1},
    {"2", SDL_SCANCODE_2},           {"3", SDL_SCANCODE_3},
    {"4", SDL_SCANCODE_4},           {"5", SDL_SCANCODE_5},
    {"6", SDL_SCANCODE_6},           {"7", SDL_SCANCODE_7},
    {"8", SDL_SCANCODE_8},           {"9", SDL_SCANCODE_9},
    {"UP", SDL_SCANCODE_UP},         {"DOWN", SDL_SCANCODE_DOWN},
    {"LEFT", SDL_SCANCODE_LEFT},     {"RIGHT", SDL_SCANCODE_RIGHT},
    {"SPACE", SDL_SCANCODE_SPACE},   {"LSHIFT", SDL_SCANCODE_LSHIFT},
    {"RSHIFT", SDL_SCANCODE_RSHIFT}, {"LCTRL", SDL_SCANCODE_LCTRL},
    {"ESCAPE", SDL_SCANCODE_ESCAPE}, {"ENTER", SDL_SCANCODE_RETURN},
    {"RETURN", SDL_SCANCODE_RETURN}, {"TAB", SDL_SCANCODE_TAB},
    {"BACKSPACE", SDL_SCANCODE_BACKSPACE},
    {"F1", SDL_SCANCODE_F1},         {"F2", SDL_SCANCODE_F2},
    {"F3", SDL_SCANCODE_F3},         {"F8", SDL_SCANCODE_F8},
};

// Analog tuning. Dead zones are applied with a rescale so a resting stick does
// not steer and a partially deflected one does not jump straight to full lock.
constexpr f32 kStickDeadzone = 0.16f;
constexpr f32 kTriggerDeadzone = 0.06f;
constexpr int kMaxControllers = 4;

SDL_Scancode scancodeFromName(const std::string& name)
{
    std::string upper = name;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    for (const KeyName& entry : kKeyNames) {
        if (upper == entry.name) return entry.code;
    }
    return SDL_SCANCODE_UNKNOWN;
}

const char* nameFromScancode(SDL_Scancode code)
{
    for (const KeyName& entry : kKeyNames) {
        if (code == entry.code) return entry.name;
    }
    return "UNKNOWN";
}

f32 applyDeadzone(int rawAxis)
{
    const f32 normalized = clampf(static_cast<f32>(rawAxis) / 32767.0f, -1.0f, 1.0f);
    const f32 magnitude = std::fabs(normalized);
    if (magnitude <= kStickDeadzone) return 0.0f;
    // Rescale the remaining travel to 0..1 so small inputs stay gentle.
    const f32 scaled = (magnitude - kStickDeadzone) / (1.0f - kStickDeadzone);
    return signf(normalized) * clampf(scaled, 0.0f, 1.0f);
}

f32 triggerValue(int rawAxis)
{
    if (rawAxis <= 0) return 0.0f;
    const f32 normalized = clampf(static_cast<f32>(rawAxis) / 32767.0f, 0.0f, 1.0f);
    if (normalized <= kTriggerDeadzone) return 0.0f;
    return clampf((normalized - kTriggerDeadzone) / (1.0f - kTriggerDeadzone), 0.0f, 1.0f);
}

} // namespace

SDLPlatform::~SDLPlatform()
{
    shutdown();
}

void SDLPlatform::setDefaultBindings()
{
    for (auto& binding : keyBindings_) binding.clear();
    auto set = [this](Action action, std::initializer_list<SDL_Scancode> keys) {
        keyBindings_[static_cast<int>(action)].assign(keys.begin(), keys.end());
    };
    set(Action::Accel, {SDL_SCANCODE_W, SDL_SCANCODE_UP});
    set(Action::Brake, {SDL_SCANCODE_S, SDL_SCANCODE_DOWN});
    set(Action::SteerLeft, {SDL_SCANCODE_A, SDL_SCANCODE_LEFT});
    set(Action::SteerRight, {SDL_SCANCODE_D, SDL_SCANCODE_RIGHT});
    set(Action::Drift, {SDL_SCANCODE_SPACE});
    set(Action::Item, {SDL_SCANCODE_E, SDL_SCANCODE_LSHIFT});
    set(Action::LookBehind, {SDL_SCANCODE_X});
    set(Action::Pause, {SDL_SCANCODE_ESCAPE});
    set(Action::Restart, {SDL_SCANCODE_R});
    set(Action::Debug, {SDL_SCANCODE_F1});
    set(Action::Pseudo3D, {SDL_SCANCODE_F8});
    set(Action::Confirm, {SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE});
    set(Action::Back, {SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_ESCAPE});
    set(Action::MenuUp, {SDL_SCANCODE_W, SDL_SCANCODE_UP});
    set(Action::MenuDown, {SDL_SCANCODE_S, SDL_SCANCODE_DOWN});
    set(Action::MenuLeft, {SDL_SCANCODE_A, SDL_SCANCODE_LEFT});
    set(Action::MenuRight, {SDL_SCANCODE_D, SDL_SCANCODE_RIGHT});
}

void SDLPlatform::loadBindings(const std::string& path)
{
    Json json;
    std::string error;
    if (!Json::parseFile(path, json, error)) {
        log::warn("input: using default bindings (" + error + ")");
        return;
    }

    const std::string preset = json.getString("preset", "mariokart");
    preset_ = preset == "triggers" ? InputPreset::Triggers : InputPreset::MarioKart;

    struct Mapping {
        const char* name;
        Action action;
    };
    static const Mapping mappings[] = {
        {"accel", Action::Accel},         {"brake", Action::Brake},
        {"left", Action::SteerLeft},      {"right", Action::SteerRight},
        {"drift", Action::Drift},         {"item", Action::Item},
        {"look_behind", Action::LookBehind},
        {"pause", Action::Pause},         {"restart", Action::Restart},
        {"debug", Action::Debug},         {"pseudo3d", Action::Pseudo3D},
        {"confirm", Action::Confirm},     {"back", Action::Back},
        {"menu_up", Action::MenuUp},
        {"menu_down", Action::MenuDown},  {"menu_left", Action::MenuLeft},
        {"menu_right", Action::MenuRight},
    };

    const Json& keys = json["keys"];
    if (!keys.isObject()) {
        log::warn("input: no 'keys' object in " + path);
        return;
    }

    for (const Mapping& mapping : mappings) {
        const Json& list = keys[mapping.name];
        if (!list.isArray()) continue;
        std::vector<SDL_Scancode> codes;
        for (size_t i = 0; i < list.size(); ++i) {
            const std::string name = list.at(i).asString();
            const SDL_Scancode code = scancodeFromName(name);
            if (code == SDL_SCANCODE_UNKNOWN) {
                log::warn(std::string("input: unknown key '") + name + "' for action '" +
                          mapping.name + "'");
                continue;
            }
            codes.push_back(code);
        }
        if (!codes.empty()) keyBindings_[static_cast<int>(mapping.action)] = codes;
    }
    log::info("input bindings loaded from " + path + " (layout: " + inputPresetName(preset_) + ")");
}

void SDLPlatform::saveBindings()
{
#ifdef OK_3DS
    // Input bindings are packed read-only inside the ROMFS on 3DS.
    return;
#else
    if (bindingsPath_.empty()) return;
    std::ofstream file(bindingsPath_, std::ios::binary | std::ios::trunc);
    if (!file) {
        log::warn("input: could not write " + bindingsPath_);
        return;
    }

    static const struct {
        const char* name;
        Action action;
    } mappings[] = {
        {"accel", Action::Accel},         {"brake", Action::Brake},
        {"left", Action::SteerLeft},      {"right", Action::SteerRight},
        {"drift", Action::Drift},         {"item", Action::Item},
        {"look_behind", Action::LookBehind},
        {"pause", Action::Pause},         {"restart", Action::Restart},
        {"debug", Action::Debug},         {"pseudo3d", Action::Pseudo3D},
        {"confirm", Action::Confirm},     {"back", Action::Back},
        {"menu_up", Action::MenuUp},
        {"menu_down", Action::MenuDown},  {"menu_left", Action::MenuLeft},
        {"menu_right", Action::MenuRight},
    };

    file << "{\n  \"schema\": 1,\n  \"preset\": \""
         << (preset_ == InputPreset::Triggers ? "triggers" : "mariokart") << "\",\n  \"keys\": {\n";
    const int mappingCount = static_cast<int>(sizeof(mappings) / sizeof(mappings[0]));
    for (int i = 0; i < mappingCount; ++i) {
        file << "    \"" << mappings[i].name << "\": [";
        const std::vector<SDL_Scancode>& codes = keyBindings_[static_cast<int>(mappings[i].action)];
        for (size_t c = 0; c < codes.size(); ++c) {
            if (c > 0) file << ", ";
            file << "\"" << nameFromScancode(codes[c]) << "\"";
        }
        file << "]" << (i + 1 < mappingCount ? "," : "") << "\n";
    }
    file << "  }\n}\n";
#endif
}

bool SDLPlatform::init(const PlatformConfig& config)
{
    config_ = config;
#ifdef OK_3DS
    log::info("3DS: SDL video/timer init");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        log::error(std::string("SDL_Init failed: ") + SDL_GetError());
        return false;
    }
    log::info("3DS: SDL video/timer ready");
#else
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER | SDL_INIT_AUDIO) != 0) {
        log::error(std::string("SDL_Init failed: ") + SDL_GetError());
        return false;
    }

#if !defined(OK_VITA)
#ifdef __EMSCRIPTEN__
    // Browsers only expose WebGL2, which is a GLES 3.0 context.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
#endif
#endif

    windowWidth_ = config.width;
    windowHeight_ = config.height;
#if defined(OK_3DS) || defined(OK_VITA)
    // Software-renderer ports have no OpenGL context to create.
#if defined(OK_3DS)
    windowWidth_ = 400;
    windowHeight_ = 240;
    log::info("3DS: creating window");
#else
    log::info("Vita: creating window");
#endif
    window_ = SDL_CreateWindow(config.title.c_str(), SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED, windowWidth_, windowHeight_,
                              SDL_WINDOW_SHOWN);
#else
    window_ = SDL_CreateWindow(config.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              windowWidth_, windowHeight_, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
#endif
    if (!window_) {
        log::error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
        return false;
    }
#ifdef OK_3DS
    log::info("3DS: window ready");
#endif

#if !defined(OK_3DS) && !defined(OK_VITA)
    context_ = SDL_GL_CreateContext(window_);
    if (!context_) {
        log::error(std::string("SDL_GL_CreateContext failed: ") + SDL_GetError());
        return false;
    }
    SDL_GL_SetSwapInterval(config.vsync ? 1 : 0);
#endif

    char* basePath = SDL_GetBasePath();
    if (basePath) {
        const std::string candidate = fileio::join(basePath, "Content");
        bool hasContent = fileio::exists(fileio::join(candidate, "Base/packs.json"));
        if (!hasContent) {
            for (const fileio::DirEntry& entry : fileio::listDirectory(fileio::join(candidate, "Packs"))) {
                if (!entry.isDirectory) continue;
                if (fileio::exists(fileio::join(fileio::join(fileio::join(candidate, "Packs"), entry.name),
                                                "manifest.json"))) {
                    hasContent = true;
                    break;
                }
            }
        }
        if (hasContent) contentRoot_ = candidate;
        SDL_free(basePath);
    }
    if (contentRoot_.empty()) {
        contentRoot_ = config.contentRoot;
        bool hasContent = fileio::exists(fileio::join(contentRoot_, "Base/packs.json"));
        if (!hasContent) {
            for (const fileio::DirEntry& entry : fileio::listDirectory(fileio::join(contentRoot_, "Packs"))) {
                if (!entry.isDirectory) continue;
                if (fileio::exists(fileio::join(fileio::join(fileio::join(contentRoot_, "Packs"), entry.name),
                                                "manifest.json"))) {
                    hasContent = true;
                    break;
                }
            }
        }
        if (!hasContent) {
            log::warn("content root not found at '" + contentRoot_ + "'");
        }
    }
#ifdef OK_3DS
    log::info("3DS: content root '" + contentRoot_ + "'");
#endif

#ifdef OK_3DS
    caps_.maxTextureSize = 1024;
    caps_.maxMeshVertices = 200000;
    caps_.supportsHardwareShaders = false;
    caps_.targetFps = 60;
    kind_ = PlatformKind::Nintendo3DSNew;
    if (cfguInit() == 0) {
        u8 model = 0;
        if (R_SUCCEEDED(CFGU_GetSystemModel(&model))) {
            if (model != CFG_MODEL_N3DS && model != CFG_MODEL_N3DSXL &&
                model != CFG_MODEL_N2DSXL) {
                kind_ = PlatformKind::Nintendo3DSOriginal;
            }
        }
        cfguExit();
    }
#else
    caps_.maxTextureSize = 8192;
    caps_.maxMeshVertices = 2000000;
    caps_.supportsHardwareShaders = true;
    caps_.targetFps = 60;
#endif

    bindingsPath_ = fileio::join(contentRoot_, "Base/input.json");
    setDefaultBindings();
    loadBindings(bindingsPath_);
#ifndef OK_3DS
    openControllers();
#endif

#ifndef OK_3DS
    initAudio();
#endif

    startCounter_ = SDL_GetPerformanceCounter();
    frequency_ = SDL_GetPerformanceFrequency() ? SDL_GetPerformanceFrequency() : 1;
    input_ = InputState();
    held_.fill(false);
    previousHeld_.fill(false);
    quit_ = false;
    return true;
}

bool SDLPlatform::initAudio()
{
#ifdef OK_3DS
    log::info("3DS: audio init");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        log::warn(std::string("audio: SDL_InitSubSystem failed: ") + SDL_GetError());
    }
#endif

    SDL_AudioSpec desired;
    SDL_zero(desired);
    desired.freq = 22050;
    desired.format = AUDIO_S16SYS;
    // Stereo so opponents can be placed left/right. Mixing is still mono per
    // voice; only the final bus is written to two channels. A mono device
    // falls back to a downmix inside the mixer.
    desired.channels = 2;
    desired.samples = 1024;
    desired.callback = &SDLPlatform::audioCallback;
    desired.userdata = this;
    audioDevice_ = SDL_OpenAudioDevice(nullptr, 0, &desired, &audioSpec_, 0);
    if (audioDevice_ == 0) {
        log::warn(std::string("audio: could not open device: ") + SDL_GetError());
        // Keep a format around so loading still converts samples for a retry.
        audioSpec_ = desired;
    } else {
        SDL_PauseAudioDevice(audioDevice_, 0);
        log::info("audio: device opened (" + std::to_string(audioSpec_.freq) + " Hz, " +
                  std::to_string(audioSpec_.channels) + " ch)");
    }
    // Neutral bus gains until the game pushes its settings through.
    for (int bus = 0; bus < kAudioBusCount; ++bus) {
        busTarget_[bus] = 1.0f;
        busCurrent_[bus] = 1.0f;
        busStart_[bus] = 1.0f;
        busStep_[bus] = 0.0f;
    }
    masterTarget_ = 1.0f;
    masterCurrent_ = 1.0f;
    mixScratch_.assign(static_cast<size_t>(audioSpec_.samples) * 4, 0.0f);
    return audioDevice_ != 0;
}

void SDLPlatform::shutdown()
{
    if (audioDevice_) {
        SDL_CloseAudioDevice(audioDevice_);
        audioDevice_ = 0;
    }
    for (LoopSlot& loop : loops_) loop = LoopSlot();
    music_ = Voice();
    musicFading_ = Voice();
    for (Voice& voice : oneShots_) voice = Voice();
    mixScratch_.clear();
    sounds_.clear();
    for (SDL_GameController* controller : controllers_) {
        SDL_GameControllerClose(controller);
    }
    controllers_.clear();
#ifndef OK_3DS
    if (context_) {
        SDL_GL_DeleteContext(context_);
        context_ = nullptr;
    }
#endif
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    SDL_Quit();
}

InputDeviceKind SDLPlatform::kindForController(SDL_GameController* controller) const
{
    if (!controller) return InputDeviceKind::Generic;
    switch (SDL_GameControllerGetType(controller)) {
    case SDL_CONTROLLER_TYPE_XBOX360:
    case SDL_CONTROLLER_TYPE_XBOXONE:
        return InputDeviceKind::Xbox;
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
    case SDL_CONTROLLER_TYPE_PS5:
        return InputDeviceKind::PlayStation;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return InputDeviceKind::Nintendo;
    default:
        break;
    }
    // Fall back to the mapping name for pads SDL cannot identify.
    const char* name = SDL_GameControllerName(controller);
    if (!name) return InputDeviceKind::Generic;
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.find("xbox") != std::string::npos || lower.find("xinput") != std::string::npos) {
        return InputDeviceKind::Xbox;
    }
    if (lower.find("playstation") != std::string::npos || lower.find("dualshock") != std::string::npos ||
        lower.find("dualsense") != std::string::npos) {
        return InputDeviceKind::PlayStation;
    }
    if (lower.find("switch") != std::string::npos || lower.find("joy-con") != std::string::npos ||
        lower.find("nintendo") != std::string::npos) {
        return InputDeviceKind::Nintendo;
    }
    return InputDeviceKind::Generic;
}

void SDLPlatform::openControllers()
{
    for (int i = 0; i < SDL_NumJoysticks() && static_cast<int>(controllers_.size()) < kMaxControllers;
         ++i) {
        if (!SDL_IsGameController(i)) continue;
        const SDL_JoystickID deviceId = SDL_JoystickGetDeviceInstanceID(i);
        bool alreadyOpen = false;
        for (SDL_GameController* existing : controllers_) {
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(existing)) == deviceId) {
                alreadyOpen = true;
                break;
            }
        }
        if (alreadyOpen) continue;
        SDL_GameController* controller = SDL_GameControllerOpen(i);
        if (!controller) continue;
        controllers_.push_back(controller);
        log::info(std::string("gamepad connected: ") + SDL_GameControllerName(controller) + " (" +
                  inputDeviceKindName(kindForController(controller)) + ")");
    }
}

void SDLPlatform::closeController(SDL_JoystickID instanceId)
{
    for (size_t i = 0; i < controllers_.size(); ++i) {
        SDL_GameController* controller = controllers_[i];
        if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) != instanceId) continue;
        log::info(std::string("gamepad disconnected: ") + SDL_GameControllerName(controller));
        SDL_GameControllerClose(controller);
        controllers_.erase(controllers_.begin() + static_cast<long>(i));
        // Clear edge state so a held button is not treated as still pressed.
        held_.fill(false);
        previousHeld_.fill(false);
        if (controllers_.empty()) setDevice(InputDeviceKind::Keyboard, "Keyboard");
        return;
    }
}

void SDLPlatform::setDevice(InputDeviceKind kind, const std::string& name)
{
    if (deviceKind_ == kind && deviceName_ == name) return;
    deviceKind_ = kind;
    deviceName_ = name;
    log::info("input device: " + name + " (" + inputDeviceKindName(kind) + ")");
}

void SDLPlatform::setInputPreset(InputPreset preset)
{
    if (preset_ == preset) return;
    preset_ = preset;
    saveBindings();
    log::info(std::string("controller layout: ") + inputPresetName(preset_));
}

bool SDLPlatform::pumpEvents()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) {
            quit_ = true;
        } else if (event.type == SDL_CONTROLLERDEVICEADDED) {
            openControllers();
        } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
            closeController(event.cdevice.which);
        }
    }
    updateInput();
    return !quit_ && !input_.quitRequested;
}

#ifdef OK_3DS
void SDLPlatform::updateInput3DS()
{
    hidScanInput();
    const u32 held = hidKeysHeld();
    // Do not use hidKeysDown() here: SDL's 3DS backend already scans input
    // while polling events, so by the time we scan again no key is "newly
    // pressed" and hidKeysDown() is always empty. Derive edges from the held
    // state like every other action instead.
    circlePosition circle;
    hidCircleRead(&circle);

    // The circle pad reports roughly -156..156. Apply the same dead zone shape
    // as the desktop stick so a resting pad does not steer the kart.
    f32 steer = clampf(static_cast<f32>(circle.dx) / 156.0f, -1.0f, 1.0f);
    const f32 magnitude = std::fabs(steer);
    if (magnitude <= kStickDeadzone) {
        steer = 0.0f;
    } else {
        steer = signf(steer) * clampf((magnitude - kStickDeadzone) / (1.0f - kStickDeadzone),
                                       0.0f, 1.0f);
    }

    held_.fill(false);
    held_[static_cast<int>(Action::Accel)] = (held & KEY_A) != 0;
    held_[static_cast<int>(Action::Brake)] = (held & KEY_B) != 0;
    held_[static_cast<int>(Action::SteerLeft)] = (held & KEY_DLEFT) != 0;
    held_[static_cast<int>(Action::SteerRight)] = (held & KEY_DRIGHT) != 0;
    // Matches the on-screen glyphs and the usual kart-game layout: the right
    // shoulder drifts, the left shoulder fires the item.
    held_[static_cast<int>(Action::Drift)] = (held & (KEY_R | KEY_ZR)) != 0;
    held_[static_cast<int>(Action::Item)] = (held & (KEY_L | KEY_ZL)) != 0;
    held_[static_cast<int>(Action::LookBehind)] = (held & KEY_Y) != 0;
    held_[static_cast<int>(Action::Pause)] = (held & KEY_START) != 0;
    held_[static_cast<int>(Action::Restart)] = (held & KEY_SELECT) != 0;
    held_[static_cast<int>(Action::Debug)] = (held & KEY_X) != 0;
    held_[static_cast<int>(Action::Confirm)] = (held & KEY_A) != 0;
    held_[static_cast<int>(Action::Back)] = (held & KEY_B) != 0;
    held_[static_cast<int>(Action::MenuUp)] = (held & KEY_DUP) != 0;
    held_[static_cast<int>(Action::MenuDown)] = (held & KEY_DDOWN) != 0;
    held_[static_cast<int>(Action::MenuLeft)] = (held & KEY_DLEFT) != 0;
    held_[static_cast<int>(Action::MenuRight)] = (held & KEY_DRIGHT) != 0;

    auto pressed = [this](Action action) {
        const int index = static_cast<int>(action);
        return held_[index] && !previousHeld_[index];
    };

    if (held_[static_cast<int>(Action::SteerLeft)]) steer = -1.0f;
    if (held_[static_cast<int>(Action::SteerRight)]) steer = 1.0f;

    setDevice(InputDeviceKind::Nintendo, "Nintendo 3DS");

    input_ = InputState();
    input_.steering = clampf(steer, -1.0f, 1.0f);
    input_.throttle = held_[static_cast<int>(Action::Accel)] ? 1.0f : 0.0f;
    input_.brake = held_[static_cast<int>(Action::Brake)] ? 1.0f : 0.0f;
    input_.drift = held_[static_cast<int>(Action::Drift)];
    input_.driftPressed = pressed(Action::Drift);
    input_.useItem = pressed(Action::Item);
    input_.useItemHeld = held_[static_cast<int>(Action::Item)];
    input_.lookBehind = held_[static_cast<int>(Action::LookBehind)];
    input_.pausePressed = pressed(Action::Pause);
    input_.restartPressed = pressed(Action::Restart);
    input_.confirmPressed = pressed(Action::Confirm);
    input_.backPressed = pressed(Action::Back);
    input_.upPressed = pressed(Action::MenuUp);
    input_.downPressed = pressed(Action::MenuDown);
    input_.leftPressed = pressed(Action::MenuLeft);
    input_.rightPressed = pressed(Action::MenuRight);
    input_.toggleDebugPressed = pressed(Action::Debug);
    input_.togglePseudo3DPressed = false;
    input_.up = held_[static_cast<int>(Action::MenuUp)];
    input_.down = held_[static_cast<int>(Action::MenuDown)];
    input_.left = held_[static_cast<int>(Action::MenuLeft)];
    input_.right = held_[static_cast<int>(Action::MenuRight)];

    previousHeld_ = held_;
}
#endif

void SDLPlatform::updateInput()
{
#ifdef OK_3DS
    updateInput3DS();
    return;
#else
    const Uint8* keyboard = SDL_GetKeyboardState(nullptr);
    auto keyDown = [&](Action action) {
        for (SDL_Scancode code : keyBindings_[static_cast<int>(action)]) {
            if (code != SDL_SCANCODE_UNKNOWN && keyboard[code]) return true;
        }
        return false;
    };
    auto padButton = [&](SDL_GameControllerButton button) {
        for (SDL_GameController* controller : controllers_) {
            if (SDL_GameControllerGetButton(controller, button) != 0) return true;
        }
        return false;
    };
    auto padAxis = [&](SDL_GameControllerAxis axis) {
        int best = 0;
        for (SDL_GameController* controller : controllers_) {
            const int value = static_cast<int>(SDL_GameControllerGetAxis(controller, axis));
            if (std::abs(value) > std::abs(best)) best = value;
        }
        return best;
    };

#ifdef __EMSCRIPTEN__
    // On-screen stick and buttons from the page, sampled next to the keys and
    // pads. Steering is analog; the buttons are plain held flags.
    const web::TouchState& touch = web::touchState();
    const f32 touchSteer = clampf(touch.steer, -1.0f, 1.0f);
    const f32 touchThrottle = touch.accel ? 1.0f : 0.0f;
    const f32 touchBrake = touch.brake ? 1.0f : 0.0f;
#else
    const f32 touchSteer = 0.0f;
    const f32 touchThrottle = 0.0f;
    const f32 touchBrake = 0.0f;
#endif

    const f32 steerAxis = applyDeadzone(padAxis(SDL_CONTROLLER_AXIS_LEFTX));
    const f32 throttleAxis = triggerValue(padAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
    const f32 brakeAxis = triggerValue(padAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT));
    const bool stickLeftNow = steerAxis < -0.35f;
    const bool stickRightNow = steerAxis > 0.35f;
    const bool stickUpNow = applyDeadzone(padAxis(SDL_CONTROLLER_AXIS_LEFTY)) < -0.35f;
    const bool stickDownNow = applyDeadzone(padAxis(SDL_CONTROLLER_AXIS_LEFTY)) > 0.35f;

    // Which device is the player actually using? Prompts follow this.
    const bool keyActive = keyDown(Action::Accel) || keyDown(Action::Brake) ||
                           keyDown(Action::SteerLeft) || keyDown(Action::SteerRight) ||
                           keyDown(Action::Drift) || keyDown(Action::Item);
    const bool padActive = !controllers_.empty() &&
                           (padButton(SDL_CONTROLLER_BUTTON_A) || padButton(SDL_CONTROLLER_BUTTON_B) ||
                            padButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ||
                            padButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ||
                            padButton(SDL_CONTROLLER_BUTTON_DPAD_LEFT) ||
                            padButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ||
                            std::fabs(steerAxis) > 0.02f ||
                            throttleAxis > 0.02f || brakeAxis > 0.02f);
    if (keyActive && !padActive) {
        setDevice(InputDeviceKind::Keyboard, "Keyboard");
    } else if (padActive && !keyActive && !controllers_.empty()) {
        const InputDeviceKind kind = kindForController(controllers_.front());
        const char* name = SDL_GameControllerName(controllers_.front());
        setDevice(kind, name ? name : inputDeviceKindName(kind));
    }

    const bool triggers = preset_ == InputPreset::Triggers;
    const bool coreAccel = padButton(SDL_CONTROLLER_BUTTON_A);
    const bool coreBrake = padButton(SDL_CONTROLLER_BUTTON_B);
    const bool analogAccel = triggers && throttleAxis > 0.0f;
    const bool analogBrake = triggers && brakeAxis > 0.0f;

    held_.fill(false);
    held_[static_cast<int>(Action::Accel)] = keyDown(Action::Accel) || coreAccel || analogAccel;
    held_[static_cast<int>(Action::Brake)] = keyDown(Action::Brake) || coreBrake || analogBrake;
    held_[static_cast<int>(Action::SteerLeft)] =
        keyDown(Action::SteerLeft) || stickLeftNow || padButton(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    held_[static_cast<int>(Action::SteerRight)] =
        keyDown(Action::SteerRight) || stickRightNow || padButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    // Shoulders are the drift/item buttons on every pad family; the triggers
    // double as drift/item only in the Mario Kart preset.
    held_[static_cast<int>(Action::Drift)] =
        keyDown(Action::Drift) || padButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) ||
        (!triggers && throttleAxis > 0.25f);
    held_[static_cast<int>(Action::Item)] =
        keyDown(Action::Item) || padButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ||
        (!triggers && brakeAxis > 0.25f);
    held_[static_cast<int>(Action::LookBehind)] =
        keyDown(Action::LookBehind) || padButton(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
    held_[static_cast<int>(Action::Pause)] =
        keyDown(Action::Pause) || padButton(SDL_CONTROLLER_BUTTON_START);
    held_[static_cast<int>(Action::Restart)] = keyDown(Action::Restart);
    held_[static_cast<int>(Action::Debug)] = keyDown(Action::Debug);
    held_[static_cast<int>(Action::Pseudo3D)] = keyDown(Action::Pseudo3D);
    held_[static_cast<int>(Action::Confirm)] =
        keyDown(Action::Confirm) || padButton(SDL_CONTROLLER_BUTTON_A);
    held_[static_cast<int>(Action::Back)] =
        keyDown(Action::Back) || padButton(SDL_CONTROLLER_BUTTON_B);
    held_[static_cast<int>(Action::MenuUp)] =
        keyDown(Action::MenuUp) || padButton(SDL_CONTROLLER_BUTTON_DPAD_UP) || stickUpNow;
    held_[static_cast<int>(Action::MenuDown)] =
        keyDown(Action::MenuDown) || padButton(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || stickDownNow;
    held_[static_cast<int>(Action::MenuLeft)] =
        keyDown(Action::MenuLeft) || padButton(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || stickLeftNow;
    held_[static_cast<int>(Action::MenuRight)] =
        keyDown(Action::MenuRight) || padButton(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || stickRightNow;

#ifdef __EMSCRIPTEN__
    // The page's on-screen pad writes into the same action state as the keys
    // and gamepads, so edges, menus and racing all keep working unchanged.
    // The stick's cardinal flags are menu navigation only: racing steering uses
    // the analog value below, so a half tilt is not flattened into full lock.
    if (touch.accel) held_[static_cast<int>(Action::Accel)] = true;
    if (touch.brake) held_[static_cast<int>(Action::Brake)] = true;
    if (touch.drift) held_[static_cast<int>(Action::Drift)] = true;
    if (touch.item) held_[static_cast<int>(Action::Item)] = true;
    if (touch.pause) held_[static_cast<int>(Action::Pause)] = true;
    if (touch.confirm) held_[static_cast<int>(Action::Confirm)] = true;
    if (touch.back) held_[static_cast<int>(Action::Back)] = true;
    if (touch.up) held_[static_cast<int>(Action::MenuUp)] = true;
    if (touch.down) held_[static_cast<int>(Action::MenuDown)] = true;
    held_[static_cast<int>(Action::MenuLeft)] =
        held_[static_cast<int>(Action::MenuLeft)] || touch.left;
    held_[static_cast<int>(Action::MenuRight)] =
        held_[static_cast<int>(Action::MenuRight)] || touch.right;
#endif

    auto pressed = [this](Action action) {
        const int index = static_cast<int>(action);
        return held_[index] && !previousHeld_[index];
    };

    f32 steering = 0.0f;
    if (held_[static_cast<int>(Action::SteerLeft)]) steering -= 1.0f;
    if (held_[static_cast<int>(Action::SteerRight)]) steering += 1.0f;
    // Analog stick wins only when the keyboard is not steering, so a resting
    // stick never fights or inverts keyboard input.
    if (std::fabs(steering) < 0.01f && std::fabs(steerAxis) > 0.0f) steering = steerAxis;
    // The on-screen stick steers proportionally when nothing else is steering.
    if (std::fabs(steering) < 0.01f && std::fabs(touchSteer) > 0.0f) steering = touchSteer;

    const f32 keyboardThrottle = keyDown(Action::Accel) ? 1.0f : 0.0f;
    const f32 keyboardBrake = keyDown(Action::Brake) ? 1.0f : 0.0f;

    input_ = InputState();
    input_.steering = clampf(steering, -1.0f, 1.0f);
    input_.throttle = maxf(keyboardThrottle, coreAccel ? 1.0f : 0.0f);
    input_.throttle = maxf(input_.throttle, analogAccel ? throttleAxis : 0.0f);
    // Touch throttle/brake keep their own terms: held_ includes them for menus,
    // but the throttle value is what the karts actually read.
    input_.throttle = maxf(input_.throttle, touchThrottle);
    input_.brake = maxf(keyboardBrake, coreBrake ? 1.0f : 0.0f);
    input_.brake = maxf(input_.brake, analogBrake ? brakeAxis : 0.0f);
    input_.brake = maxf(input_.brake, touchBrake);
    input_.drift = held_[static_cast<int>(Action::Drift)];
    input_.driftPressed = pressed(Action::Drift);
    input_.useItem = pressed(Action::Item);
    input_.useItemHeld = held_[static_cast<int>(Action::Item)];
    input_.lookBehind = held_[static_cast<int>(Action::LookBehind)];
    input_.pausePressed = pressed(Action::Pause);
    input_.restartPressed = pressed(Action::Restart);
    input_.confirmPressed = pressed(Action::Confirm);
    input_.backPressed = pressed(Action::Back);
    input_.upPressed = pressed(Action::MenuUp) || (stickUpNow && !stickUp_);
    input_.downPressed = pressed(Action::MenuDown) || (stickDownNow && !stickDown_);
    input_.leftPressed = pressed(Action::MenuLeft) || (stickLeftNow && !stickLeft_);
    input_.rightPressed = pressed(Action::MenuRight) || (stickRightNow && !stickRight_);
    input_.toggleDebugPressed = pressed(Action::Debug);
    input_.togglePseudo3DPressed = pressed(Action::Pseudo3D);

    input_.up = held_[static_cast<int>(Action::MenuUp)];
    input_.down = held_[static_cast<int>(Action::MenuDown)];
    input_.left = held_[static_cast<int>(Action::MenuLeft)];
    input_.right = held_[static_cast<int>(Action::MenuRight)];

    stickUp_ = stickUpNow;
    stickDown_ = stickDownNow;
    stickLeft_ = stickLeftNow;
    stickRight_ = stickRightNow;
    previousHeld_ = held_;
#endif
}

void SDLPlatform::present()
{
#ifdef OK_3DS
    // The active 3DS renderer presents its framebuffer in endFrame().
#else
    if (window_ && context_) SDL_GL_SwapWindow(window_);
#endif
}

f64 SDLPlatform::timeSeconds() const
{
    return static_cast<f64>(SDL_GetPerformanceCounter() - startCounter_) /
           static_cast<f64>(frequency_);
}

void SDLPlatform::delay(f64 seconds)
{
    if (seconds <= 0.0) return;
    SDL_Delay(static_cast<Uint32>(seconds * 1000.0));
}

void SDLPlatform::setWindowTitle(const std::string& title)
{
    if (window_) SDL_SetWindowTitle(window_, title.c_str());
}

void SDLPlatform::showError(const std::string& message) const
{
    log::error(message);
#ifndef OK_3DS
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ObjectKart", message.c_str(), window_);
#endif
}

void SDLPlatform::setWindowSize(int width, int height)
{
#ifdef OK_3DS
    (void)width;
    (void)height;
    return;
#else
    if (!window_ || width <= 0 || height <= 0) return;
    windowWidth_ = width;
    windowHeight_ = height;
    if (!fullscreen_) SDL_SetWindowSize(window_, width, height);
#endif
}

void SDLPlatform::setFullscreen(bool enabled)
{
#ifdef OK_3DS
    (void)enabled;
    return;
#else
    if (!window_) return;
    if (enabled == fullscreen_) return;
    fullscreen_ = enabled;
    if (enabled) {
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(window_, 0);
        SDL_SetWindowSize(window_, windowWidth_, windowHeight_);
    }
#endif
}

const SDLPlatform::SoundBuffer* SDLPlatform::findSound(const char* id) const
{
    if (!id || !id[0]) return nullptr;
    // Heterogeneous lookup: no std::string is built for a loop that updates
    // every frame, so the audio path never allocates.
    auto it = sounds_.find(id);
    return it == sounds_.end() ? nullptr : &it->second;
}

void SDLPlatform::audioCallback(void* userdata, Uint8* stream, int length)
{
    SDL_memset(stream, 0, static_cast<size_t>(length));
    if (!userdata || length <= 0) return;
    SDLPlatform* platform = static_cast<SDLPlatform*>(userdata);
    const int channels = platform->audioSpec_.channels >= 2 ? 2 : 1;
    const int frames = length / (static_cast<int>(sizeof(Sint16)) * channels);
    platform->mixVoices(reinterpret_cast<Sint16*>(stream), frames);
}

// Mixes one voice into the float scratch bus. All parameter motion (level,
// pitch, pan) happens here, per sample, which is what keeps control-rate
// updates from clicking regardless of the game's frame rate.
void SDLPlatform::addVoice(Voice& voice, f32* out, int frames, int channels, f32 sampleRate)
{
    if (!voice.active) return;
    const SoundBuffer* sound = voice.buffer;
    if (!sound || sound->samples.empty()) {
        voice.active = false;
        return;
    }

    const int count = static_cast<int>(sound->samples.size());
    const f32 invRate = 1.0f / sampleRate;
    const f32 coefGain = 1.0f - std::exp(-invRate / maxf(voice.smoothTime, 0.001f));
    const f32 coefPitch = 1.0f - std::exp(-invRate / 0.08f);

    // Pan is interpolated as a pair of gains across the block instead of
    // calling sin/cos every sample.
    f32 left = 0.0f;
    f32 right = 0.0f;
    f32 leftEnd = 0.0f;
    f32 rightEnd = 0.0f;
    equalPowerPan(voice.pan, left, right);
    equalPowerPan(voice.panTarget, leftEnd, rightEnd);
    const f32 invFrames = 1.0f / static_cast<f32>(frames);
    const f32 leftStep = (leftEnd - left) * invFrames;
    const f32 rightStep = (rightEnd - right) * invFrames;

    const int bus = static_cast<int>(voice.bus);
    f32 busGain = busStart_[bus];
    const f32 busStep = busStep_[bus];

    // A short fade at the end of a one-shot removes the click from a buffer
    // that does not end on a zero crossing.
    const f32 endFade = 0.003f * sampleRate;
    const f32 volume = sound->gain * (1.0f / 32768.0f);

    for (int i = 0; i < frames; ++i) {
        if (voice.fadeOut >= 0.0f) {
            voice.fadeOut -= invRate;
            if (voice.fadeOut <= 0.0f) {
                voice.active = false;
                break;
            }
        }
        voice.gain += (voice.gainTarget - voice.gain) * coefGain;
        voice.pitch += (voice.pitchTarget - voice.pitch) * coefPitch;

        if (voice.position >= static_cast<f64>(count)) {
            if (!voice.loop) {
                voice.active = false;
                break;
            }
            voice.position -= static_cast<f64>(count);
        }

        const int index = static_cast<int>(voice.position);
        const int next = index + 1 < count ? index + 1 : (voice.loop ? 0 : index);
        const f32 frac = static_cast<f32>(voice.position - static_cast<f64>(index));
        f32 sampleValue = static_cast<f32>(sound->samples[index]) * volume;
        if (next != index) {
            const f32 following = static_cast<f32>(sound->samples[next]) * volume;
            sampleValue += (following - sampleValue) * frac;
        }
        if (voice.lowpassCoef < 1.0f) {
            voice.lowpass += (sampleValue - voice.lowpass) * voice.lowpassCoef;
            sampleValue = voice.lowpass;
        }

        f32 gain = voice.gain;
        if (voice.fadeOut >= 0.0f && voice.fadeLength > 0.0001f) {
            gain *= clampf(voice.fadeOut / voice.fadeLength, 0.0f, 1.0f);
        }
        if (!voice.loop) {
            const f32 remaining = static_cast<f32>(count) - static_cast<f32>(voice.position);
            if (remaining < endFade) gain *= maxf(remaining, 0.0f) / endFade;
        }
        gain *= busGain;

        if (channels == 2) {
            out[i * 2] += sampleValue * gain * left;
            out[i * 2 + 1] += sampleValue * gain * right;
        } else {
            out[i] += sampleValue * gain;
        }

        left += leftStep;
        right += rightStep;
        busGain += busStep;
        voice.position += static_cast<f64>(voice.pitch * sound->rateScale);
    }
}

void SDLPlatform::mixVoices(Sint16* out, int frames)
{
    if (!out || frames <= 0) return;

    const int channels = audioSpec_.channels >= 2 ? 2 : 1;
    const f32 sampleRate = static_cast<f32>(audioSpec_.freq > 0 ? audioSpec_.freq : 22050);
    const int needed = frames * channels;
    if (static_cast<int>(mixScratch_.size()) < needed) {
        mixScratch_.resize(static_cast<size_t>(needed));
    }
    std::fill(mixScratch_.begin(), mixScratch_.begin() + needed, 0.0f);

    // Bus gains move at block rate but are ramped inside the block, so a
    // settings change or a duck never produces a step in the signal.
    for (int bus = 0; bus < kAudioBusCount; ++bus) {
        const f32 previous = busCurrent_[bus];
        busCurrent_[bus] = previous + (busTarget_[bus] - previous) * 0.25f;
        busStart_[bus] = previous;
        busStep_[bus] = (busCurrent_[bus] - previous) / static_cast<f32>(frames);
    }
    const f32 masterPrevious = masterCurrent_;
    masterCurrent_ = masterPrevious + (masterTarget_ - masterPrevious) * 0.25f;
    const f32 masterStep = (masterCurrent_ - masterPrevious) / static_cast<f32>(frames);

    for (LoopSlot& slot : loops_) {
        addVoice(slot.current, mixScratch_.data(), frames, channels, sampleRate);
        addVoice(slot.fading, mixScratch_.data(), frames, channels, sampleRate);
    }
    addVoice(music_, mixScratch_.data(), frames, channels, sampleRate);
    addVoice(musicFading_, mixScratch_.data(), frames, channels, sampleRate);
    for (Voice& voice : oneShots_) {
        addVoice(voice, mixScratch_.data(), frames, channels, sampleRate);
    }

    f32 master = masterPrevious;
    for (int frame = 0; frame < frames; ++frame) {
        const int base = frame * channels;
        if (channels == 2) {
            const f32 left = softClip(mixScratch_[static_cast<size_t>(base)] * master);
            const f32 right = softClip(mixScratch_[static_cast<size_t>(base) + 1] * master);
            out[base] = static_cast<Sint16>(clampf(left, -1.0f, 1.0f) * 32767.0f);
            out[base + 1] = static_cast<Sint16>(clampf(right, -1.0f, 1.0f) * 32767.0f);
        } else {
            const f32 mono = softClip(mixScratch_[static_cast<size_t>(base)] * master);
            out[base] = static_cast<Sint16>(clampf(mono, -1.0f, 1.0f) * 32767.0f);
        }
        master += masterStep;
    }
}

void SDLPlatform::loadSound(const std::string& id, const std::string& path)
{
    SoundBuffer sound;
    int sourceRate = 0;

    std::string ext = fileio::extensionOf(path);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    if (ext == "ogg" || ext == "oga") {
        // Music ships as Ogg Vorbis. Decode through stb_vorbis into mono s16 at
        // the file's own rate; the mixer's rateScale handles device conversion.
        std::vector<unsigned char> encoded;
        if (!fileio::readBinary(path, encoded) || encoded.empty()) {
            log::warn("audio: could not read '" + path + "'");
            return;
        }
        OggAudio ogg;
        std::string error;
        if (!decodeOggMemory(encoded.data(), static_cast<int>(encoded.size()), ogg, error)) {
            log::warn("audio: could not decode '" + path + "': " + error);
            return;
        }
        sound.samples = std::move(ogg.samples);
        sourceRate = ogg.sampleRate;
        log::info("audio: decoded Ogg '" + id + "' (" +
                  std::to_string(sound.samples.size()) + " samples @ " +
                  std::to_string(sourceRate) + " Hz)");
    } else {
        SDL_AudioSpec spec;
        Uint8* buffer = nullptr;
        Uint32 length = 0;
        if (!SDL_LoadWAV(path.c_str(), &spec, &buffer, &length) || !buffer || length == 0) {
            log::warn("audio: could not load '" + path + "': " + SDL_GetError());
            if (buffer) SDL_FreeWAV(buffer);
            return;
        }

        // Decode to mono s16 at the file's own rate. Resampling here used to
        // cost ~0.9 s per engine loop on the 3DS, which stalled the first
        // seconds of every race; the mixer interpolates at playback time.
        SDL_AudioCVT cvt;
        const int conversion = SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                                                 AUDIO_S16SYS, 1, spec.freq);
        if (conversion < 0) {
            log::warn("audio: unsupported sample format in '" + path + "'");
        } else if (conversion == 0) {
            const Sint16* begin = reinterpret_cast<const Sint16*>(buffer);
            sound.samples.assign(begin, begin + length / sizeof(Sint16));
        } else {
            cvt.len = static_cast<int>(length);
            cvt.buf = static_cast<Uint8*>(
                SDL_malloc(static_cast<size_t>(cvt.len) * static_cast<size_t>(cvt.len_mult)));
            if (cvt.buf) {
                std::memcpy(cvt.buf, buffer, length);
                if (SDL_ConvertAudio(&cvt) == 0) {
                    const Sint16* begin = reinterpret_cast<const Sint16*>(cvt.buf);
                    sound.samples.assign(begin,
                                         begin + cvt.len_cvt / static_cast<int>(sizeof(Sint16)));
                }
                SDL_free(cvt.buf);
            }
        }
        SDL_FreeWAV(buffer);
        sourceRate = spec.freq;
    }

    if (sound.samples.empty()) {
        log::warn("audio: no samples decoded from '" + path + "'");
        return;
    }

    const int deviceRate = audioSpec_.freq > 0 ? audioSpec_.freq : 22050;
    sound.rateScale = sourceRate > 0 ? static_cast<f32>(sourceRate) / static_cast<f32>(deviceRate)
                                     : 1.0f;

    // Perceived-loudness matching happens once here, not every frame. After
    // this, a volume of 0.5 means the same thing for a tyre scream and for an
    // engine idle loop.
    const LoudnessInfo loudness = measureLoudness(sound.samples.data(), sound.samples.size());
    sound.gain = loudness.gain;

    if (audioDevice_) SDL_LockAudioDevice(audioDevice_);
    sounds_[id] = std::move(sound);
    if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
}

void SDLPlatform::setBusVolume(AudioBus bus, f32 volume)
{
    const int index = static_cast<int>(bus);
    if (index < 0 || index >= kAudioBusCount) return;
    const f32 clamped = clampf(volume, 0.0f, 1.0f);

    if (audioDevice_) SDL_LockAudioDevice(audioDevice_);
    if (bus == AudioBus::Master) {
        masterTarget_ = clamped;
    } else {
        busTarget_[index] = clamped;
    }
    if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
}

void SDLPlatform::playSound(const char* id, f32 volume, AudioBus bus, f32 pitch)
{
    const SoundBuffer* buffer = findSound(id);
    if (!buffer || !audioDevice_) return;

    SDL_LockAudioDevice(audioDevice_);
    Voice* slot = nullptr;
    for (Voice& voice : oneShots_) {
        if (!voice.active) {
            slot = &voice;
            break;
        }
    }
    if (!slot) {
        // Steal the voice with the least time left, not the oldest start: a
        // long tail must not keep the pool busy while short cues are dropped.
        f32 bestRemaining = 1e9f;
        slot = &oneShots_[nextOneShot_ % oneShots_.size()];
        ++nextOneShot_;
        for (Voice& voice : oneShots_) {
            if (!voice.buffer) {
                slot = &voice;
                break;
            }
            const f64 remaining =
                (static_cast<f64>(voice.buffer->samples.size()) - voice.position) /
                static_cast<f64>(maxf(voice.pitch, 0.05f));
            if (static_cast<f32>(remaining) < bestRemaining) {
                bestRemaining = static_cast<f32>(remaining);
                slot = &voice;
            }
        }
    }

    *slot = Voice();
    slot->buffer = buffer;
    slot->gainTarget = clampf(volume, 0.0f, 1.0f);
    slot->pitch = slot->pitchTarget = clampf(pitch, 0.25f, 3.0f);
    slot->smoothTime = 0.004f; // fast attack, still no click
    slot->bus = bus;
    slot->loop = false;
    slot->active = true;
    SDL_UnlockAudioDevice(audioDevice_);
}

void SDLPlatform::playMusic(const char* id, f32 fadeSeconds)
{
    const SoundBuffer* buffer = findSound(id);
    if (!buffer) return;

    if (audioDevice_) SDL_LockAudioDevice(audioDevice_);
    if (music_.buffer == buffer && music_.active) {
        // Same track: resume it instead of restarting from the top (a menu
        // return after a results screen must not jump back to bar one).
        music_.fadeOut = -1.0f;
        music_.fadeLength = 0.0f;
        music_.gainTarget = 1.0f;
        if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
        return;
    }
    if (music_.active) {
        musicFading_ = music_;
        musicFading_.loop = true;
        musicFading_.gainTarget = 0.0f;
        musicFading_.fadeOut = maxf(fadeSeconds, 0.05f);
        musicFading_.fadeLength = maxf(fadeSeconds, 0.05f);
    }
    music_ = Voice();
    music_.buffer = buffer;
    music_.gainTarget = 1.0f;
    music_.smoothTime = maxf(fadeSeconds * 0.5f, 0.05f);
    music_.bus = AudioBus::Music;
    music_.loop = true;
    music_.active = true;
    if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
}

void SDLPlatform::stopMusic(f32 fadeSeconds)
{
    if (audioDevice_) SDL_LockAudioDevice(audioDevice_);
    const f32 fade = maxf(fadeSeconds, 0.05f);
    if (music_.active) {
        music_.gainTarget = 0.0f;
        music_.fadeOut = fade;
        music_.fadeLength = fade;
    }
    if (musicFading_.active) {
        musicFading_.gainTarget = 0.0f;
    }
    if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
}

void SDLPlatform::setLoopVoice(int slot, const char* id, f32 volume, f32 pitch, f32 pan)
{
    if (slot < 0 || slot >= kMaxLoopVoices) return;
    LoopSlot& loop = loops_[slot];
    const SoundBuffer* buffer = findSound(id);

    if (audioDevice_) SDL_LockAudioDevice(audioDevice_);

    if (!buffer) {
        // Empty id: fade this slot out instead of cutting it. Used when the
        // player leaves the race and when an opponent drops out of range.
        if (loop.current.active) {
            loop.current.gainTarget = 0.0f;
            if (loop.current.fadeOut < 0.0f) {
                loop.current.fadeOut = loop.crossfade;
                loop.current.fadeLength = loop.crossfade;
            }
        }
        if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
        return;
    }

    Voice& voice = loop.current;
    if (voice.buffer != buffer) {
        // Crossfade between engine states. The outgoing loop keeps playing at
        // its old position while it fades; the new one starts silent and ramps
        // in, so the gear change has no seam.
        if (voice.active) {
            loop.fading = voice;
            loop.fading.loop = true;
            loop.fading.gainTarget = 0.0f;
            loop.fading.fadeOut = loop.crossfade;
            loop.fading.fadeLength = loop.crossfade;
        }
        voice.buffer = buffer;
        voice.position = 0.0;
        voice.gain = 0.0f;
        voice.pitch = clampf(pitch, 0.25f, 3.0f);
        voice.lowpass = 0.0f;
    }

    voice.loop = true;
    voice.gainTarget = clampf(volume, 0.0f, 1.0f);
    voice.pitchTarget = clampf(pitch, 0.25f, 3.0f);
    voice.panTarget = clampf(pan, -1.0f, 1.0f);
    voice.fadeOut = -1.0f;
    voice.fadeLength = 0.0f;
    voice.bus = slot == 0 ? AudioBus::Engine
                          : (slot == 1 ? AudioBus::Tire : AudioBus::Opponents);
    voice.smoothTime = slot == 0 ? 0.06f : (slot == 1 ? 0.05f : 0.10f);
    const f32 rate = static_cast<f32>(audioSpec_.freq > 0 ? audioSpec_.freq : 22050);
    // Tyre scrub and distant engines get a gentle low-pass: the recordings are
    // bright, and a rumble reads as contact rather than a scream.
    voice.lowpassCoef = slot == 1 ? onePoleCoef(1900.0f, rate)
                                  : (slot >= 2 ? onePoleCoef(3200.0f, rate) : 1.0f);
    voice.active = true;

    if (audioDevice_) SDL_UnlockAudioDevice(audioDevice_);
}

} // namespace ok
