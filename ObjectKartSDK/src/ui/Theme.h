#pragma once

struct ImGuiIO;

namespace sdk {

// Dark editor theme shared by the app and the offscreen UI probe.
void applyTheme();

// Loads a font with Cyrillic coverage when one is available, otherwise the
// built-in ImGui font.
void loadFonts(ImGuiIO& io);

} // namespace sdk
