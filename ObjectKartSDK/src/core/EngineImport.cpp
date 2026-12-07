#include "core/EngineImport.h"

#include "assets/ImageIO.h"
#include "assets/PngWrite.h"
#include "platform/PathUtil.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace sdk {
namespace {

float clampValue(float value, float low, float high)
{
    return value < low ? low : (value > high ? high : value);
}

std::string withSlashes(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    while (!path.empty() && path.front() == '/') path.erase(path.begin());
    return path;
}

int frameForDirection(const std::vector<int>& frames, int direction)
{
    if (frames.empty()) return -1;
    if (frames.size() >= static_cast<size_t>(kDirectionCount)) {
        return frames[static_cast<size_t>(direction) % frames.size()];
    }
    if (frames.size() == 8) return frames[static_cast<size_t>(direction / 2) % frames.size()];
    return frames[static_cast<size_t>(direction) % frames.size()];
}

bool cropFrame(const ImageData& atlas, int index, int columns, int frameWidth,
               int frameHeight, ImageData& out)
{
    if (columns <= 0 || frameWidth <= 0 || frameHeight <= 0 || index < 0) return false;
    const int column = index % columns;
    const int row = index / columns;
    const int x = column * frameWidth;
    const int y = row * frameHeight;
    if (x < 0 || y < 0 || x + frameWidth > atlas.width || y + frameHeight > atlas.height) {
        return false;
    }
    out.width = frameWidth;
    out.height = frameHeight;
    out.rgba.resize(static_cast<size_t>(frameWidth) * static_cast<size_t>(frameHeight) * 4u);
    for (int py = 0; py < frameHeight; ++py) {
        const size_t source =
            (static_cast<size_t>(y + py) * static_cast<size_t>(atlas.width) +
             static_cast<size_t>(x)) * 4u;
        const size_t destination = static_cast<size_t>(py) * static_cast<size_t>(frameWidth) * 4u;
        std::copy_n(atlas.rgba.begin() + static_cast<std::ptrdiff_t>(source),
                    static_cast<size_t>(frameWidth) * 4u,
                    out.rgba.begin() + static_cast<std::ptrdiff_t>(destination));
    }
    return true;
}

void compositeOver(ImageData& body, const ImageData& layer)
{
    if (body.width != layer.width || body.height != layer.height) return;
    const size_t pixels = static_cast<size_t>(body.width) * static_cast<size_t>(body.height);
    for (size_t i = 0; i < pixels; ++i) {
        const size_t at = i * 4u;
        const float srcA = static_cast<float>(layer.rgba[at + 3]) / 255.0f;
        const float dstA = static_cast<float>(body.rgba[at + 3]) / 255.0f;
        const float outA = srcA + dstA * (1.0f - srcA);
        if (outA <= 0.0001f) {
            body.rgba[at + 0] = body.rgba[at + 1] = body.rgba[at + 2] = body.rgba[at + 3] = 0;
            continue;
        }
        for (int channel = 0; channel < 3; ++channel) {
            const float src = static_cast<float>(layer.rgba[at + static_cast<size_t>(channel)]);
            const float dst = static_cast<float>(body.rgba[at + static_cast<size_t>(channel)]);
            body.rgba[at + static_cast<size_t>(channel)] =
                static_cast<std::uint8_t>(std::lround((src * srcA + dst * dstA * (1.0f - srcA)) / outA));
        }
        body.rgba[at + 3] = static_cast<std::uint8_t>(std::lround(outA * 255.0f));
    }
}

bool readIntArray(const nlohmann::json& json, const char* key, std::vector<int>& out)
{
    if (!json.contains(key) || !json[key].is_array()) return false;
    out.clear();
    for (const auto& entry : json[key]) {
        if (entry.is_number_integer()) out.push_back(entry.get<int>());
        else return false;
    }
    return true;
}

} // namespace

