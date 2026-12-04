#include "Citro3DRenderer.h"
#include "Core/Log.h"
#include "Game/GameApp.h"
#include "Rendering/Renderer.h"
#include "SDLPlatform.h"
#include "UI/UiRenderer.h"

#include <cstdio>
#include <memory>

namespace {

void drawBootScreen(ok::Renderer& renderer, const char* status, int step)
{
    ok::UiRenderer boot;
    std::string error;
    if (!boot.init(renderer, error)) return;

    renderer.beginFrame(ok::Color(0.035f, 0.055f, 0.10f, 1.0f));
    boot.begin(renderer, renderer.width(), renderer.height());
    boot.textCentered(static_cast<ok::f32>(renderer.width()) * 0.5f, 62.0f, 3.2f,
                      ok::Color(1.0f, 1.0f, 1.0f), "OBJECTKART");
    boot.textCentered(static_cast<ok::f32>(renderer.width()) * 0.5f, 100.0f, 1.4f,
                      ok::Color(0.65f, 0.75f, 0.9f), status);
    boot.rect(70.0f, 152.0f, 260.0f, 8.0f, ok::Color(0.10f, 0.14f, 0.22f, 1.0f));
    boot.rect(70.0f, 152.0f, 260.0f * static_cast<ok::f32>(step) / 3.0f, 8.0f,
              ok::Color(0.95f, 0.62f, 0.18f, 1.0f));
    boot.end(renderer);
    renderer.endFrame();
    boot.shutdown(renderer);
}

} // namespace

int main(int, char**)
{
    ok::log::info("3DS boot: platform init");

    ok::SDLPlatform platform;
    ok::PlatformConfig config;
    config.title = "ObjectKart";
    config.width = 400;
    config.height = 240;
    config.vsync = false;
    // The 3DSX embeds Content/ through ROMFS; libctru maps it at romfs:/.
    config.contentRoot = "romfs:/";

    if (!platform.init(config)) {
        std::printf("failed to initialize the 3DS platform\n");
        platform.shutdown();
        return 1;
    }

    ok::Citro3DRenderer renderer;
    if (!renderer.init(platform.nativeWindow(), platform.windowWidth(),
                       platform.windowHeight())) {
        std::printf("failed to initialize the 3DS renderer: %s\n", SDL_GetError());
        platform.showError("Failed to initialize the 3DS renderer.");
        platform.shutdown();
        return 2;
    }

    // Put something on the top screen before content and audio work starts.
    // If the game still appears to hang, the last status line identifies the
    // stage; sdmc:/objectkart.log has the same markers.
    drawBootScreen(renderer, "LOADING CONTENT", 1);

    // GameApp is ~60 KB. The 3DS main-thread stack is smaller than that, so a
    // stack local crashes at the first stack-frame write. Keep it on the heap.
    std::unique_ptr<ok::GameApp> game(new ok::GameApp());
    if (!game->init(platform, renderer)) {
        drawBootScreen(renderer, "INITIALIZATION FAILED", 0);
        platform.showError("Failed to initialize ObjectKart. Content missing from ROMFS?");
        renderer.shutdown();
        platform.shutdown();
        return 3;
    }
    ok::log::info("3DS boot: game initialized");
    game->startRaceForTest(); // DEBUG: boot straight into a race

    // Audio is opened and its recorded samples are converted after the menu
    // is already visible, so the DSP/decoder cannot hold the boot screen.
    drawBootScreen(renderer, "STARTING AUDIO", 2);
    const bool audioReady = platform.initAudio();
    ok::log::info(audioReady ? "3DS boot: audio ready" : "3DS boot: audio unavailable");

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

        // Load one recorded sound per frame; the menu stays responsive while
        // the large engine/tyre WAVs are converted.
        game->updateAudioLoading();

        if (firstFrame) {
            ok::log::info("3DS boot: first frame presented");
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
