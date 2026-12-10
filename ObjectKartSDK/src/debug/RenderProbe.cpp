#include "debug/RenderProbe.h"

#include "assets/PngWrite.h"
#include "core/Character.h"
#include "core/Project.h"
#include "gfx/GL.h"
#include "gfx/Preview3D.h"
#include "gfx/TextureCache.h"
#include "platform/PathUtil.h"
#include "ui/App.h"
#include "ui/Theme.h"

#include <SDL.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"


#include <cmath>
#include <cstdio>
#include <vector>

namespace sdk {
namespace {

// Writes an OpenGL bottom-up RGBA buffer as a top-down PNG.
bool writePngFlipped(int width, int height, const std::vector<unsigned char>& pixels,
                     const std::string& path, std::string& error)
{
    std::vector<unsigned char> flipped(pixels.size());
    for (int y = 0; y < height; ++y) {
        const unsigned char* source = pixels.data() + static_cast<size_t>(height - 1 - y) * width * 4;
        unsigned char* target = flipped.data() + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x < width * 4; ++x) target[x] = source[x];
    }
    std::string bytes;
    if (!encodePngRGBA(flipped.data(), width, height, bytes, error)) return false;
    return fsx::writeTextFile(path, bytes, error);
}

} // namespace

int runRenderProbe(const std::string& characterFolder, int emotion, int direction,
                   const std::string& outputPath, float azimuthOverride)
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    SDL_Window* window = SDL_CreateWindow("probe", 0, 0, 900, 620,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!window) {
        std::fprintf(stderr, "window failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (!context) {
        std::fprintf(stderr, "GL context failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(window, context);
    if (!sdkgl::load(reinterpret_cast<void* (*)(const char*)>(SDL_GL_GetProcAddress))) {
        std::fprintf(stderr, "GL loader failed\n");
        return 1;
    }

    Project project;
    std::string error;
    if (!project.open(characterFolder, error)) {
        std::fprintf(stderr, "open failed: %s\n", error.c_str());
        return 1;
    }

    const int width = 900;
    const int height = 620;

    Preview3D preview;
    if (!preview.init(error)) {
        std::fprintf(stderr, "preview init failed: %s\n", error.c_str());
        return 1;
    }

    TextureCache textures;
    const Emotion emo = static_cast<Emotion>(emotion);
    const SpriteSlot& slot = project.character.slot(emo, direction);

    BillboardDraw billboard;
    billboard.height = 1.9f;
    billboard.pivotU = pivotU(project.character, slot);
    billboard.pivotV = pivotV(project.character, slot);
    if (slot.hasSprite()) {
        const TextureCache::Entry& entry = textures.get(project.slotAbsolutePath(emo, direction));
        billboard.texture = entry.texture;
        if (entry.height > 0) {
            billboard.aspect = static_cast<float>(entry.width) / static_cast<float>(entry.height);
        }
        std::printf("sprite: %s  texture=%u  %dx%d\n", slot.relativePath.c_str(), entry.texture,
                    entry.width, entry.height);
    } else {
        std::printf("sprite: (empty)\n");
    }

    PreviewCamera camera;
    camera.azimuthDegrees = azimuthOverride >= 0.0f ? azimuthOverride
                                                    : static_cast<float>(direction) * 22.5f;
    camera.elevationDegrees = 16.0f;
    camera.distance = 4.6f;

    preview.render(width, height, camera, billboard, true, true, false, true);
    glFinish();

    // The preview draws into its own framebuffer, so pull the colour texture
    // back directly instead of reading the (unused) window surface.
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
    glBindTexture(GL_TEXTURE_2D, preview.colorTexture());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    if (!writePngFlipped(width, height, pixels, outputPath, error)) {
        std::fprintf(stderr, "PNG write failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("wrote %s\n", outputPath.c_str());

    textures.clear();
    preview.shutdown();
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

int runUiProbeInternal(const std::string& characterFolder, const std::string& outputPath, int tab,
                       const std::string& kartPath)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    const int width = 1440;
    const int height = 860;
    SDL_Window* window = SDL_CreateWindow("ui probe", 0, 0, width, height,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!window) {
        std::fprintf(stderr, "window failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (!context) {
        std::fprintf(stderr, "GL context failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(window, context);
    if (!sdkgl::load(reinterpret_cast<void* (*)(const char*)>(SDL_GL_GetProcAddress))) {
        std::fprintf(stderr, "GL loader failed\n");
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    applyTheme();
    loadFonts(io);
    ImGui_ImplSDL2_InitForOpenGL(window, context);
    ImGui_ImplOpenGL3_Init("#version 330");

    App app;
    std::string error;
    if (!app.init(window, error)) {
        std::fprintf(stderr, "editor init failed: %s\n", error.c_str());
        return 1;
    }
    if (!characterFolder.empty() && characterFolder != "-") {
        if (!app.loadProject(characterFolder, error)) {
            std::fprintf(stderr, "cannot open character: %s\n", error.c_str());
            return 1;
        }
    }
    app.selectRightTab(tab);
    if (!kartPath.empty()) app.openKartEditorForProbe(kartPath);

    GLuint framebuffer = 0;
    GLuint color = 0;
    GLuint depth = 0;
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    // A few frames so layout, tab selection and the preview settle.
    for (int frame = 0; frame < 4; ++frame) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        app.frame();
        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glViewport(0, 0, width, height);
        glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    const bool wrote = writePngFlipped(width, height, pixels, outputPath, error);
    if (!wrote) std::fprintf(stderr, "PNG write failed: %s\n", error.c_str());
    else std::printf("wrote %s\n", outputPath.c_str());

    app.shutdown();
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &color);
    glDeleteRenderbuffers(1, &depth);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return wrote ? 0 : 1;
}

int runUiProbe(const std::string& characterFolder, const std::string& outputPath, int tab)
{
    return runUiProbeInternal(characterFolder, outputPath, tab, std::string());
}

int runKartUiProbe(const std::string& kartPath, const std::string& characterFolder,
                   const std::string& outputPath)
{
    return runUiProbeInternal(characterFolder, outputPath, 0, kartPath);
}

} // namespace sdk
