#include <emscripten/emscripten.h>

#include "Game/GameApp.h"
#include "GLRenderer.h"
#include "SDLPlatform.h"
#include "WebInput.h"

#include <cstdio>

// The browser owns the frame clock: main only stages the game and hands a frame
// callback to Emscripten's requestAnimationFrame loop.
namespace {

ok::SDLPlatform gPlatform;
ok::GLRenderer gRenderer;
ok::GameApp gGame;
ok::f64 gPreviousTime = 0.0;

void frame()
{
    if (!gPlatform.pumpEvents() || gGame.quitRequested()) {
        emscripten_cancel_main_loop();
        return;
    }

    const ok::f64 now = gPlatform.timeSeconds();
    ok::f64 delta = now - gPreviousTime;
    gPreviousTime = now;
    if (delta < 0.0) delta = 0.0;
    // A backgrounded tab returns a huge delta; clamp like the PC loop does.
    if (delta > 0.1) delta = 0.1;

    gGame.update(static_cast<ok::f32>(delta));
    gGame.render();
    gPlatform.present();
}

} // namespace

namespace ok {
namespace web {

TouchState& touchState()
{
    static TouchState state;
    return state;
}

} // namespace web
} // namespace ok

extern "C" {

// Button ids match the data-btn attributes in Platforms/Web/shell.html.
EMSCRIPTEN_KEEPALIVE void ok_touch_button(int id, int down)
{
    ok::web::TouchState& touch = ok::web::touchState();
    const bool pressed = down != 0;
    switch (id) {
    // A / B double as menu confirm and back, matching the keyboard layout where
    // the accelerate key also confirms.
    case 0: touch.accel = touch.confirm = pressed; break;
    case 1: touch.brake = touch.back = pressed; break;
    case 2: touch.left = pressed; break;
    case 3: touch.right = pressed; break;
    case 4: touch.drift = pressed; break;
    case 5: touch.item = pressed; break;
    case 6: touch.pause = pressed; break;
    case 9: touch.up = pressed; break;
    case 10: touch.down = pressed; break;
    default: break;
    }
}

// Analog steering from the on-screen stick, -1 (full left) .. 1 (full right).
EMSCRIPTEN_KEEPALIVE void ok_touch_steer(float value)
{
    ok::web::touchState().steer = value;
}

// Drops every held touch button, e.g. when the page loses focus mid-press.
EMSCRIPTEN_KEEPALIVE void ok_touch_clear()
{
    ok::web::touchState() = ok::web::TouchState();
}

} // extern "C"

int main()
{
    ok::PlatformConfig config;
    config.title = "ObjectKart";
    config.width = 1280;
    config.height = 720;
    config.vsync = true;
    config.contentRoot = "Content";

    if (!gPlatform.init(config)) {
        std::fprintf(stderr, "failed to initialize the platform layer\n");
        return 1;
    }

    if (!gRenderer.init(gPlatform.nativeWindow(), gPlatform.windowWidth(),
                        gPlatform.windowHeight())) {
        gPlatform.showError("Failed to initialize the WebGL renderer.");
        return 1;
    }

    if (!gGame.init(gPlatform, gRenderer)) {
        gPlatform.showError("Failed to initialize the game.");
        return 1;
    }

    gPreviousTime = gPlatform.timeSeconds();
    emscripten_set_main_loop(frame, 0, 1);
    return 0;
}