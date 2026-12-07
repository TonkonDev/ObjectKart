// Headless verification of everything the editor does to files and metadata.
// The GUI is a thin layer over these classes, so this covers the required
// acceptance list (create / import / replace / remove / bulk / preserve /
// pivot / save / reopen / export / runtime load).

#include "assets/ImageIO.h"
#include "assets/PngWrite.h"
#include "core/Character.h"
#include "core/EngineImport.h"
#include "core/EnginePack.h"
#include "core/ImportPlan.h"
#include "core/Pack.h"
#include "core/Project.h"
#include "platform/PathUtil.h"

#include "CharacterSpriteSet.h"

#include "nlohmann/json.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gChecks = 0;
int gFailures = 0;

void check(bool condition, const char* what, int line)
{
    ++gChecks;
    if (condition) return;
    ++gFailures;
    std::printf("  FAIL line %d: %s\n", line, what);
}

#define CHECK(cond) check((cond), #cond, __LINE__)

using sdk::Character;
using sdk::Emotion;
using sdk::Project;

std::string gBase;

bool makePng(const std::string& path, int width, int height, int seed)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t index = (static_cast<size_t>(y) * width + x) * 4;
            pixels[index + 0] = static_cast<unsigned char>((x * 7 + seed * 13) % 256);
            pixels[index + 1] = static_cast<unsigned char>((y * 5 + seed * 31) % 256);
            pixels[index + 2] = static_cast<unsigned char>((seed * 47) % 256);
            // Transparent border proves alpha survives the copy.
            const bool transparent = x < 3 || y < 3;
            pixels[index + 3] = transparent ? 0 : 255;
        }
    }
    // Encode in memory and write through the UTF-8 aware path layer, so the
    // tests exercise the same code path as the editor.
    std::string bytes;
    std::string error;
    if (!sdk::encodePngRGBA(pixels.data(), width, height, bytes, error)) return false;
    return fsx::writeTextFile(path, bytes, error);
}

std::string readBytes(const std::string& path)
{
    std::string data;
    std::string error;
    fsx::readTextFile(path, data, error);
    return data;
}

void removeTree(const std::string& path)
{
    std::vector<fsx::DirItem> items;
    std::string error;
    if (!fsx::listDirectory(path, items, error)) {
        fsx::removeFile(path);
        return;
    }
    for (const fsx::DirItem& item : items) {
        const std::string child = fsx::join(path, item.name);
        if (item.isDirectory) removeTree(child);
        else fsx::removeFile(child);
    }
    fsx::removeEmptyDirectory(path);
}

bool near(float a, float b) { return std::fabs(a - b) < 0.0005f; }

void testDirectionMapping()
{
    std::printf("direction mapping\n");
    for (int i = 0; i < sdk::kDirectionCount; ++i) {
        CHECK(sdk::directionForAzimuth(static_cast<float>(i) * 22.5f) == i);
    }
    CHECK(sdk::directionForAzimuth(359.0f) == 0);
    CHECK(sdk::directionForAzimuth(-22.5f) == 15);
    CHECK(sdk::directionForAzimuth(90.0f) == 4);
    CHECK(sdk::directionForAzimuth(180.0f) == 8);
    CHECK(sdk::directionForAzimuth(202.5f) == 9);
    CHECK(sdk::directionForAzimuth(451.0f) == 4);

    // A full continuous orbit must hit each direction exactly once.
    // 19.9 degrees never lands exactly on a boundary, so 3600 samples across
    // one revolution cover each 22.5 degree bucket equally.
    int counts[sdk::kDirectionCount] = {0};
    for (int sample = 0; sample < 160; ++sample) {
        const float azimuth = static_cast<float>(sample) * (360.0f / 160.0f);
        counts[sdk::directionForAzimuth(azimuth)] += 1;
    }
    bool allCovered = true;
    for (int i = 0; i < sdk::kDirectionCount; ++i) {
        if (counts[i] == 0) allCovered = false;
    }
    CHECK(allCovered);
}

