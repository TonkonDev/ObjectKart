#include "core/Project.h"

#include "assets/ImageIO.h"
#include "assets/PngWrite.h"

#include "assets/ImageIO.h"
#include "platform/PathUtil.h"

#include <algorithm>

namespace sdk {

std::string Project::fsxJoin(const std::string& a, const std::string& b)
{
    return fsx::join(a, b);
}

bool Project::createNew(const std::string& directory, const std::string& id, const std::string& name,
                        std::string& error)
{
    if (directory.empty()) {
        error = "Choose a folder for the new character.";
        return false;
    }
    const std::string cleanId = fsx::sanitizeName(id.empty() ? name : id);
    const std::string folder = fsx::join(directory, cleanId);
    if (fsx::exists(fsx::join(folder, "character.json"))) {
        error = "A character project already exists in that folder.";
        return false;
    }
    if (!fsx::createDirectories(folder)) {
        error = "Folder could not be created.";
        return false;
    }

    character = Character();
    character.id = cleanId;
    character.name = name.empty() ? cleanId : name;
    character.applyDefaultPivotToAll();
    root = fsx::absolute(folder);
    dirty = true;
    clearHistory();
    return save(error);
}

bool Project::open(const std::string& directory, std::string& error)
{
    const std::string path = fsx::join(directory, "character.json");
    std::string text;
    if (!fsx::readTextFile(path, text, error)) {
        error = "Cannot open character.json in that folder.";
        return false;
    }
    Character loaded;
    const LoadResult result = characterFromJson(text, loaded);
    if (!result.ok) {
        error = result.error;
        return false;
    }
    character = loaded;
    root = fsx::absolute(directory);
    dirty = false;
    clearHistory();
    lastError.clear();
    return true;
}

bool Project::save(std::string& error)
{
    if (root.empty()) {
        error = "The project has no folder yet.";
        return false;
    }
    if (!fsx::createDirectories(root)) {
        error = "Project folder could not be created.";
        return false;
    }
    const std::string text = characterToJson(character);
    if (!fsx::writeTextFile(metadataPath(), text, error)) return false;
    dirty = false;
    return true;
}

bool Project::exportEnginePack(const std::string& packDirectory, const EnginePackOptions& options,
                               EnginePackResult& result, std::string& error)
{
    return writeEnginePack(character, root, packDirectory, options, result, error);
}

bool Project::setIcon(const std::string& sourcePath, std::string& error)
{
    if (root.empty()) {
        error = "Create or open a character first.";
        return false;
    }
    int width = 0;
    int height = 0;
    if (!readImageSize(sourcePath, width, height)) {
        error = "That file is not a readable image.";
        return false;
    }
    std::string extension = fsx::extension(sourcePath);
    if (!isSupportedImageExtension(extension)) extension = "png";
    const std::string relative = "icon." + extension;
    if (!fsx::createDirectories(root)) {
        error = "Project folder could not be created.";
        return false;
    }
    if (!fsx::copyFile(sourcePath, fsx::join(root, relative), true)) {
        error = "Could not copy the icon into the project.";
        return false;
    }
    if (!character.iconFile.empty() && character.iconFile != relative) {
        fsx::removeFile(fsx::join(root, character.iconFile));
    }
    character.iconFile = relative;
    dirty = true;
    return true;
}

void Project::clearIcon()
{
    if (character.iconFile.empty()) return;
    if (!root.empty()) fsx::removeFile(fsx::join(root, character.iconFile));
    character.iconFile.clear();
    dirty = true;
}

std::string Project::iconAbsolutePath() const
{
    if (character.iconFile.empty() || root.empty()) return std::string();
    return fsx::join(root, character.iconFile);
}

std::string Project::slotAbsolutePath(Emotion emotion, int direction) const
{
    const SpriteSlot& s = character.slot(emotion, direction);
    if (!s.hasSprite() || root.empty()) return std::string();
    return fsx::join(root, s.relativePath);
}

bool Project::slotFileExists(Emotion emotion, int direction) const
{
    const std::string path = slotAbsolutePath(emotion, direction);
    return !path.empty() && fsx::exists(path);
}

bool Project::importSprite(Emotion emotion, int direction, const std::string& sourcePath,
                           std::string& error, bool* replacedExisting, bool recordUndo)
{
    if (root.empty()) {
        error = "Create or open a character project first.";
        return false;
    }
    const std::string ext = fsx::extension(sourcePath);
    if (!isSupportedImageExtension(ext)) {
        error = "Unsupported image format. Use PNG, TGA, BMP or JPEG.";
        return false;
    }
    if (!fsx::exists(sourcePath)) {
        error = "File is missing: " + fsx::fileName(sourcePath);
        return false;
    }
    int width = 0;
    int height = 0;
    if (!readImageSize(sourcePath, width, height)) {
        error = "Image could not be loaded: " + fsx::fileName(sourcePath);
        return false;
    }

    SpriteSlot& target = character.slot(emotion, direction);
    const bool hadSprite = target.hasSprite();
    if (replacedExisting) *replacedExisting = hadSprite;

    if (recordUndo) pushUndo(std::string("Import ") + emotionDisplayName(emotion) + " " +
                             directionInfo(direction).name);

    const std::string oldPath = hadSprite ? fsx::join(root, target.relativePath) : std::string();
    const std::string relative = spriteRelativePath(emotion, direction, ext);
    const std::string destination = fsx::join(root, relative);

    if (!fsx::copyFile(sourcePath, destination, true)) {
        error = "Could not copy the image into the project folder.";
        return false;
    }
    // A replaced sprite that used another extension must not linger on disk.
    if (!oldPath.empty() && fsx::absolute(oldPath) != fsx::absolute(destination)) {
        fsx::removeFile(oldPath);
    }

    target.relativePath = relative;
    target.sourceWidth = width;
    target.sourceHeight = height;
    if (!target.pivotOverridden) {
        target.pivotU = character.defaultPivotU;
        target.pivotV = character.defaultPivotV;
    }
    dirty = true;
    return true;
}

bool Project::removeSprite(Emotion emotion, int direction, std::string& error, bool recordUndo)
{
    SpriteSlot& target = character.slot(emotion, direction);
    if (!target.hasSprite()) {
        error = "That direction is already empty.";
        return false;
    }
    if (recordUndo) pushUndo(std::string("Remove ") + emotionDisplayName(emotion) + " " +
                             directionInfo(direction).name);

    const std::string path = fsx::join(root, target.relativePath);
    if (fsx::exists(path)) fsx::removeFile(path);
    target = SpriteSlot();
    dirty = true;
    error.clear();
    return true;
}

bool Project::fillSymmetricalSprites(std::string& error, int* filledCount)
{
    if (filledCount) *filledCount = 0;
    if (root.empty()) {
        error = "Create or open a character project first.";
        return false;
    }

    int possible = 0;
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            const int mirror = (kDirectionCount - d) % kDirectionCount;
            if (mirror == d) continue;
            if (character.slot(static_cast<Emotion>(e), d).hasSprite()) continue;
            if (!character.slot(static_cast<Emotion>(e), mirror).hasSprite()) continue;
            ++possible;
        }
    }
    if (possible == 0) {
        error = "No empty mirrored slots to fill. Import at least one side first.";
        return false;
    }

    pushUndo("Fill symmetrical sprites");
    int filled = 0;
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            const int mirror = (kDirectionCount - d) % kDirectionCount;
            if (mirror == d) continue;
            SpriteSlot& target = character.slot(static_cast<Emotion>(e), d);
            if (target.hasSprite()) continue;
            const SpriteSlot& sourceSlot = character.slot(static_cast<Emotion>(e), mirror);
            if (!sourceSlot.hasSprite()) continue;

            const std::string sourcePath = slotAbsolutePath(static_cast<Emotion>(e), mirror);
            ImageData image;
            std::string loadError;
            if (!loadImageRGBA(sourcePath, image, loadError)) {
                error = "Could not read mirrored sprite: " + loadError;
                return false;
            }

            std::vector<std::uint8_t> flipped(image.rgba.size());
            for (int y = 0; y < image.height; ++y) {
                for (int x = 0; x < image.width; ++x) {
                    const size_t sourceIndex =
                        (static_cast<size_t>(y) * image.width + (image.width - 1 - x)) * 4u;
                    const size_t destIndex =
                        (static_cast<size_t>(y) * image.width + x) * 4u;
                    flipped[destIndex + 0] = image.rgba[sourceIndex + 0];
                    flipped[destIndex + 1] = image.rgba[sourceIndex + 1];
                    flipped[destIndex + 2] = image.rgba[sourceIndex + 2];
                    flipped[destIndex + 3] = image.rgba[sourceIndex + 3];
                }
            }

            std::string encoded;
            std::string encodeError;
            if (!encodePngRGBA(flipped.data(), image.width, image.height, encoded, encodeError)) {
                error = "Could not encode mirrored sprite: " + encodeError;
                return false;
            }

            const std::string relative = spriteRelativePath(static_cast<Emotion>(e), d, "png");
            const std::string destination = fsx::join(root, relative);
            std::string writeError;
            if (!fsx::writeTextFile(destination, encoded, writeError)) {
                error = "Could not write mirrored sprite: " + writeError;
                return false;
            }

            target.relativePath = relative;
            target.sourceWidth = image.width;
            target.sourceHeight = image.height;
            if (sourceSlot.pivotOverridden) {
                target.pivotU = 1.0f - sourceSlot.pivotU;
                target.pivotV = sourceSlot.pivotV;
                target.pivotOverridden = true;
            } else {
                target.pivotU = character.defaultPivotU;
                target.pivotV = character.defaultPivotV;
                target.pivotOverridden = false;
            }
            ++filled;
        }
    }

    if (filled == 0) {
        error = "No empty mirrored slots could be filled.";
        return false;
    }
    dirty = true;
    if (filledCount) *filledCount = filled;
    error.clear();
    return true;
}

