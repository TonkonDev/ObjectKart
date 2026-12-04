#pragma once

#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// Minimal immediate-mode UI: solid rects plus a generated 5x7 bitmap font.
// Coordinates are pixels with the origin at the top-left, independent of the
// rendering backend.
class UiRenderer {
public:
    bool init(Renderer& renderer, std::string& error);
    void shutdown(Renderer& renderer);

    void begin(Renderer& renderer, int screenWidth, int screenHeight);
    void end(Renderer& renderer);

    void rect(f32 x, f32 y, f32 w, f32 h, const Color& color);
    void border(f32 x, f32 y, f32 w, f32 h, f32 thickness, const Color& color);
    void text(f32 x, f32 y, f32 scale, const Color& color, const std::string& text);
    void textCentered(f32 centerX, f32 y, f32 scale, const Color& color, const std::string& text);
    f32 textWidth(const std::string& text, f32 scale) const;

    int screenWidth() const { return screenWidth_; }
    int screenHeight() const { return screenHeight_; }

private:
    TextureHandle font_ = kInvalidTexture;
    Renderer* renderer_ = nullptr;
    int screenWidth_ = 0;
    int screenHeight_ = 0;
};

} // namespace ok
