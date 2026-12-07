#include "core/EnginePack.h"

#include "assets/ImageIO.h"
#include "assets/PngWrite.h"
#include "platform/PathUtil.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sdk {
namespace {

constexpr int kMaxAtlasWidth = 8192;
constexpr int kMaxAtlasHeight = 8192;
// Above this a single sheet is bigger than most usable texture budgets and the
// export still succeeds, but the user is warned.
constexpr long long kLargeSheetPixels = 16ll * 1024 * 1024;

// Keeps exported JSON readable instead of dumping float noise like 1.1499999.
double roundTo3(float value)
{
    return std::round(static_cast<double>(value) * 1000.0) / 1000.0;
}

std::string identifierFrom(const std::string& text, const char* fallback)
{
    std::string out;
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) != 0) {
            out.push_back(static_cast<char>(std::tolower(u)));
        } else if (c == ' ' || c == '.' || c == '_' || c == '-') {
            out.push_back('_');
        }
    }
    std::string collapsed;
    for (char c : out) {
        if (c == '_' && (collapsed.empty() || collapsed.back() == '_')) continue;
        collapsed.push_back(c);
    }
    while (!collapsed.empty() && collapsed.back() == '_') collapsed.pop_back();
    if (collapsed.empty()) return std::string(fallback);
    if (std::isdigit(static_cast<unsigned char>(collapsed.front())) != 0) {
        return std::string(fallback) + "_" + collapsed;
    }
    return collapsed;
}

struct PackedCell {
    int emotion = 0;
    int direction = 0;
    ImageData image;
    int index = -1;
};

void blitCell(std::vector<unsigned char>& atlas, int atlasWidth, int atlasHeight, int originX,
              int originY, const ImageData& image)
{
    for (int row = 0; row < image.height; ++row) {
        const int destY = originY + row;
        if (destY < 0 || destY >= atlasHeight) continue;
        for (int column = 0; column < image.width; ++column) {
            const int destX = originX + column;
            if (destX < 0 || destX >= atlasWidth) continue;
            const size_t source = (static_cast<size_t>(row) * static_cast<size_t>(image.width) +
                                   static_cast<size_t>(column)) * 4u;
            const size_t destination =
                (static_cast<size_t>(destY) * static_cast<size_t>(atlasWidth) +
                 static_cast<size_t>(destX)) * 4u;
            for (int channel = 0; channel < 4; ++channel) {
                atlas[destination + static_cast<size_t>(channel)] =
                    image.rgba[source + static_cast<size_t>(channel)];
            }
        }
    }
}

// The engine needs one frame per view direction, so a missing direction reuses the
// nearest sprite the emotion actually has instead of costing sheet space.
int nearestFrame(const int indexBySlot[kEmotionCount][kDirectionCount], int emotion, int direction)
{
    for (int radius = 0; radius <= kDirectionCount / 2; ++radius) {
        const int before = (direction - radius + kDirectionCount) % kDirectionCount;
        if (indexBySlot[emotion][before] >= 0) return indexBySlot[emotion][before];
        const int after = (direction + radius) % kDirectionCount;
        if (indexBySlot[emotion][after] >= 0) return indexBySlot[emotion][after];
    }
    return -1;
}

bool copyDirectory(const std::string& from, const std::string& to, std::string& error);

bool copyDirectory(const std::string& from, const std::string& to, std::string& error)
{
    if (!fsx::createDirectories(to)) {
        error = "Could not create " + to + ".";
        return false;
    }
    std::vector<fsx::DirItem> items;
    std::string listError;
    if (!fsx::listDirectory(from, items, listError)) {
        error = listError.empty() ? ("Could not list " + from + ".") : listError;
        return false;
    }
    for (const fsx::DirItem& item : items) {
        const std::string source = fsx::join(from, item.name);
        const std::string destination = fsx::join(to, item.name);
        if (item.isDirectory) {
            if (!copyDirectory(source, destination, error)) return false;
        } else if (!fsx::copyFile(source, destination, true)) {
            error = "Could not copy " + item.name + ".";
            return false;
        }
    }
    return true;
}

} // namespace

