#pragma once

// Bridge between the page's on-screen controls and the platform input layer.
// The web build's shell.html calls ok_touch_button() for every button press and
// release; SDLPlatform merges the resulting state into InputState next to the
// keyboard and gamepad state, so gameplay never learns about touch screens.
namespace ok {
namespace web {

struct TouchState {
    bool accel = false;
    bool brake = false;
    bool left = false;
    // Analog steering from the on-screen stick, -1 (full left) .. 1 (right).
    float steer = 0.0f;
    bool right = false;
    bool drift = false;
    bool item = false;
    bool pause = false;
    bool confirm = false;
    bool back = false;
    bool up = false;
    bool down = false;
};

TouchState& touchState();

} // namespace web
} // namespace ok