bool Project::applyImportPlan(const ImportPlan& plan, std::string& error)
{
    if (plan.assignments.empty()) {
        error = "Nothing to import.";
        return false;
    }
    pushUndo("Bulk import");
    int imported = 0;
    for (const ImportAssignment& assignment : plan.assignments) {
        std::string importError;
        if (!importSprite(assignment.emotion, assignment.direction, assignment.sourcePath,
                          importError, nullptr, false)) {
            error = fsx::fileName(assignment.sourcePath) + ": " + importError;
            return false;
        }
        ++imported;
    }
    if (imported == 0) {
        error = "No images were imported.";
        return false;
    }
    error.clear();
    return true;
}

void Project::setSlotPivot(Emotion emotion, int direction, float u, float v, bool overridePivot)
{
    SpriteSlot& s = character.slot(emotion, direction);
    s.pivotU = std::max(0.0f, std::min(1.0f, u));
    s.pivotV = std::max(0.0f, std::min(1.0f, v));
    s.pivotOverridden = overridePivot;
    if (!overridePivot) {
        s.pivotU = character.defaultPivotU;
        s.pivotV = character.defaultPivotV;
    }
    dirty = true;
}

void Project::setDefaultPivot(float u, float v)
{
    character.defaultPivotU = std::max(0.0f, std::min(1.0f, u));
    character.defaultPivotV = std::max(0.0f, std::min(1.0f, v));
    for (int e = 0; e < kEmotionCount; ++e) {
        for (int d = 0; d < kDirectionCount; ++d) {
            SpriteSlot& s = character.slot(static_cast<Emotion>(e), d);
            if (!s.pivotOverridden) {
                s.pivotU = character.defaultPivotU;
                s.pivotV = character.defaultPivotV;
            }
        }
    }
    dirty = true;
}