bool chooseGrid(int cellCount, int frameWidth, int frameHeight, int maxAtlasWidth, int& columns,
                int& rows, std::string& warning)
{
    const int maxColumns =
        std::max(1, std::min(maxAtlasWidth / std::max(1, frameWidth), cellCount));
    columns = 0;
    rows = 0;
    for (int candidate = std::min(kDirectionCount, cellCount); candidate >= 1; --candidate) {
        if (candidate > maxColumns) continue;
        const int candidateRows = (cellCount + candidate - 1) / candidate;
        if (candidateRows * frameHeight > kMaxAtlasHeight) continue;
        columns = candidate;
        rows = candidateRows;
        break;
    }
    if (columns == 0) return false;

    const long long pixels =
        static_cast<long long>(columns) * frameWidth * rows * frameHeight;
    if (pixels > kLargeSheetPixels) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "The sheet is %d x %d px (%.0f MB in memory). Many GPUs cannot upload a "
                      "texture this large; smaller source images are safer.",
                      columns * frameWidth, rows * frameHeight,
                      static_cast<double>(pixels) * 4.0 / (1024.0 * 1024.0));
        warning = buffer;
    }
    return true;
}

std::string sanitizePackId(const std::string& text)
{
    return identifierFrom(text, "pack");
}

std::string sanitizeCharacterId(const std::string& text)
{
    return identifierFrom(text, "character");
}

AtlasPlan planAtlasLayout(const Character& character, int maxAtlasWidth)
{
    AtlasPlan plan;
    int frameWidth = 0;
    int frameHeight = 0;
    int mismatchedSizes = 0;
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& slot = character.slot(static_cast<Emotion>(e), d);
            if (!slot.hasSprite()) continue;
            ++plan.cellCount;
            frameWidth = std::max(frameWidth, slot.sourceWidth);
            frameHeight = std::max(frameHeight, slot.sourceHeight);
        }
    }
    if (plan.cellCount == 0) return plan;
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& slot = character.slot(static_cast<Emotion>(e), d);
            if (!slot.hasSprite()) continue;
            if (slot.sourceWidth != frameWidth || slot.sourceHeight != frameHeight) ++mismatchedSizes;
        }
    }

    frameWidth = std::max(1, frameWidth);
    frameHeight = std::max(1, frameHeight);
    if (!chooseGrid(plan.cellCount, frameWidth, frameHeight, maxAtlasWidth, plan.columns, plan.rows,
                    plan.warning)) {
        plan.columns = 0;
        plan.rows = 0;
        return plan;
    }
    if (mismatchedSizes > 0) {
        if (!plan.warning.empty()) plan.warning += "; ";
        plan.warning += std::to_string(mismatchedSizes) +
                        " sprite(s) are not the frame size; the pack scales them so every "
                        "direction keeps the authored height";
    }
    plan.frameWidth = frameWidth;
    plan.frameHeight = frameHeight;
    plan.atlasWidth = plan.columns * frameWidth;
    plan.atlasHeight = plan.rows * frameHeight;
    return plan;
}