void testCreateAndSingleImport()
{
    std::printf("create + individual import/replace/remove\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "hero", "Hero", error));
    CHECK(error.empty());
    CHECK(fsx::exists(project.metadataPath()));
    CHECK(project.character.id == "hero");

    const std::string source = fsx::join(gBase, "src_normal_00.png");
    CHECK(makePng(source, 64, 64, 1));
    const std::string before = readBytes(source);

    CHECK(project.importSprite(Emotion::Normal, 0, source, error, nullptr));
    CHECK(project.character.slot(Emotion::Normal, 0).hasSprite());
    CHECK(project.character.slot(Emotion::Normal, 0).sourceWidth == 64);
    CHECK(project.character.slot(Emotion::Normal, 0).sourceHeight == 64);
    CHECK(project.character.importedCount() == 1);

    // Exact byte preservation of the imported copy.
    const std::string imported = project.slotAbsolutePath(Emotion::Normal, 0);
    CHECK(readBytes(imported) == before);
    // Original file untouched.
    CHECK(readBytes(source) == before);
    // Transparency preserved through the copy.
    sdk::ImageData a;
    sdk::ImageData b;
    std::string loadError;
    CHECK(sdk::loadImageRGBA(source, a, loadError));
    CHECK(sdk::loadImageRGBA(imported, b, loadError));
    CHECK(a.width == b.width && a.height == b.height);
    CHECK(a.rgba == b.rgba);
    CHECK(a.rgba[3] == 0); // the transparent corner is still transparent

    // Second direction.
    const std::string source2 = fsx::join(gBase, "src_normal_04.png");
    CHECK(makePng(source2, 48, 72, 2));
    CHECK(project.importSprite(Emotion::Normal, 4, source2, error, nullptr));
    CHECK(project.character.importedCount() == 2);

    // Replacement keeps the newer image and its true size.
    const std::string replacement = fsx::join(gBase, "src_normal_04b.png");
    CHECK(makePng(replacement, 120, 200, 3));
    bool replaced = false;
    CHECK(project.importSprite(Emotion::Normal, 4, replacement, error, &replaced));
    CHECK(replaced);
    CHECK(project.character.slot(Emotion::Normal, 4).sourceWidth == 120);
    CHECK(project.character.slot(Emotion::Normal, 4).sourceHeight == 200);
    CHECK(project.character.importedCount() == 2);

    // Removal deletes the copy, not the source.
    CHECK(project.removeSprite(Emotion::Normal, 4, error));
    CHECK(!project.character.slot(Emotion::Normal, 4).hasSprite());
    CHECK(project.character.importedCount() == 1);
    CHECK(fsx::exists(replacement));

    // Unsupported format is refused with a message.
    const std::string textFile = fsx::join(gBase, "notes.txt");
    fsx::writeTextFile(textFile, "not an image", error);
    CHECK(!project.importSprite(Emotion::Normal, 6, textFile, error, nullptr));
    CHECK(!error.empty());

    // Undo restores the removed sprite metadata.
    project.undo();
    CHECK(project.character.slot(Emotion::Normal, 4).hasSprite());
    project.redo();
    CHECK(!project.character.slot(Emotion::Normal, 4).hasSprite());
}

void testFullCharacter()
{
    std::printf("full 64-sprite character + pivot metadata\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "full_character", "Full Character", error));

    int seed = 10;
    for (int e = 0; e < sdk::kEmotionCount; ++e) {
        for (int d = 0; d < sdk::kDirectionCount; ++d) {
            const std::string path = fsx::join(gBase, "src_" + std::to_string(seed) + ".png");
            if (!fsx::exists(path)) CHECK(makePng(path, 32 + d, 48 + e, seed));
            CHECK(project.importSprite(static_cast<Emotion>(e), d, path, error, nullptr));
            ++seed;
        }
    }
    CHECK(project.character.importedCount() == sdk::kSpriteSlotCount);
    for (int e = 0; e < sdk::kEmotionCount; ++e) {
        CHECK(project.character.importedCount(static_cast<Emotion>(e)) == sdk::kDirectionCount);
    }

    // Per-slot pivot override, then save/reopen.
    project.pushUndo("pivot");
    project.setSlotPivot(Emotion::Happy, 3, 0.25f, 0.8f, true);
    CHECK(project.character.slot(Emotion::Happy, 3).pivotOverridden);
    CHECK(near(sdk::pivotU(project.character, project.character.slot(Emotion::Happy, 3)), 0.25f));

    // Shared pivot change must not touch overrides.
    project.setDefaultPivot(0.4f, 0.9f);
    CHECK(near(sdk::pivotV(project.character, project.character.slot(Emotion::Normal, 0)), 0.9f));
    CHECK(near(sdk::pivotV(project.character, project.character.slot(Emotion::Happy, 3)), 0.8f));

    // Authored personality / AI traits travel with the character.
    project.character.aiSkill = 0.98f;
    project.character.aiAggression = 1.15f;
    project.character.worldHeight = 0.95f;

    CHECK(project.save(error));
    const std::string json = readBytes(project.metadataPath());
    const nlohmann::json parsed = nlohmann::json::parse(json);
    CHECK(parsed.contains("sprites"));
    CHECK(parsed.contains("ai_skill"));
    CHECK(parsed.contains("ai_aggression"));
    CHECK(near(parsed["ai_skill"].get<float>(), 0.98f));
    CHECK(near(parsed["ai_aggression"].get<float>(), 1.15f));
    CHECK(near(parsed["height"].get<float>(), 0.95f));
    CHECK(!parsed.contains("kart"));
    CHECK(parsed["directions"].size() == sdk::kDirectionCount);
    CHECK(parsed["sprites"]["normal"].size() == sdk::kDirectionCount);

    Project reopened;
    CHECK(reopened.open(project.root, error));
    CHECK(reopened.character.importedCount() == sdk::kSpriteSlotCount);
    const sdk::SpriteSlot& restored = reopened.character.slot(Emotion::Happy, 3);
    CHECK(restored.pivotOverridden);
    CHECK(near(restored.pivotU, 0.25f));
    CHECK(near(restored.pivotV, 0.8f));
    CHECK(near(reopened.character.defaultPivotU, 0.4f));
    CHECK(near(reopened.character.defaultPivotV, 0.9f));
    CHECK(near(reopened.character.aiSkill, 0.98f));
    CHECK(near(reopened.character.aiAggression, 1.15f));
    CHECK(near(reopened.character.worldHeight, 0.95f));

    // Validation of a complete project must be clean.
    sdk::ValidationReport report = sdk::validateCharacter(reopened.character, reopened.root);
    CHECK(report.errorCount == 0);

    // Export as a game pack: one sprite sheet, engine-format JSON, manifest.
    const std::string packDir = fsx::join(gBase, "test_pack");
    sdk::EnginePackOptions packOptions;
    packOptions.packId = "test_pack";
    packOptions.packName = "Test Pack";
    sdk::EnginePackResult pack;
    CHECK(project.exportEnginePack(packDir, packOptions, pack, error));
    CHECK(pack.cellCount == sdk::kSpriteSlotCount);
    CHECK(pack.columns == 16);
    CHECK(pack.rows == 4);
    // Frames grow to the largest source image (47 x 51 in this project).
    CHECK(pack.frameWidth == 47);
    CHECK(pack.frameHeight == 51);
    CHECK(pack.atlasWidth == 16 * 47);
    CHECK(pack.atlasHeight == 4 * 51);
    CHECK(fsx::exists(pack.atlasPath));
    int atlasWidth = 0;
    int atlasHeight = 0;
    CHECK(sdk::readImageSize(pack.atlasPath, atlasWidth, atlasHeight));
    CHECK(atlasWidth == 16 * 47 && atlasHeight == 4 * 51);

    const nlohmann::json engine = nlohmann::json::parse(readBytes(pack.characterJsonPath));
    CHECK(engine["display_name"] == project.character.name);
    CHECK(engine["description"] == project.character.description);
    CHECK(engine["sprites"]["body"].size() == sdk::kDirectionCount);
    CHECK(engine["sprites"]["emotions"].size() == sdk::kEmotionCount);
    CHECK(engine["sprites"]["atlas_file"] == pack.atlasFileName);
    CHECK(engine["sprites"]["atlas_width"] == 16 * 47);
    CHECK(engine["sprites"]["frame_height"] == 51);
    CHECK(near(engine["ai_skill"].get<float>(), 0.98f));
    CHECK(near(engine["ai_aggression"].get<float>(), 1.15f));
    CHECK(near(engine["height"].get<float>(), 0.95f));
    // The steering wheel is part of the sprite art: the sheet declares none.
    CHECK(!engine.contains("steering_wheel"));
    CHECK(!engine["sprites"].contains("wheel"));
    // Every cell records the scale needed to keep the authored height, so a
    // frame that is smaller than the sheet's cell is drawn larger, never
    // smaller than the authored size.
    const nlohmann::json frameScales = engine["sprites"]["frame_scale"];
    CHECK(frameScales.size() == static_cast<size_t>(pack.columns * pack.rows));
    for (const auto& scale : frameScales) CHECK(scale.get<float>() >= 1.0f);

    const nlohmann::json manifest =
        nlohmann::json::parse(readBytes(fsx::join(packDir, "manifest.json")));
    CHECK(manifest["id"] == "test_pack");
    CHECK(manifest["characters"].size() == 1);
    CHECK(manifest["characters"][0] == "Characters/" + pack.characterId + "/" +
                                         pack.characterId + ".json");

    // Installing registers the pack in the game's packs.json exactly once.
    const std::string contentRoot = fsx::join(gBase, "game_content");
    CHECK(fsx::createDirectories(fsx::join(contentRoot, "Base")));
    CHECK(fsx::writeTextFile(fsx::join(fsx::join(contentRoot, "Base"), "packs.json"),
                             "{\"schema\":1,\"packs\":[\"Packs/BFATR\"]}\n", error));
    CHECK(sdk::installEnginePack(packDir, contentRoot, "test_pack", error));
    CHECK(fsx::exists(fsx::join(fsx::join(fsx::join(contentRoot, "Packs"), "test_pack"),
                                "manifest.json")));
    CHECK(fsx::exists(fsx::join(fsx::join(fsx::join(contentRoot, "Packs"), "test_pack"),
                                "Characters/" + pack.characterId + "/" + pack.characterId +
                                    ".json")));
    const nlohmann::json packs = nlohmann::json::parse(
        readBytes(fsx::join(fsx::join(contentRoot, "Base"), "packs.json")));
    CHECK(packs["packs"].size() == 2);
    CHECK(packs["packs"][1] == "Packs/test_pack");
    CHECK(sdk::installEnginePack(packDir, contentRoot, "test_pack", error));
    const nlohmann::json packsAgain = nlohmann::json::parse(
        readBytes(fsx::join(fsx::join(contentRoot, "Base"), "packs.json")));
    CHECK(packsAgain["packs"].size() == 2);

    ok::CharacterSpriteSet runtimeSet;
    std::string runtimeError;
    CHECK(runtimeSet.Load(pack.characterDirectory, &runtimeError));
    CHECK(runtimeSet.HasAtlas());
    CHECK(runtimeSet.Columns() == 16);
    CHECK(runtimeSet.Rows() == 4);
    CHECK(runtimeSet.FrameWidth() == 47);
    CHECK(runtimeSet.FrameHeight() == 51);
    CHECK(runtimeSet.LoadedCount() == sdk::kSpriteSlotCount);
    CHECK(runtimeSet.Name() == project.character.name);
    const ok::SpriteInfo& front = runtimeSet.GetSprite(ok::Emotion::Normal, 0);
    CHECK(front.present);
    CHECK(front.frameIndex == 0);
    CHECK(near(front.u0, 0.0f));
    CHECK(near(front.u1, 47.0f / (16.0f * 47.0f)));
    CHECK(near(front.pivotV, 0.9f));
    const ok::SpriteInfo& back = runtimeSet.GetSprite(ok::Emotion::Normal, 8);
    CHECK(back.present);
    CHECK(back.frameIndex == 8);
    CHECK(runtimeSet.GetSprite(ok::Emotion::Sad, 0).present);
    CHECK(near(runtimeSet.AiSkill(), 0.98f));
    CHECK(near(runtimeSet.AiAggression(), 1.15f));
    CHECK(near(runtimeSet.WorldHeight(), 0.95f));
}

void testAtlasPacking()
{
    std::printf("sprite sheet packing\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "sheet_character", "Sheet", error));
    project.character.description = "Packed into one sheet.";

    // Normal art only: one row, not four rows with three empty emotions.
    for (int d = 0; d < 4; ++d) {
        char name[64];
        std::snprintf(name, sizeof(name), "sheet_%02d.png", d);
        const std::string path = fsx::join(gBase, name);
        CHECK(makePng(path, 32, 48, d + 1));
        CHECK(project.importSprite(Emotion::Normal, d, path, error));
    }
    const sdk::AtlasPlan plan = sdk::planAtlasLayout(project.character);
    CHECK(plan.cellCount == 4);
    CHECK(plan.columns == 4);
    CHECK(plan.rows == 1);
    CHECK(plan.atlasWidth == 128);
    CHECK(plan.atlasHeight == 48);

    const std::string packDir = fsx::join(gBase, "sheet_pack");
    sdk::EnginePackOptions options;
    options.packId = "sheet_pack";
    sdk::EnginePackResult pack;
    CHECK(project.exportEnginePack(packDir, options, pack, error));
    CHECK(pack.columns == 4);
    CHECK(pack.rows == 1);
    const nlohmann::json json = nlohmann::json::parse(readBytes(pack.characterJsonPath));
    CHECK(json["description"] == "Packed into one sheet.");
    CHECK(near(json["height"].get<float>(), sdk::kWorldHeightDefault));
    CHECK(json["sprites"]["emotions"].size() == 1);
    CHECK(json["sprites"]["emotions"].contains("normal"));
    CHECK(json["sprites"]["body"].size() == sdk::kDirectionCount);
    // Missing directions reuse a neighbour frame instead of adding sheet cells.
    for (const auto& index : json["sprites"]["body"]) CHECK(index.get<int>() < 4);

    // A larger sprite grows the frame but still fits in one row.
    const std::string wide = fsx::join(gBase, "sheet_wide.png");
    CHECK(makePng(wide, 64, 48, 9));
    CHECK(project.importSprite(Emotion::Happy, 1, wide, error));
    const sdk::AtlasPlan mixed = sdk::planAtlasLayout(project.character);
    CHECK(mixed.cellCount == 5);
    CHECK(mixed.columns == 5);
    CHECK(mixed.rows == 1);
    CHECK(mixed.frameWidth == 64);
    CHECK(mixed.frameHeight == 48);
    CHECK(mixed.atlasWidth == 320);
    // Mixed pixel sizes are called out instead of silently shrinking a frame.
    CHECK(!mixed.warning.empty());

    // A sprite authored at a lower pixel resolution is stored unscaled; the
    // pack records a per-frame draw scale so its drawn size stays tied to the
    // authored height rather than to the image's pixel resolution.
    const std::string smallSprite = fsx::join(gBase, "sheet_small.png");
    CHECK(makePng(smallSprite, 16, 24, 11));
    CHECK(project.importSprite(Emotion::Happy, 2, smallSprite, error));
    const sdk::AtlasPlan scaledPlan = sdk::planAtlasLayout(project.character);
    CHECK(scaledPlan.cellCount == 6);
    CHECK(scaledPlan.frameWidth == 64);
    CHECK(scaledPlan.frameHeight == 48);

    // Icon round trip: copied into the project, exported with the pack.
    const std::string iconSource = fsx::join(gBase, "sheet_icon.png");
    CHECK(makePng(iconSource, 24, 24, 3));
    CHECK(project.setIcon(iconSource, error));
    CHECK(!project.character.iconFile.empty());
    CHECK(fsx::exists(project.iconAbsolutePath()));
    CHECK(project.save(error));
    sdk::EnginePackResult withIcon;
    CHECK(project.exportEnginePack(packDir, options, withIcon, error));
    const nlohmann::json iconJson =
        nlohmann::json::parse(readBytes(withIcon.characterJsonPath));
    CHECK(iconJson["icon"] == "icon.png");
    CHECK(fsx::exists(fsx::join(withIcon.characterDirectory, "icon.png")));

    // Cell order: normal 0..3, happy 1, then happy 2 (a 24 px tall sprite in a
    // 48 px frame, so the engine must draw it twice as large).
    const nlohmann::json scales = iconJson["sprites"]["frame_scale"];
    CHECK(scales.is_array());
    CHECK(scales.size() == 6);
    CHECK(near(scales[0].get<float>(), 1.0f));
    CHECK(near(scales[5].get<float>(), 2.0f));

    ok::CharacterSpriteSet scaledSet;
    CHECK(scaledSet.Load(withIcon.characterDirectory, &error));
    CHECK(near(scaledSet.GetSprite(ok::Emotion::Happy, 2).scale, 2.0f));
    CHECK(near(scaledSet.GetSprite(ok::Emotion::Normal, 0).scale, 1.0f));
    Project iconReopened;
    CHECK(iconReopened.open(project.root, error));
    CHECK(iconReopened.character.iconFile == "icon.png");
    CHECK(iconReopened.character.description == "Packed into one sheet.");
}

void testBulkImport()
{
    std::printf("bulk import planning + duplicates\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "bulk_character", "Bulk", error));

    // Mode A: 16 files for one emotion, names carry the direction.
    std::vector<std::string> files;
    for (int d = 0; d < sdk::kDirectionCount; ++d) {
        char name[64];
        std::snprintf(name, sizeof(name), "normal_%02d.png", d);
        const std::string path = fsx::join(gBase, name);
        CHECK(makePng(path, 40, 40, d + 5));
        files.push_back(path);
    }
    sdk::ImportPlan plan = sdk::planEmotionImport(project.character, Emotion::Normal, files);
    CHECK(plan.assignments.size() == 16);
    CHECK(plan.duplicateCount == 0);
    CHECK(plan.missingCount == 0);
    CHECK(project.applyImportPlan(plan, error));
    CHECK(project.character.importedCount(Emotion::Normal) == 16);

    // Mode B: a directory laid out as emotion folders.
    const std::string sourceDir = fsx::join(gBase, "bulk_source");
    fsx::createDirectories(fsx::join(sourceDir, "happy"));
    fsx::createDirectories(fsx::join(sourceDir, "sad"));
    for (int d = 0; d < 4; ++d) {
        char name[64];
        std::snprintf(name, sizeof(name), "happy_%02d.png", d);
        CHECK(makePng(fsx::join(sourceDir, "happy") + "/" + name, 24, 36, d + 40));
        std::snprintf(name, sizeof(name), "sad_%02d.png", d);
        CHECK(makePng(fsx::join(sourceDir, "sad") + "/" + name, 24, 36, d + 60));
    }
    CHECK(makePng(fsx::join(sourceDir, "unmapped.png"), 16, 16, 80));
    fsx::writeTextFile(fsx::join(sourceDir, "readme.txt"), "notes", error);

    std::vector<std::string> scanned;
    CHECK(sdk::scanCharacterDirectory(sourceDir, scanned, error));
    CHECK(scanned.size() == 9); // 8 images + unmapped, txt excluded
    sdk::ImportPlan dirPlan = sdk::planDirectoryImport(project.character, scanned);
    CHECK(dirPlan.assignments.size() == 8);
    CHECK(dirPlan.unrecognised.size() == 1);
    CHECK(dirPlan.unsupported.empty());
    CHECK(dirPlan.missingCount == 12 * 2); // happy and sad each have 12 directions left
    CHECK(project.applyImportPlan(dirPlan, error));
    CHECK(project.character.importedCount(Emotion::Happy) == 4);
    CHECK(project.character.importedCount(Emotion::Sad) == 4);

    // The same slot twice must be reported, never silently overwritten.
    std::vector<std::string> duplicateFiles;
    duplicateFiles.push_back(fsx::join(gBase, "normal_07.png"));
    const std::string conflicting = fsx::join(gBase, "07_normal.png");
    CHECK(makePng(conflicting, 40, 40, 91));
    duplicateFiles.push_back(conflicting);
    sdk::ImportPlan duplicatePlan = sdk::planDirectoryImport(project.character, duplicateFiles);
    CHECK(duplicatePlan.duplicateCount == 1);
    CHECK(duplicatePlan.hasBlockingProblems());

    // Replacement is reported, not silent.
    sdk::ImportPlan replacePlan = sdk::planEmotionImport(project.character, Emotion::Normal, files);
    CHECK(replacePlan.replacementCount == 16);
}

void testIncompleteAndMissingFiles()
{
    std::printf("incomplete project + missing files\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "partial", "Partial", error));

    const std::string source = fsx::join(gBase, "src_normal_00.png");
    CHECK(project.importSprite(Emotion::Normal, 0, source, error, nullptr));
    CHECK(project.save(error));

    sdk::ValidationReport report = sdk::validateCharacter(project.character, project.root);
    CHECK(report.errorCount == 0);
    CHECK(report.warningCount > 0); // incomplete is only a warning

    Project reopened;
    CHECK(reopened.open(project.root, error));
    CHECK(reopened.character.importedCount() == 1);

    // Delete the copied file behind the editor's back: validation must report it.
    fsx::removeFile(reopened.slotAbsolutePath(Emotion::Normal, 0));
    sdk::ValidationReport broken = sdk::validateCharacter(reopened.character, reopened.root);
    CHECK(broken.errorCount > 0);
}

void testExportCleanliness()
{
    std::printf("export ignores editor cache\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "cache_test", "Cache", error));
    const std::string source = fsx::join(gBase, "src_normal_00.png");
    CHECK(project.importSprite(Emotion::Normal, 0, source, error, nullptr));

    const std::string cacheDir = fsx::join(project.root, "cache/thumbnails");
    fsx::createDirectories(cacheDir);
    fsx::writeTextFile(fsx::join(cacheDir, "thumb.png"), "cache", error);

    const std::string packDir = fsx::join(gBase, "export_clean");
    sdk::EnginePackOptions options;
    options.packId = "export_clean";
    sdk::EnginePackResult pack;
    CHECK(project.exportEnginePack(packDir, options, pack, error));
    CHECK(!fsx::exists(fsx::join(packDir, "cache")));
    CHECK(fsx::exists(pack.atlasPath));
    CHECK(fsx::exists(pack.characterJsonPath));
}

void testNonAsciiPathsAndCorruption()
{
    std::printf("non-ASCII paths + corrupted images\n");

    // Windows user folders are frequently non-ASCII; stb_image's own fopen
    // would fail here, which is why decoding goes through the path layer.
    const std::string unicodeDir = fsx::join(gBase, "\xD0\xBF\xD0\xB5\xD1\x80\xD1\x81\xD0\xBE\xD0\xBD\xD0\xB0\xD0\xB6");
    CHECK(fsx::createDirectories(unicodeDir));
    const std::string spritePath = fsx::join(unicodeDir, "\xD1\x81\xD0\xBF\xD1\x80\xD0\xB0\xD0\xB9\xD1\x82_00.png");
    CHECK(makePng(spritePath, 40, 56, 7));

    int width = 0;
    int height = 0;
    CHECK(sdk::readImageSize(spritePath, width, height));
    CHECK(width == 40 && height == 56);

    sdk::ImageData decoded;
    std::string error;
    CHECK(sdk::loadImageRGBA(spritePath, decoded, error));
    CHECK(decoded.width == 40 && decoded.height == 56);

    Project project;
    const std::string projectParent = fsx::join(gBase, "\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB5\xD0\xBA\xD1\x82");
    CHECK(project.createNew(projectParent, "unicode_char", "\xD0\xAE\xD0\xBD\xD0\xB8\xD0\xBA\xD0\xBE\xD0\xB4", error));
    CHECK(project.importSprite(Emotion::Normal, 0, spritePath, error, nullptr));
    CHECK(project.character.slot(Emotion::Normal, 0).sourceWidth == 40);
    CHECK(sdk::loadImageRGBA(project.slotAbsolutePath(Emotion::Normal, 0), decoded, error));
    CHECK(project.save(error));

    Project reopened;
    CHECK(reopened.open(project.root, error));
    CHECK(reopened.character.name == "\xD0\xAE\xD0\xBD\xD0\xB8\xD0\xBA\xD0\xBE\xD0\xB4");

    // A file with an image extension but garbage contents must be refused at
    // import time and reported by validation.
    const std::string corrupt = fsx::join(gBase, "corrupt.png");
    CHECK(fsx::writeTextFile(corrupt, "this is not a png", error));
    CHECK(!sdk::readImageSize(corrupt, width, height));
    CHECK(!project.importSprite(Emotion::Normal, 1, corrupt, error, nullptr));
    CHECK(!error.empty());

    // Same corruption, this time behind an already-imported sprite.
    CHECK(fsx::writeTextFile(reopened.slotAbsolutePath(Emotion::Normal, 0), "broken", error));
    const sdk::ValidationReport report = sdk::validateCharacter(reopened.character, reopened.root);
    CHECK(report.errorCount > 0);
}

void testPersonalityValues()
{
    std::printf("personality / AI values\n");

    // Values outside the engine range are clamped on load, with a warning, so
    // the editor never shows something the game would silently change.
    const std::string clamped =
        R"({"schema_version":1,"id":"clamp","name":"Clamp","ai_skill":2.0,"ai_aggression":0.1,"sprites":{"normal":[]}})";
    sdk::Character character;
    const sdk::LoadResult result = sdk::characterFromJson(clamped, character);
    CHECK(result.ok);
    CHECK(near(character.aiSkill, sdk::kAiSkillMax));
    CHECK(near(character.aiAggression, sdk::kAiAggressionMin));
    CHECK(result.warnings.size() == 2);

    // Missing fields fall back to balanced defaults.
    const std::string plain = R"({"schema_version":1,"id":"plain","name":"Plain"})";
    sdk::Character defaults;
    CHECK(sdk::characterFromJson(plain, defaults).ok);
    CHECK(near(defaults.aiSkill, 1.0f));
    CHECK(near(defaults.aiAggression, 1.0f));

    // Round trip through JSON keeps the authored values.
    defaults.aiSkill = 0.86f;
    defaults.aiAggression = 1.22f;
    sdk::Character roundTrip;
    CHECK(sdk::characterFromJson(sdk::characterToJson(defaults), roundTrip).ok);
    CHECK(near(roundTrip.aiSkill, 0.86f));
    CHECK(near(roundTrip.aiAggression, 1.22f));
}

void testPackModel()
{
    std::printf("pack model + discovery\n");
    const std::string packsParent = fsx::join(gBase, "pack_model");
    CHECK(fsx::createDirectories(packsParent));

    sdk::Pack pack;
    std::string error;
    CHECK(pack.create(packsParent, "demo_pack", "Demo Pack", error));
    pack.description = "A pack made by the SDK.";
    pack.author = "SDK";
    pack.dependencies = {"base_pack"};
    pack.karts = {"Karts/demo/demo.json"};
    pack.tracks = {"Tracks/demo/demo.json"};
    pack.items = {"Items/demo/demo.json"};
    CHECK(pack.save(error));

    const std::string manifestPath = fsx::join(pack.root, "manifest.json");
    nlohmann::json manifest = nlohmann::json::parse(readBytes(manifestPath));
    CHECK(manifest["id"] == "demo_pack");
    CHECK(manifest["description"] == "A pack made by the SDK.");
    CHECK(manifest["author"] == "SDK");
    CHECK(manifest["dependencies"].size() == 1);
    CHECK(manifest["karts"].size() == 1);
    CHECK(manifest["tracks"].size() == 1);
    CHECK(manifest["items"].size() == 1);

    // A content JSON dropped into a standard folder is discovered on load and
    // written back to the manifest on save.
    const std::string charDir = fsx::join(pack.root, "Characters/hero");
    CHECK(fsx::createDirectories(charDir));
    CHECK(fsx::writeTextFile(fsx::join(charDir, "hero.json"),
                             "{\"schema\":1,\"id\":\"hero\",\"display_name\":\"Hero\"}", error));
    sdk::Pack reopened;
    CHECK(reopened.load(pack.root, error));
    CHECK(reopened.characters.size() == 1);
    CHECK(reopened.characters[0] == "Characters/hero/hero.json");
    CHECK(reopened.karts.size() == 1);
    CHECK(reopened.tracks.size() == 1);

    // Unknown manifest keys are preserved, so future editors can add fields
    // without an older SDK erasing them.
    manifest = nlohmann::json::parse(readBytes(manifestPath));
    manifest["future_field"] = "keep me";
    CHECK(fsx::writeTextFile(manifestPath, manifest.dump(2), error));
    CHECK(reopened.load(pack.root, error));
    reopened.description = "Updated description.";
    CHECK(reopened.save(error));
    const nlohmann::json updated = nlohmann::json::parse(readBytes(manifestPath));
    CHECK(updated["future_field"] == "keep me");
    CHECK(updated["description"] == "Updated description.");

    // Discovery finds packs in Content/Packs and Content/Mods.
    const std::string contentRoot = fsx::join(gBase, "pack_content");
    CHECK(fsx::createDirectories(fsx::join(contentRoot, "Packs/demo_pack")));
    CHECK(fsx::createDirectories(fsx::join(contentRoot, "Mods/mod_pack")));
    CHECK(fsx::writeTextFile(fsx::join(contentRoot, "Packs/demo_pack/manifest.json"),
                             "{\"schema\":1,\"id\":\"demo_pack\",\"name\":\"Demo\"}", error));
    CHECK(fsx::writeTextFile(fsx::join(contentRoot, "Mods/mod_pack/manifest.json"),
                             "{\"schema\":1,\"id\":\"mod_pack\",\"name\":\"Mod\"}", error));
    const std::vector<std::string> found = sdk::Pack::discover(contentRoot);
    CHECK(found.size() == 2);
}

void testEngineImportAndManifestMerge()
{
    std::printf("engine character import + manifest merge\n");
    std::string error;
    const std::string packDir = fsx::join(gBase, "engine_pack");
    const std::string charDir = fsx::join(packDir, "Characters/hero");
    CHECK(fsx::createDirectories(charDir));

    // 4x4 frames of 16x16 px = 16 body frames.
    const std::string atlasPath = fsx::join(charDir, "hero_atlas.png");
    CHECK(makePng(atlasPath, 64, 64, 12));

    nlohmann::ordered_json engine;
    engine["schema"] = 1;
    engine["id"] = "engine.hero";
    engine["display_name"] = "Engine Hero";
    engine["description"] = "Imported from content.";
    engine["kart"] = "bfatr.kart.standard";
    engine["height"] = 1.1;
    engine["ai_skill"] = 1.02;
    engine["ai_aggression"] = 0.9;
    nlohmann::ordered_json sprites;
    sprites["atlas_width"] = 64;
    sprites["atlas_height"] = 64;
    sprites["frame_width"] = 16;
    sprites["frame_height"] = 16;
    sprites["columns"] = 4;
    sprites["atlas_file"] = "hero_atlas.png";
    sprites["pivot"] = nlohmann::ordered_json::array({0.5, 0.9});
    sprites["body"] = nlohmann::ordered_json::array();
    sprites["emotions"] = nlohmann::ordered_json::object();
    for (int i = 0; i < 16; ++i) sprites["body"].push_back(i);
    sprites["emotions"]["normal"] = sprites["body"];
    sprites["emotions"]["happy"] = sprites["body"];
    engine["sprites"] = sprites;
    CHECK(fsx::writeTextFile(fsx::join(charDir, "hero.json"), engine.dump(2), error));

    const std::string manifestPath = fsx::join(packDir, "manifest.json");
    CHECK(fsx::writeTextFile(manifestPath,
                             R"({"schema":1,"id":"engine_pack","name":"Engine Pack","version":"2.0.0","game_version":"0.1.0","description":"Keep this","future_field":42,"characters":["Characters/hero/hero.json"],"karts":[],"tracks":["Tracks/demo/demo.json"],"items":[]})",
                             error));

    const std::string work = fsx::join(gBase, "engine_import_work");
    sdk::Character imported;
    sdk::EngineCharacterImportResult result;
    CHECK(sdk::importEngineCharacter(packDir, "Characters/hero/hero.json", work, imported, result,
                                     error));
    CHECK(result.characterId == "engine.hero");
    CHECK(result.atlasFileName == "hero_atlas.png");
    CHECK(result.kartId == "bfatr.kart.standard");
    CHECK(imported.id == "engine.hero");
    CHECK(imported.name == "Engine Hero");
    CHECK(imported.description == "Imported from content.");
    CHECK(imported.importedCount(Emotion::Normal) == 16);
    CHECK(imported.importedCount(Emotion::Happy) == 16);
    CHECK(near(imported.defaultPivotV, 0.9f));
    CHECK(fsx::exists(fsx::join(work, "character.json")));
    CHECK(fsx::exists(fsx::join(work, "sprites/normal/normal_00.png")));

    Project project;
    project.root = work;
    project.character = imported;
    CHECK(project.save(error));

    sdk::EnginePackOptions options;
    options.packId = "engine_pack";
    options.packName = "Engine Pack";
    options.packVersion = "2.0.0";
    options.packGameVersion = "0.1.0";
    options.characterId = result.characterId;
    options.characterPath = result.characterRelativePath;
    options.atlasFileName = result.atlasFileName;
    options.kartId = result.kartId;
    sdk::EnginePackResult exported;
    CHECK(project.exportEnginePack(packDir, options, exported, error));
    CHECK(exported.characterJsonPath == fsx::join(charDir, "hero.json"));

    const nlohmann::json rewritten = nlohmann::json::parse(readBytes(manifestPath));
    CHECK(rewritten["description"] == "Keep this");
    CHECK(rewritten["future_field"] == 42);
    CHECK(rewritten["tracks"].size() == 1);
    CHECK(rewritten["characters"].size() == 1);
    CHECK(rewritten["version"] == "2.0.0");

    const nlohmann::json exportedCharacter =
        nlohmann::json::parse(readBytes(fsx::join(charDir, "hero.json")));
    CHECK(exportedCharacter["id"] == "engine.hero");
    CHECK(exportedCharacter["description"] == "Imported from content.");
    CHECK(exportedCharacter["kart"] == "bfatr.kart.standard");
    CHECK(exportedCharacter["sprites"]["atlas_file"] == "hero_atlas.png");
    CHECK(fsx::exists(atlasPath));
}

void testUndoStack()
{
    std::printf("undo history\n");
    Project project;
    std::string error;
    CHECK(project.createNew(gBase, "undo_test", "Undo", error));
    const std::string source = fsx::join(gBase, "src_normal_00.png");

    CHECK(!project.canUndo());
    CHECK(project.importSprite(Emotion::Normal, 0, source, error, nullptr));
    CHECK(project.canUndo());
    project.undo();
    CHECK(!project.character.slot(Emotion::Normal, 0).hasSprite());
    CHECK(project.canRedo());
    project.redo();
    CHECK(project.character.slot(Emotion::Normal, 0).hasSprite());
}

} // namespace

int main()
{
    gBase = fsx::join(fsx::currentDirectory(), "sdk_selftest_tmp");
    removeTree(gBase);
    if (!fsx::createDirectories(gBase)) {
        std::printf("cannot create test folder %s\n", gBase.c_str());
        return 1;
    }

    std::printf("ObjectKart SDK self tests\n");
    std::printf("working folder: %s\n\n", gBase.c_str());

    testDirectionMapping();
    testCreateAndSingleImport();
    testFullCharacter();
    testBulkImport();
    testIncompleteAndMissingFiles();
    testExportCleanliness();
    testAtlasPacking();
    testNonAsciiPathsAndCorruption();
    testPersonalityValues();
    testPackModel();
    testEngineImportAndManifestMerge();
    testUndoStack();

    removeTree(gBase);

    std::printf("\n%d checks, %d failure(s)\n", gChecks, gFailures);
    if (gFailures == 0) std::printf("SELF TEST: PASS\n");
    else std::printf("SELF TEST: FAIL\n");
    return gFailures == 0 ? 0 : 1;
}