void Project::copyPivotToDirectionAllEmotions(int direction)
{
    const float u = pivotU(character, character.slot(Emotion::Normal, direction));
    const float v = pivotV(character, character.slot(Emotion::Normal, direction));
    for (int e = 0; e < kEmotionCount; ++e) {
        SpriteSlot& s = character.slot(static_cast<Emotion>(e), direction);
        s.pivotU = u;
        s.pivotV = v;
        s.pivotOverridden = true;
    }
    dirty = true;
}

void Project::pushUndo(const std::string& label)
{
    Snapshot snapshot;
    snapshot.label = label;
    snapshot.character = character;
    undo_.push_back(std::move(snapshot));
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
}

void Project::undo()
{
    if (undo_.empty()) return;
    Snapshot current;
    current.label = undo_.back().label;
    current.character = character;
    redo_.push_back(std::move(current));
    character = undo_.back().character;
    undo_.pop_back();
    dirty = true;
}

void Project::redo()
{
    if (redo_.empty()) return;
    Snapshot current;
    current.label = redo_.back().label;
    current.character = character;
    undo_.push_back(std::move(current));
    character = redo_.back().character;
    redo_.pop_back();
    dirty = true;
}

void Project::clearHistory()
{
    undo_.clear();
    redo_.clear();
}

} // namespace sdk
