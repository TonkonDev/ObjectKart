#include "Platform/Platform.h"

namespace ok {

const char* platformKindName(PlatformKind kind)
{
    switch (kind) {
    case PlatformKind::PC: return "PC";
    case PlatformKind::Nintendo3DSOriginal: return "3DS_ORIGINAL";
    case PlatformKind::Nintendo3DSNew: return "3DS_NEW";
    }
    return "unknown";
}

const char* inputDeviceKindName(InputDeviceKind kind)
{
    switch (kind) {
    case InputDeviceKind::Keyboard: return "KEYBOARD";
    case InputDeviceKind::Generic: return "GAMEPAD";
    case InputDeviceKind::Xbox: return "XBOX";
    case InputDeviceKind::PlayStation: return "PLAYSTATION";
    case InputDeviceKind::Nintendo: return "NINTENDO";
    }
    return "KEYBOARD";
}

const char* inputPresetName(InputPreset preset)
{
    switch (preset) {
    case InputPreset::MarioKart: return "MARIO KART";
    case InputPreset::Triggers: return "TRIGGERS";
    }
    return "MARIO KART";
}

const char* inputGlyphLabel(InputDeviceKind kind, InputGlyph glyph, InputPreset preset)
{
    // All labels are data: the UI never decides which button a pad has.
    // Trigger layout uses shoulder/trigger labels; Mario Kart layout uses face
    // buttons for accelerate/brake.
    if (preset == InputPreset::Triggers) {
        switch (kind) {
        case InputDeviceKind::Xbox:
            switch (glyph) {
            case InputGlyph::Accelerate: return "RT";
            case InputGlyph::Brake: return "LT";
            case InputGlyph::Drift: return "RB";
            case InputGlyph::Item: return "LB";
            case InputGlyph::LookBehind: return "R3";
            case InputGlyph::Pause: return "MENU";
            case InputGlyph::Confirm: return "A";
            case InputGlyph::Cancel: return "B";
            case InputGlyph::Debug: return "Y";
            case InputGlyph::Restart: return "X";
            }
            break;
        case InputDeviceKind::PlayStation:
            switch (glyph) {
            case InputGlyph::Accelerate: return "R2";
            case InputGlyph::Brake: return "L2";
            case InputGlyph::Drift: return "R1";
            case InputGlyph::Item: return "L1";
            case InputGlyph::LookBehind: return "R3";
            case InputGlyph::Pause: return "OPTIONS";
            case InputGlyph::Confirm: return "CROSS";
            case InputGlyph::Cancel: return "CIRCLE";
            case InputGlyph::Debug: return "TRIANGLE";
            case InputGlyph::Restart: return "SQUARE";
            }
            break;
        case InputDeviceKind::Nintendo:
            switch (glyph) {
            case InputGlyph::Accelerate: return "ZR";
            case InputGlyph::Brake: return "ZL";
            case InputGlyph::Drift: return "R";
            case InputGlyph::Item: return "L";
            case InputGlyph::LookBehind: return "R-STICK";
            case InputGlyph::Pause: return "+";
            case InputGlyph::Confirm: return "A";
            case InputGlyph::Cancel: return "B";
            case InputGlyph::Debug: return "X";
            case InputGlyph::Restart: return "Y";
            }
            break;
        case InputDeviceKind::Generic:
            switch (glyph) {
            case InputGlyph::Accelerate: return "RT";
            case InputGlyph::Brake: return "LT";
            case InputGlyph::Drift: return "RB";
            case InputGlyph::Item: return "LB";
            case InputGlyph::LookBehind: return "R3";
            case InputGlyph::Pause: return "START";
            case InputGlyph::Confirm: return "A";
            case InputGlyph::Cancel: return "B";
            case InputGlyph::Debug: return "Y";
            case InputGlyph::Restart: return "X";
            }
            break;
        case InputDeviceKind::Keyboard:
            break;
        }
    }
    switch (kind) {
    case InputDeviceKind::Keyboard:
        switch (glyph) {
        case InputGlyph::Accelerate: return "W";
        case InputGlyph::Brake: return "S";
        case InputGlyph::Drift: return "SPACE";
        case InputGlyph::Item: return "LSHIFT";
        case InputGlyph::LookBehind: return "X";
        case InputGlyph::Pause: return "ESC";
        case InputGlyph::Confirm: return "ENTER";
        case InputGlyph::Cancel: return "ESC";
        case InputGlyph::Debug: return "F1";
        case InputGlyph::Restart: return "R";
        }
        break;
    case InputDeviceKind::Xbox:
        switch (glyph) {
        case InputGlyph::Accelerate: return "A";
        case InputGlyph::Brake: return "B";
        case InputGlyph::Drift: return "RB";
        case InputGlyph::Item: return "LB";
        case InputGlyph::LookBehind: return "R3";
        case InputGlyph::Pause: return "MENU";
        case InputGlyph::Confirm: return "A";
        case InputGlyph::Cancel: return "B";
        case InputGlyph::Debug: return "Y";
        case InputGlyph::Restart: return "X";
        }
        break;
    case InputDeviceKind::PlayStation:
        switch (glyph) {
        case InputGlyph::Accelerate: return "CROSS";
        case InputGlyph::Brake: return "CIRCLE";
        case InputGlyph::Drift: return "R1";
        case InputGlyph::Item: return "L1";
        case InputGlyph::LookBehind: return "R3";
        case InputGlyph::Pause: return "OPTIONS";
        case InputGlyph::Confirm: return "CROSS";
        case InputGlyph::Cancel: return "CIRCLE";
        case InputGlyph::Debug: return "TRIANGLE";
        case InputGlyph::Restart: return "SQUARE";
        }
        break;
    case InputDeviceKind::Nintendo:
        switch (glyph) {
        case InputGlyph::Accelerate: return "A";
        case InputGlyph::Brake: return "B";
        case InputGlyph::Drift: return "R";
        case InputGlyph::Item: return "L";
        case InputGlyph::LookBehind: return "R-STICK";
        case InputGlyph::Pause: return "+";
        case InputGlyph::Confirm: return "A";
        case InputGlyph::Cancel: return "B";
        case InputGlyph::Debug: return "X";
        case InputGlyph::Restart: return "Y";
        }
        break;
    case InputDeviceKind::Generic:
        switch (glyph) {
        case InputGlyph::Accelerate: return "A";
        case InputGlyph::Brake: return "B";
        case InputGlyph::Drift: return "RB";
        case InputGlyph::Item: return "LB";
        case InputGlyph::LookBehind: return "R3";
        case InputGlyph::Pause: return "START";
        case InputGlyph::Confirm: return "A";
        case InputGlyph::Cancel: return "B";
        case InputGlyph::Debug: return "Y";
        case InputGlyph::Restart: return "X";
        }
        break;
    }
    return "?";
}

RendererProfile profileFor(PlatformKind kind)
{
    RendererProfile profile;
    switch (kind) {
    case PlatformKind::PC:
        profile.name = "PC";
        profile.maxTextureSize = 8192;
        profile.maxVerticesPerMesh = 2000000;
        profile.supportsBakedLighting = true;
        profile.supportsStereoscopic3D = false;
        profile.targetFrameMs = 16.67f;
        break;
    case PlatformKind::Nintendo3DSOriginal:
        profile.name = "3DS_ORIGINAL";
        profile.maxTextureSize = 1024;
        profile.maxVerticesPerMesh = 30000;
        profile.supportsBakedLighting = true;
        profile.supportsStereoscopic3D = false;
        profile.targetFrameMs = 33.33f;
        break;
    case PlatformKind::Nintendo3DSNew:
        profile.name = "3DS_NEW";
        profile.maxTextureSize = 2048;
        profile.maxVerticesPerMesh = 45000;
        profile.supportsBakedLighting = true;
        profile.supportsStereoscopic3D = true;
        profile.targetFrameMs = 33.33f;
        break;
    }
    return profile;
}

} // namespace ok
