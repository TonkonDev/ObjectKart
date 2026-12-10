#include "ui/App.h"

#include "core/EnginePack.h"
#include "core/Project.h"
#include "debug/RenderProbe.h"
#include "gfx/GL.h"
#include "platform/PathUtil.h"
#include "ui/Theme.h"

// The editor owns `main` and supplies its own WinMain shim, so SDL must not
// rename the entry point. This keeps a normal command-line entry point while
// the executable is still linked as a windowed app (no console window).
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

const char* kWindowTitle = "ObjectKart SDK";

bool createWindowAndContext(SDL_Window*& window, SDL_GLContext& context, int width, int height,
                            bool hidden)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (hidden) flags |= SDL_WINDOW_HIDDEN;

    window = SDL_CreateWindow(kWindowTitle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width,
                              height, flags);
    if (!window) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return false;
    }
    context = SDL_GL_CreateContext(window);
    if (!context) {
        SDL_Log("SDL_GL_CreateContext failed: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return false;
    }
    SDL_GL_MakeCurrent(window, context);
    SDL_GL_SetSwapInterval(1);
    return true;
}

void shutdownSdl(SDL_Window* window, SDL_GLContext context)
{
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

// Converts an existing character folder into an engine pack, optionally
// installing it into the game's Content folder (see README).
int exportPackCli(const std::string& characterFolder, const std::string& outputFolder,
                  const std::string& packId, const std::string& packName, bool install)
{
    sdk::Project project;
    std::string error;
    if (!project.open(characterFolder, error)) {
        std::fprintf(stderr, "cannot open character: %s\n", error.c_str());
        return 1;
    }
    sdk::EnginePackOptions options;
    options.packId = packId.empty() ? project.character.id + "_pack" : packId;
    options.packName = packName;
    sdk::EnginePackResult result;
    const std::string packDirectory = fsx::join(outputFolder, sdk::sanitizePackId(options.packId));
    if (!project.exportEnginePack(packDirectory, options, result, error)) {
        std::fprintf(stderr, "export failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("pack:  %s\n", result.packDirectory.c_str());
    std::printf("sheet: %s (%d x %d px, %d x %d frames of %d x %d px)\n",
                result.atlasPath.c_str(), result.atlasWidth, result.atlasHeight, result.columns,
                result.rows, result.frameWidth, result.frameHeight);
    if (!result.warning.empty()) std::printf("warning: %s\n", result.warning.c_str());

    if (install) {
        const std::string contentRoot = sdk::findGameContentRoot();
        if (contentRoot.empty()) {
            std::fprintf(stderr, "no game Content folder found next to the editor\n");
            return 1;
        }
        if (!sdk::installEnginePack(result.packDirectory, contentRoot, options.packId, error)) {
            std::fprintf(stderr, "install failed: %s\n", error.c_str());
            return 1;
        }
        std::printf("installed into %s\n"
                    "restart the game to see %s in the racer list\n",
                    fsx::join(fsx::join(contentRoot, "Packs"), sdk::sanitizePackId(options.packId))
                        .c_str(),
                    project.character.name.c_str());
    }
    return 0;
}

} // namespace

int main(int argc, char** argv);

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>

// Rebuilds argv from the wide command line so non-ASCII project paths survive.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    int wideCount = 0;
    LPWSTR* wideArgs = CommandLineToArgvW(GetCommandLineW(), &wideCount);
    std::vector<std::string> storage;
    if (wideArgs) {
        for (int i = 0; i < wideCount; ++i) storage.push_back(fsx::utf8FromWide(wideArgs[i]));
        LocalFree(wideArgs);
    }
    if (storage.empty()) storage.push_back("CharacterSDK.exe");
    std::vector<char*> arguments;
    arguments.reserve(storage.size());
    for (std::string& item : storage) arguments.push_back(&item[0]);
    return main(static_cast<int>(arguments.size()), arguments.data());
}
#endif

int main(int argc, char** argv)
{
    if (argc >= 6 && std::string(argv[1]) == "--render-preview") {
        const float azimuth = argc >= 7 ? static_cast<float>(std::atof(argv[6])) : -1.0f;
        return sdk::runRenderProbe(argv[2], std::atoi(argv[3]), std::atoi(argv[4]), argv[5], azimuth);
    }
    if (argc >= 5 && std::string(argv[1]) == "--render-kart-ui") {
        return sdk::runKartUiProbe(argv[2], argv[3], argv[4]);
    }
    if (argc >= 4 && std::string(argv[1]) == "--render-ui") {
        const int tab = argc >= 5 ? std::atoi(argv[4]) : 0;
        return sdk::runUiProbe(argv[2], argv[3], tab);
    }
    if (argc >= 4 && std::string(argv[1]) == "--export-pack") {
        const std::string packId = argc >= 5 ? argv[4] : std::string();
        const std::string packName = argc >= 6 ? argv[5] : std::string();
        const bool install = argc >= 7 && std::string(argv[6]) == "--install";
        return exportPackCli(argv[2], argv[3], packId, packName, install);
    }

    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    if (!createWindowAndContext(window, context, 1440, 860, false)) return 1;

    if (!sdkgl::load(reinterpret_cast<void* (*)(const char*)>(SDL_GL_GetProcAddress))) {
        SDL_Log("Could not load the required OpenGL 3.3 functions.");
        shutdownSdl(window, context);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // layout is fixed by the editor, not by user state
    sdk::applyTheme();
    sdk::loadFonts(io);

    ImGui_ImplSDL2_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 330");

    sdk::App app;
    std::string error;
    if (!app.init(window, error)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kWindowTitle, error.c_str(), window);
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        shutdownSdl(window, context);
        return 1;
    }

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            app.handleEvent(event);
            if (event.type == SDL_QUIT) app.requestQuit();
        }
        if (app.shouldQuit()) break;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        app.frame();

        ImGui::Render();

        int drawableWidth = 0;
        int drawableHeight = 0;
        SDL_GL_GetDrawableSize(window, &drawableWidth, &drawableHeight);
        glViewport(0, 0, drawableWidth, drawableHeight);
        glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }

    app.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    shutdownSdl(window, context);
    return 0;
}