bool writeEnginePack(const Character& character, const std::string& sourceRoot,
                     const std::string& packDirectory, const EnginePackOptions& options,
                     EnginePackResult& result, std::string& error)
{
    result = EnginePackResult();
    if (sourceRoot.empty()) {
        error = "The character has no project folder yet.";
        return false;
    }
    if (packDirectory.empty()) {
        error = "Choose where to write the pack.";
        return false;
    }

    std::vector<PackedCell> cells;
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            const SpriteSlot& slot = character.slot(static_cast<Emotion>(e), d);
            if (!slot.hasSprite()) continue;
            PackedCell cell;
            cell.emotion = e;
            cell.direction = d;
            std::string loadError;
            if (!loadImageRGBA(fsx::join(sourceRoot, slot.relativePath), cell.image, loadError)) {
                error = std::string(emotionDisplayName(static_cast<Emotion>(e))) + " / " +
                        directionInfo(d).name + ": " + loadError;
                return false;
            }
            cells.push_back(std::move(cell));
        }
    }
    if (cells.empty()) {
        error = "Import at least one sprite before exporting.";
        return false;
    }

    int frameWidth = 0;
    int frameHeight = 0;
    for (const PackedCell& cell : cells) {
        frameWidth = std::max(frameWidth, cell.image.width);
        frameHeight = std::max(frameHeight, cell.image.height);
    }
    int columns = 0;
    int rows = 0;
    std::string sheetWarning;
    if (!chooseGrid(static_cast<int>(cells.size()), frameWidth, frameHeight, kMaxAtlasWidth, columns,
                    rows, sheetWarning)) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "Each frame is %d x %d px, so %d sprites cannot fit in a %d x %d px sheet. "
                      "Reduce the source image size before exporting.",
                      frameWidth, frameHeight, static_cast<int>(cells.size()), kMaxAtlasWidth,
                      kMaxAtlasHeight);
        error = buffer;
        return false;
    }
    const int atlasWidth = columns * frameWidth;
    const int atlasHeight = rows * frameHeight;

    // Sprites smaller than the frame are packed at their native pixel size (no
    // resampling), so a direction authored at 125 px would occupy a fraction of
    // its cell. Record a per-cell draw scale instead: the engine multiplies the
    // billboard by it, so the drawn size follows the authored height and never
    // the image's pixel resolution.
    std::vector<float> frameScale(static_cast<size_t>(columns) * static_cast<size_t>(rows), 1.0f);
    int rescaledFrames = 0;
    for (const PackedCell& cell : cells) {
        if (cell.image.height <= 0) continue;
        if (cell.image.height == frameHeight && cell.image.width == frameWidth) continue;
        ++rescaledFrames;
    }

    std::vector<unsigned char> atlas(static_cast<size_t>(atlasWidth) * atlasHeight * 4u, 0);
    int indexBySlot[kEmotionCount][kDirectionCount];
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) indexBySlot[e][d] = -1;
    }
    for (size_t i = 0; i < cells.size(); ++i) {
        PackedCell& cell = cells[i];
        cell.index = static_cast<int>(i);
        indexBySlot[cell.emotion][cell.direction] = cell.index;
        const int originX = static_cast<int>(i % static_cast<size_t>(columns)) * frameWidth +
                            (frameWidth - cell.image.width) / 2;
        const int originY = static_cast<int>(i / static_cast<size_t>(columns)) * frameHeight +
                            (frameHeight - cell.image.height);
        blitCell(atlas, atlasWidth, atlasHeight, originX, originY, cell.image);
        if (cell.image.height > 0) {
            frameScale[static_cast<size_t>(cell.index)] =
                static_cast<float>(frameHeight) / static_cast<float>(cell.image.height);
        }
    }

    if (rescaledFrames > 0) {
        if (!sheetWarning.empty()) sheetWarning += "; ";
        sheetWarning += std::to_string(rescaledFrames) + " of " +
                        std::to_string(cells.size()) + " sprites are not " +
                        std::to_string(frameWidth) + " x " + std::to_string(frameHeight) +
                        " px; the pack stores a per-frame scale so every direction keeps the "
                        "authored height";
    }

    int baseEmotion = -1;
    for (int e = 0; e < kEmotionCount && baseEmotion < 0; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            if (indexBySlot[e][d] >= 0) {
                baseEmotion = e;
                break;
            }
        }
    }
    if (baseEmotion < 0) {
        error = "No usable sprites were found.";
        return false;
    }

    nlohmann::ordered_json body = nlohmann::ordered_json::array();
    for (int d = 0; d < kDirectionCount; ++d) {
        body.push_back(nearestFrame(indexBySlot, baseEmotion, d));
    }

    nlohmann::ordered_json emotionsJson = nlohmann::ordered_json::object();
    nlohmann::ordered_json emotionNames = nlohmann::ordered_json::array();
    for (int e = 0; e < kEmotionCount; ++e) {
        bool any = false;
        for (int d = 0; d < kDirectionCount; ++d) {
            if (indexBySlot[e][d] >= 0) any = true;
        }
        if (!any) continue;
        nlohmann::ordered_json frames = nlohmann::ordered_json::array();
        for (int d = 0; d < kDirectionCount; ++d) {
            frames.push_back(nearestFrame(indexBySlot, e, d));
        }
        const std::string key = emotionKey(static_cast<Emotion>(e));
        emotionsJson[key] = frames;
        emotionNames.push_back(key);
    }

    const std::string packId =
        options.packId.empty() ? sanitizePackId(character.id) : options.packId;
    const std::string characterId =
        options.characterId.empty() ? sanitizeCharacterId(character.id) : options.characterId;
    const std::string packName =
        options.packName.empty() ? (character.name.empty() ? characterId : character.name)
                                 : options.packName;

    std::string characterRelative = options.characterPath;
    if (characterRelative.empty()) {
        characterRelative = "Characters/" + characterId + "/" + characterId + ".json";
    }
    std::replace(characterRelative.begin(), characterRelative.end(), '\\', '/');
    while (!characterRelative.empty() && characterRelative.front() == '/') {
        characterRelative.erase(characterRelative.begin());
    }
    const std::string characterDir = fsx::join(packDirectory, fsx::parent(characterRelative));
    const std::string characterFileName = fsx::fileName(characterRelative);
    if (characterFileName.empty()) {
        error = "The character path is invalid.";
        return false;
    }
    if (!fsx::createDirectories(characterDir)) {
        error = "Could not create " + characterDir + ".";
        return false;
    }

    std::string png;
    if (!encodePngRGBA(atlas.data(), atlasWidth, atlasHeight, png, error)) return false;
    const std::string atlasFileName =
        options.atlasFileName.empty() ? characterId + "_atlas.png" : options.atlasFileName;
    const std::string atlasPath = fsx::join(characterDir, atlasFileName);
    if (!fsx::writeTextFile(atlasPath, png, error)) return false;

    // Optional icon travels with the character so tools and menus can show it.
    std::string iconName;
    if (!character.iconFile.empty()) {
        const std::string iconSource = fsx::join(sourceRoot, character.iconFile);
        if (fsx::exists(iconSource)) {
            std::string extension = fsx::extension(iconSource);
            if (!isSupportedImageExtension(extension)) extension = "png";
            iconName = "icon." + extension;
            if (!fsx::copyFile(iconSource, fsx::join(characterDir, iconName), true)) {
                error = "Could not copy the icon into the pack.";
                return false;
            }
        }
    }

    nlohmann::ordered_json sprites;
    sprites["atlas_width"] = atlasWidth;
    sprites["atlas_height"] = atlasHeight;
    sprites["frame_width"] = frameWidth;
    sprites["frame_height"] = frameHeight;
    sprites["columns"] = columns;
    sprites["body"] = body;
    sprites["emotions"] = emotionsJson;
    nlohmann::ordered_json pivot = nlohmann::ordered_json::array();
    pivot.push_back(character.defaultPivotU);
    pivot.push_back(character.defaultPivotV);
    sprites["pivot"] = pivot;
    nlohmann::ordered_json frameScaleJson = nlohmann::ordered_json::array();
    for (float scale : frameScale) frameScaleJson.push_back(roundTo3(scale));
    sprites["frame_scale"] = frameScaleJson;
    sprites["atlas_file"] = atlasFileName;

    nlohmann::ordered_json root;
    root["schema"] = 1;
    root["id"] = character.id.empty() ? characterId : character.id;
    root["display_name"] = character.name.empty() ? characterId : character.name;
    root["description"] = character.description;
    if (!iconName.empty()) root["icon"] = iconName;
    if (!options.kartId.empty()) root["kart"] = options.kartId;
    root["default_emotion"] = emotionNames.front();
    root["emotions"] = emotionNames;
    root["ai_skill"] = roundTo3(character.aiSkill);
    root["ai_aggression"] = roundTo3(character.aiAggression);
    root["height"] = roundTo3(character.worldHeight);
    root["silhouette"] = "circle";
    root["sprites"] = sprites;

    const std::string characterJsonPath = fsx::join(characterDir, characterFileName);
    if (!fsx::writeTextFile(characterJsonPath, root.dump(2) + "\n", error)) return false;

    // Merge into an existing manifest instead of replacing it: exporting one
    // character must never erase the pack's other characters, karts, tracks,
    // items or settings.
    const std::string manifestPath = fsx::join(packDirectory, "manifest.json");
    nlohmann::ordered_json manifest = nlohmann::ordered_json::object();
    if (fsx::exists(manifestPath)) {
        std::string manifestText;
        if (!fsx::readTextFile(manifestPath, manifestText, error)) return false;
        nlohmann::json parsed = nlohmann::json::parse(manifestText, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            error = manifestPath + " is not valid JSON.";
            return false;
        }
        manifest = nlohmann::ordered_json::parse(parsed.dump());
    }
    manifest["schema"] = 1;
    if (!options.packId.empty() || !manifest.contains("id")) manifest["id"] = packId;
    if (!options.packName.empty() || !manifest.contains("name")) manifest["name"] = packName;
    if (!options.packVersion.empty() || !manifest.contains("version")) {
        manifest["version"] = options.packVersion.empty() ? "0.1.0" : options.packVersion;
    }
    if (!options.packGameVersion.empty() || !manifest.contains("game_version")) {
        manifest["game_version"] =
            options.packGameVersion.empty() ? "0.1.0" : options.packGameVersion;
    }
    if (!manifest.contains("dependencies") || !manifest["dependencies"].is_array()) {
        manifest["dependencies"] = nlohmann::ordered_json::array();
    }
    if (!manifest.contains("characters") || !manifest["characters"].is_array()) {
        manifest["characters"] = nlohmann::ordered_json::array();
    }
    bool listed = false;
    for (const auto& entry : manifest["characters"]) {
        if (!entry.is_string()) continue;
        std::string path = entry.get<std::string>();
        std::replace(path.begin(), path.end(), '\\', '/');
        if (path == characterRelative) listed = true;
    }
    if (!listed) manifest["characters"].push_back(characterRelative);
    if (!manifest.contains("karts") || !manifest["karts"].is_array()) {
        manifest["karts"] = nlohmann::ordered_json::array();
    }
    if (!manifest.contains("tracks") || !manifest["tracks"].is_array()) {
        manifest["tracks"] = nlohmann::ordered_json::array();
    }
    if (!manifest.contains("items") || !manifest["items"].is_array()) {
        manifest["items"] = nlohmann::ordered_json::array();
    }
    if (!fsx::writeTextFile(manifestPath, manifest.dump(2) + "\n", error)) {
        return false;
    }

    result.packDirectory = packDirectory;
    result.characterDirectory = characterDir;
    result.characterJsonPath = characterJsonPath;
    result.atlasPath = atlasPath;
    result.atlasFileName = atlasFileName;
    result.characterId = characterId;
    result.characterRelativePath = characterRelative;
    result.frameWidth = frameWidth;
    result.frameHeight = frameHeight;
    result.columns = columns;
    result.rows = rows;
    result.cellCount = static_cast<int>(cells.size());
    result.atlasWidth = atlasWidth;
    result.atlasHeight = atlasHeight;
    result.warning = sheetWarning;
    return true;
}

