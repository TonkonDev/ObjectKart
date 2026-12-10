#pragma once

#include <string>

namespace sdk {

// Headless verification helper: renders the billboard preview into a PNG so the
// scene can be inspected without opening the editor.
//
//   CharacterSDK.exe --render-preview <characterFolder> <emotion 0-3>
//                    <direction 0-15> <out.png> [azimuthOverride]
int runRenderProbe(const std::string& characterFolder, int emotion, int direction,
                   const std::string& outputPath, float azimuthOverride);

// Renders the whole editor window offscreen into a PNG. `characterFolder` may
// be "-" to capture the empty state. `tab` selects the right panel tab
// (0 = Sprite, 1 = Personality & AI).
//
//   CharacterSDK.exe --render-ui <characterFolder|-> <out.png> [tab]
int runUiProbe(const std::string& characterFolder, const std::string& outputPath, int tab);

// Renders the whole editor with the Kart Editor window open.
//
//   CharacterSDK.exe --render-kart-ui <kartJson> <characterFolder|-> <out.png>
int runKartUiProbe(const std::string& kartPath, const std::string& characterFolder,
                   const std::string& outputPath);

} // namespace sdk
