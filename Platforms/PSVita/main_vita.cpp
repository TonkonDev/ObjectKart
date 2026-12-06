#include "SDLSoftwareRenderer.h"
#include "Core/Log.h"
#include "Game/GameApp.h"
#include "Rendering/Renderer.h"
#include "SDLPlatform.h"
#include "UI/UiRenderer.h"

#include <cstdio>
#include <memory>

int main(int, char**)
{
    ok::log::info("Vita boot: platform init");

    ok::SDLPlatform platform;
    ok::PlatformConfig config;
    config.title = "ObjectKart";
    config.width = 960;
    config.height = 544;
    config.vsync = false;
    config.contentRoot = "app0:/Content";

    if (!platform.init(config)) {
        std::printf("failed to initialize the Vita platform\n");
        platform.shutdown();
        return 1;
    }

    ok::SDLSoftwareRenderer renderer;
    if (!renderer.init(platform.nativeWindow(), platform.windowWidth(),
                       platform.windowHeight())) {
        std::printf("failed to initialize the Vita renderer: %s\n", SDL_GetError());
        platform.showError("Failed to initialize the Vita renderer.");
        platform.shutdown();
        return 2;
    }

    std::unique_ptr<ok::GameApp> game(new ok::GameApp());
    if (!game->init(platform, renderer)) {
        platform.showError("Failed to initialize ObjectKart. Content missing?");
        renderer.shutdown();
        platform.shutdown();
        return 3;
    }
    ok::log::info("Vita boot: game initialized");

    const ok::f64 frameTime = 1.0 / 60.0;
    ok::f64 previous = platform.timeSeconds();
    bool firstFrame = true;
    while (platform.pumpEvents()) {
        const ok::f64 now = platform.timeSeconds();
        ok::f64 delta = now - previous;
        previous = now;
        if (delta < 0.0) delta = 0.0;
        if (delta > 0.1) delta = 0.1;

        game->update(static_cast<ok::f32>(delta));
        game->render();
        platform.present();

        game->updateAudioLoading();

        if (firstFrame) {
            ok::log::info("Vita boot: first frame presented");
            firstFrame = false;
        }

        if (game->quitRequested()) break;

        const ok::f64 frameEnd = platform.timeSeconds();
        const ok::f64 remaining = frameTime - (frameEnd - now);
        if (remaining > 0.0) platform.delay(remaining);
    }

    game->shutdown();
    renderer.shutdown();
    platform.shutdown();
    return 0;
}