std::string findGameContentRoot()
{
#ifdef _WIN32
    wchar_t buffer[4096];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(4096));
    if (length == 0 || length >= 4096) return std::string();
    std::wstring executable(buffer, buffer + length);
    const size_t slash = executable.find_last_of(L"\\/");
    std::string directory =
        fsx::utf8FromWide(slash == std::wstring::npos ? executable : executable.substr(0, slash));
    std::string fallback;
    auto hasPacks = [](const std::string& content) {
        if (fsx::exists(fsx::join(fsx::join(content, "Base"), "packs.json"))) return true;
        std::vector<fsx::DirItem> entries;
        std::string listError;
        if (!fsx::listDirectory(fsx::join(content, "Packs"), entries, listError)) return false;
        for (const fsx::DirItem& entry : entries) {
            if (!entry.isDirectory) continue;
            if (fsx::exists(fsx::join(fsx::join(fsx::join(content, "Packs"), entry.name), "manifest.json")))
                return true;
        }
        return false;
    };
    for (int depth = 0; depth < 6; ++depth) {
        // The game reads the Content folder next to its executable, so that copy
        // wins over the repository source content.
        if (fsx::exists(fsx::join(directory, "ObjectKart.exe"))) {
            const std::string content = fsx::join(directory, "Content");
            if (hasPacks(content)) return content;
        }
        const std::string buildDir = fsx::join(directory, "Build");
        if (fsx::exists(fsx::join(buildDir, "ObjectKart.exe"))) {
            const std::string content = fsx::join(buildDir, "Content");
            if (hasPacks(content)) return content;
        }
        const std::string content = fsx::join(directory, "Content");
        if (fallback.empty() && hasPacks(content)) fallback = content;
        const std::string parent = fsx::parent(directory);
        if (parent.empty() || parent == directory) break;
        directory = parent;
    }
    if (!fallback.empty()) return fallback;