bool importEngineCharacter(const std::string& packRoot,
                           const std::string& characterRelativePath,
                           const std::string& projectRoot, Character& out,
                           EngineCharacterImportResult& result, std::string& error)
{
    result = EngineCharacterImportResult();
    if (packRoot.empty() || characterRelativePath.empty()) {
        error = "Choose an engine character JSON inside a pack.";
        return false;
    }
    if (projectRoot.empty()) {
        error = "Choose a working folder for the editable character.";
        return false;
    }

    const std::string relative = withSlashes(characterRelativePath);
    const std::string jsonPath = fsx::join(packRoot, relative);
    std::string text;
    if (!fsx::readTextFile(jsonPath, text, error)) {
        error = "Cannot read " + jsonPath + ".";
        return false;
    }
    nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        error = jsonPath + " is not valid JSON.";
        return false;
    }

    Character imported;
    imported.schemaVersion = 1;
    imported.id = json.value("id", std::string());
    if (imported.id.empty()) {
        error = jsonPath + " has no 'id' field.";
        return false;
    }
    imported.name = json.value("display_name", imported.id);
    imported.description = json.value("description", std::string());
    imported.worldHeight = clampValue(
        json.value("height", kWorldHeightDefault), kWorldHeightMin, kWorldHeightMax);
    imported.aiSkill = clampValue(json.value("ai_skill", kAiSkillDefault), kAiSkillMin, kAiSkillMax);
    imported.aiAggression = clampValue(
        json.value("ai_aggression", kAiAggressionDefault), kAiAggressionMin, kAiAggressionMax);

    const nlohmann::json& sprites = json.contains("sprites") ? json["sprites"] : nlohmann::json();
    if (!sprites.is_object()) {
        error = jsonPath + " has no 'sprites' object.";
        return false;
    }

    int atlasWidth = sprites.value("atlas_width", 0);
    int atlasHeight = sprites.value("atlas_height", 0);
    const int frameWidth = sprites.value("frame_width", 0);
    const int frameHeight = sprites.value("frame_height", 0);
    int columns = sprites.value("columns", 0);
    if (frameWidth <= 0 || frameHeight <= 0 || columns <= 0) {
        error = jsonPath + " has incomplete sprite atlas metadata.";
        return false;
    }

    const std::string atlasFileName = sprites.value("atlas_file", std::string());
    if (atlasFileName.empty()) {
        error = jsonPath + " does not name an atlas_file.";
        return false;
    }
    const std::string jsonDir = fsx::parent(jsonPath);
    const std::string atlasPath = fsx::join(jsonDir, atlasFileName);
    ImageData atlas;
    std::string atlasError;
    if (!loadImageRGBA(atlasPath, atlas, atlasError)) {
        error = "Could not load atlas: " + atlasError;
        return false;
    }
    if (atlasWidth <= 0) atlasWidth = atlas.width;
    if (atlasHeight <= 0) atlasHeight = atlas.height;
    if (atlas.width < atlasWidth || atlas.height < atlasHeight) {
        error = "Atlas image is smaller than its metadata.";
        return false;
    }

    std::vector<int> body;
    if (!readIntArray(sprites, "body", body) || body.empty()) {
        error = jsonPath + " has no body frame list.";
        return false;
    }

    float pivotU = 0.5f;
    float pivotV = 1.0f;
    if (sprites.contains("pivot") && sprites["pivot"].is_array() && sprites["pivot"].size() >= 2) {
        pivotU = clampValue(sprites["pivot"][0].get<float>(), 0.0f, 1.0f);
        pivotV = clampValue(sprites["pivot"][1].get<float>(), 0.0f, 1.0f);
    }
    imported.defaultPivotU = pivotU;
    imported.defaultPivotV = pivotV;

    std::map<std::string, std::vector<int>> emotionFrames;
    if (sprites.contains("emotions") && sprites["emotions"].is_object()) {
        for (const auto& member : sprites["emotions"].items()) {
            if (!member.value().is_array()) continue;
            std::vector<int> frames;
            for (const auto& entry : member.value()) {
                if (entry.is_number_integer()) frames.push_back(entry.get<int>());
            }
            if (!frames.empty()) emotionFrames[member.key()] = frames;
        }
    }

    if (!fsx::createDirectories(projectRoot)) {
        error = "Could not create the editable project folder.";
        return false;
    }
    imported.applyDefaultPivotToAll();

    auto writeSlot = [&](Emotion emotion, int direction, const ImageData& image,
                         std::string& writeError) {
        const std::string relativeSprite = spriteRelativePath(emotion, direction, "png");
        const std::string destination = fsx::join(projectRoot, relativeSprite);
        if (!fsx::createDirectories(fsx::parent(destination))) {
            writeError = "Could not create sprite folder.";
            return false;
        }
        std::string png;
        std::string encodeError;
        if (!encodePngRGBA(image.rgba.data(), image.width, image.height, png, encodeError)) {
            writeError = "Could not encode sprite: " + encodeError;
            return false;
        }
        if (!fsx::writeTextFile(destination, png, writeError)) return false;
        SpriteSlot& slot = imported.slot(emotion, direction);
        slot.relativePath = relativeSprite;
        slot.sourceWidth = image.width;
        slot.sourceHeight = image.height;
        slot.pivotU = pivotU;
        slot.pivotV = pivotV;
        slot.pivotOverridden = false;
        return true;
    };

    for (int d = 0; d < kDirectionCount; ++d) {
        const int bodyFrame = frameForDirection(body, d);
        ImageData bodyImage;
        if (!cropFrame(atlas, bodyFrame, columns, frameWidth, frameHeight, bodyImage)) {
            result.warnings.push_back("Body frame " + std::to_string(bodyFrame) +
                                      " is outside the atlas and was skipped.");
            continue;
        }
        std::string writeError;
        if (!writeSlot(Emotion::Normal, d, bodyImage, writeError)) {
            error = writeError;
            return false;
        }

        for (int e = 1; e < kEmotionCount; ++e) {
            const Emotion emotion = static_cast<Emotion>(e);
            auto found = emotionFrames.find(emotionKey(emotion));
            if (found == emotionFrames.end()) continue;
            const int frame = frameForDirection(found->second, d);
            ImageData layer;
            if (!cropFrame(atlas, frame, columns, frameWidth, frameHeight, layer)) continue;
            ImageData composed = bodyImage;
            compositeOver(composed, layer);
            if (!writeSlot(emotion, d, composed, writeError)) {
                error = writeError;
                return false;
            }
        }
    }

    if (!json.contains("kart") || !json["kart"].is_string()) {
        result.kartId.clear();
    } else {
        result.kartId = json["kart"].get<std::string>();
    }

    if (json.contains("icon") && json["icon"].is_string()) {
        const std::string iconName = json["icon"].get<std::string>();
        const std::string iconSource = fsx::join(jsonDir, iconName);
        if (fsx::exists(iconSource)) {
            std::string extension = fsx::extension(iconSource);
            if (!isSupportedImageExtension(extension)) extension = "png";
            const std::string iconRelative = "icon." + extension;
            if (fsx::copyFile(iconSource, fsx::join(projectRoot, iconRelative), true)) {
                imported.iconFile = iconRelative;
            }
        }
    }

    if (!fsx::writeTextFile(fsx::join(projectRoot, "character.json"),
                            characterToJson(imported), error)) {
        return false;
    }

    result.sourcePackRoot = fsx::absolute(packRoot);
    result.characterRelativePath = relative;
    result.projectRoot = fsx::absolute(projectRoot);
    result.characterId = imported.id;
    result.atlasFileName = atlasFileName;
    out = imported;
    error.clear();
    return true;
}

} // namespace sdk