#endif
    return std::string();
}

bool installEnginePack(const std::string& packDirectory, const std::string& contentRoot,
                       const std::string& packId, std::string& error)
{
    if (contentRoot.empty()) {
        error = "The game's Content folder could not be found.";
        return false;
    }
    if (!fsx::exists(fsx::join(packDirectory, "manifest.json"))) {
        error = "The exported pack has no manifest.";
        return false;
    }
    const std::string id = sanitizePackId(packId);
    const std::string target = fsx::join(fsx::join(contentRoot, "Packs"), id);
    // Exporting straight into Content/Packs is a normal workflow; do not copy a
    // folder onto itself.
    if (fsx::absolute(packDirectory) != fsx::absolute(target)) {
        if (!copyDirectory(packDirectory, target, error)) return false;
    }

    const std::string packsPath = fsx::join(fsx::join(contentRoot, "Base"), "packs.json");
    std::string text;
    // Registration is optional now: packs are auto-detected from Content/Packs.
    // Keep the list updated when it already exists, but do not fail an install
    // just because the optional packs.json file is absent.
    if (!fsx::readTextFile(packsPath, text, error)) {
        return true;
    }
    nlohmann::ordered_json root = nlohmann::ordered_json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        error = packsPath + " is not valid JSON.";
        return false;
    }
    if (!root.contains("packs") || !root["packs"].is_array()) {
        root["packs"] = nlohmann::ordered_json::array();
    }
    const std::string entry = "Packs/" + id;
    bool listed = false;
    for (const auto& item : root["packs"]) {
        if (item.is_string() && item.get<std::string>() == entry) listed = true;
    }
    if (!listed) root["packs"].push_back(entry);
    return fsx::writeTextFile(packsPath, root.dump(2) + "\n", error);
}

} // namespace sdk
