// Actions and modal windows for the editor. Split out of App.cpp to keep the
// main UI file readable.

#include "ui/App.h"

#include "assets/ImageIO.h"
#include "core/EngineImport.h"
#include "platform/FileDialog.h"
#include "platform/PathUtil.h"

#include "imgui.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

namespace sdk {
namespace {

const ImVec4 kAccent(0.36f, 0.72f, 0.98f, 1.0f);
const ImVec4 kGood(0.42f, 0.80f, 0.50f, 1.0f);
const ImVec4 kWarn(0.95f, 0.72f, 0.30f, 1.0f);
const ImVec4 kBad(0.92f, 0.42f, 0.40f, 1.0f);
const ImVec4 kMuted(0.55f, 0.58f, 0.63f, 1.0f);

ImTextureID toTex(unsigned int texture)
{
    return reinterpret_cast<ImTextureID>(static_cast<intptr_t>(texture));
}

std::string joinLines(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines) {
        if (!text.empty()) text += "\n";
        text += line;
    }
    return text;
}

std::vector<std::string> splitLines(const char* text)
{
    std::vector<std::string> lines;
    std::istringstream stream(text ? text : "");
    std::string line;
    while (std::getline(stream, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t start = 0;
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
        line = line.substr(start);
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

int freeDirection(const std::vector<App::BulkRow>& rows, int emotion)
{
    std::set<int> used;
    for (const App::BulkRow& row : rows) {
        if (row.emotion == emotion) used.insert(row.direction);
    }
    for (int d = 0; d < kDirectionCount; ++d) {
        if (used.count(d) == 0) return d;
    }
    return 0;
}

float clampValue(float value, float lo, float hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

// Finds kart.json files below a packs folder without following huge trees.
void collectKartFiles(const std::string& dir, int depth, std::vector<std::string>& out)
{
    if (depth < 0) return;
    std::vector<fsx::DirItem> items;
    std::string error;
    if (!fsx::listDirectory(dir, items, error)) return;
    for (const fsx::DirItem& item : items) {
        if (item.name.empty() || item.name[0] == '.') continue;
        const std::string full = fsx::join(dir, item.name);
        if (item.isDirectory) {
            if (depth > 0) collectKartFiles(full, depth - 1, out);
        } else if (item.name == "kart.json") {
            out.push_back(full);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Selection and single-sprite actions
// ---------------------------------------------------------------------------

void App::selectDirection(int direction, bool syncCamera)
{
    direction_ = std::max(0, std::min(kDirectionCount - 1, direction));
    if (syncCamera) syncCameraToDirection();
}

void App::syncCameraToDirection()
{
    camera_.azimuthDegrees = static_cast<float>(direction_) * kDegreesPerDirection;
    camera_.autoRotate = false;
}

std::string App::selectedSpritePath() const
{
    return project_.slotAbsolutePath(emotion_, direction_);
}

void App::importIntoSelected()
{
    if (project_.root.empty()) {
        setStatus("Create or open a character first.");
        return;
    }
    std::string file;
    if (!openImageFile(file, "Import sprite")) return;
    importFilesIntoSelection({file});
}

void App::replaceSelected()
{
    if (project_.root.empty()) return;
    std::vector<std::string> files;
    if (!openImageFiles(files, false, "Replace sprite") || files.empty()) return;
    importFilesIntoSelection({files.front()});
}

void App::importFilesIntoSelection(const std::vector<std::string>& files)
{
    if (project_.root.empty() || files.empty()) return;

    if (files.size() > 1) {
        bulkMode_ = 0;
        bulkEmotion_ = static_cast<int>(emotion_);
        bulkRows_.clear();
        bulkUnsupported_.clear();
        bulkUnrecognised_.clear();
        for (const std::string& file : files) {
            if (!isSupportedImageExtension(fsx::extension(file))) {
                bulkUnsupported_.push_back(fsx::fileName(file));
                continue;
            }
            BulkRow row;
            row.path = file;
            row.emotion = static_cast<int>(emotion_);
            Emotion detectedEmotion = emotion_;
            int detectedDirection = 0;
            if (parseSpriteFileName(fsx::stem(file), detectedEmotion, detectedDirection)) {
                row.direction = detectedDirection;
            } else {
                row.direction = freeDirection(bulkRows_, row.emotion);
            }
            bulkRows_.push_back(row);
        }
        rebuildBulkSummary();
        showBulk_ = true;
        return;
    }

    const std::string& file = files.front();
    const SpriteSlot& slot = project_.character.slot(emotion_, direction_);
    const bool replacing = slot.hasSprite();
    const std::string destination = project_.slotAbsolutePath(emotion_, direction_);
    std::string error;
    bool replaced = false;
    if (!project_.importSprite(emotion_, direction_, file, error, &replaced)) {
        setStatus(error);
        return;
    }
    (void)destination;
    textures_.clear();
    reportDirty_ = true;
    setStatus(replacing ? ("Replaced " + fsx::fileName(file) + " (Ctrl+Z to undo)")
                        : ("Imported " + fsx::fileName(file)));
}

void App::removeSelected()
{
    const SpriteSlot& slot = project_.character.slot(emotion_, direction_);
    if (!slot.hasSprite()) {
        setStatus("That direction is already empty.");
        return;
    }
    const std::string removed = slot.relativePath;
    std::string error;
    if (!project_.removeSprite(emotion_, direction_, error)) {
        setStatus(error);
        return;
    }
    textures_.clear();
    reportDirty_ = true;
    setStatus("Removed " + fsx::fileName(removed) + " (Ctrl+Z to undo)");
}

void App::jumpToNextMissing()
{
    if (project_.root.empty()) return;
    const int start = static_cast<int>(emotion_) * kDirectionCount + direction_;
    for (int step = 1; step <= kSpriteSlotCount; ++step) {
        const int flat = (start + step) % kSpriteSlotCount;
        const Emotion emotion = static_cast<Emotion>(flat / kDirectionCount);
        const int direction = flat % kDirectionCount;
        if (!project_.character.slot(emotion, direction).hasSprite()) {
            emotion_ = emotion;
            selectDirection(direction);
            setStatus("Jumped to the next empty direction.");
            return;
        }
    }
    setStatus("All 64 sprites are present.");
}

// ---------------------------------------------------------------------------
// Project actions
// ---------------------------------------------------------------------------

void App::saveProject(bool saveAs)
{
    if (project_.root.empty() || saveAs) {
        std::string path;
        const std::string suggestion = (project_.character.id.empty() ? "character" : project_.character.id) + ".json";
        if (!saveJsonFile(path, suggestion, "Save character metadata")) return;
        project_.root = fsx::absolute(fsx::parent(path));
        project_.character.id = fsx::sanitizeName(fsx::stem(path));
    }
    std::string error;
    if (!project_.save(error)) {
        setStatus("Save failed: " + error);
        return;
    }
    reportDirty_ = true;
    setStatus("Saved " + project_.metadataPath());
}

bool App::loadProject(const std::string& folder, std::string& error)
{
    if (!project_.open(folder, error)) return false;
    clearLinkedPack();
    textures_.clear();
    reportDirty_ = true;
    fit2D_ = true;
    setStatus("Opened " + project_.character.name);
    return true;
}

void App::openProject()
{
    std::string path;
    if (!openJsonFile(path, "Open character metadata")) return;
    std::string error;
    if (!loadProject(fsx::parent(path), error)) setStatus("Open failed: " + error);
}

void App::newProjectNow()
{
    std::string error;
    if (!project_.createNew(std::string(newFolder_), newId_, newName_, error)) {
        setStatus("Could not create character: " + error);
        return;
    }
    clearLinkedPack();
    textures_.clear();
    reportDirty_ = true;
    emotion_ = Emotion::Normal;
    selectDirection(0);
    fit2D_ = true;
    showNewCharacter_ = false;
    setStatus("Created " + project_.character.name + " in " + project_.root);
}

void App::exportProject()
{
    if (project_.root.empty()) {
        setStatus("Create or open a character first.");
        return;
    }
    if (project_.character.importedCount() == 0) {
        setStatus("Import at least one sprite before exporting.");
        return;
    }
    if (!linkedPackRoot_.empty() &&
        fsx::exists(fsx::join(linkedPackRoot_, "manifest.json"))) {
        doExport(linkedPackRoot_);
        return;
    }
    std::string folder;
    if (!pickFolder(folder, "Choose where to export the game pack")) return;
    pendingExportFolder_ = folder;
    const std::string packId = sanitizePackId(packIdEdit_);
    if (fsx::exists(fsx::join(fsx::join(folder, packId), "manifest.json"))) {
        showExportConfirm_ = true;
        return;
    }
    doExport(folder);
}

bool App::doExport(const std::string& directory)
{
    EnginePackOptions options;
    options.packId = sanitizePackId(packIdEdit_);
    options.packName = packNameEdit_;

    const bool toLinkedPack =
        !linkedPackRoot_.empty() &&
        fsx::absolute(directory) == fsx::absolute(linkedPackRoot_);
    std::string packDirectory = fsx::join(directory, options.packId);
    Pack targetPack;
    if (toLinkedPack) {
        packDirectory = linkedPackRoot_;
        std::string loadError;
        if (!targetPack.load(linkedPackRoot_, loadError) && packOpen_ &&
            fsx::absolute(pack_.root) == fsx::absolute(linkedPackRoot_)) {
            targetPack = pack_;
        }
        if (!targetPack.id.empty()) {
            options.packId = targetPack.id;
            options.packName = targetPack.name;
            options.packVersion = targetPack.version;
            options.packGameVersion = targetPack.gameVersion;
        }
        options.characterId = linkedCharacterId_;
        options.characterPath = linkedCharacterPath_;
        options.atlasFileName = linkedAtlasFileName_;
        options.kartId = linkedKartId_;
    }

    EnginePackResult result;
    std::string error;
    if (!project_.exportEnginePack(packDirectory, options, result, error)) {
        setStatus("Export failed: " + error);
        return false;
    }
    if (toLinkedPack) {
        linkedCharacterPath_ = result.characterRelativePath;
        linkedCharacterId_ = result.characterId;
        linkedAtlasFileName_ = result.atlasFileName;
        if (packOpen_ && fsx::absolute(pack_.root) == fsx::absolute(packDirectory)) {
            openPackRoot(packDirectory);
        }
    }

    std::string report = "Sprite sheet \"" + result.atlasFileName + "\"\n" +
                         std::to_string(result.columns) + " x " + std::to_string(result.rows) +
                         " frames of " + std::to_string(result.frameWidth) + " x " +
                         std::to_string(result.frameHeight) + " px  (";
    report += std::to_string(result.atlasWidth) + " x " + std::to_string(result.atlasHeight) +
              " px, " + std::to_string(result.cellCount) + " sprites)\n";
    report += "Pack written to:\n" + packDirectory + "\n";
    if (!result.warning.empty()) report += "\nWarning: " + result.warning + "\n";

    if (installToGame_) {
        if (gameContentRoot_.empty()) {
            report += "\nThe game's Content folder was not found, so nothing was installed.\n"
                      "Use Open in the game folder or copy the pack into Content/Packs; "
                      "packs there are detected automatically.";
        } else if (!installEnginePack(packDirectory, gameContentRoot_, options.packId, error)) {
            report += "\nInstall into the game failed: " + error;
        } else {
            report += "\nInstalled into the game:\n" +
                      fsx::join(fsx::join(gameContentRoot_, "Packs"), options.packId) +
                      "\nThe game detects packs in Content/Packs automatically.\n"
                      "Restart the game to see the character in the racer list.";
            if (gameContentRoot_.find("Build") != std::string::npos) {
                report += "\n\nNote: building the game copies the repository Content over "
                          "Build/Content, so install again after a rebuild.";
            }
        }
    }

    exportDoneText_ = report;
    showExportDone_ = true;
    setStatus("Exported " + result.atlasFileName);
    return true;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

void App::ensureReport()
{
    if (!reportDirty_) return;
    report_ = validateCharacter(project_.character, project_.root);
    reportDirty_ = false;
}

void App::runValidation()
{
    reportDirty_ = true;
    ensureReport();
    showValidation_ = true;
}

// ---------------------------------------------------------------------------
// Bulk import
// ---------------------------------------------------------------------------

void App::beginBulkEmotionImport()
{
    std::vector<std::string> files;
    if (!openImageFiles(files, true, "Select 16 direction images")) return;
    if (files.empty()) return;

    bulkMode_ = 0;
    bulkEmotion_ = static_cast<int>(emotion_);
    bulkRows_.clear();
    bulkUnsupported_.clear();
    bulkUnrecognised_.clear();

    for (const std::string& file : files) {
        if (!isSupportedImageExtension(fsx::extension(file))) {
            bulkUnsupported_.push_back(fsx::fileName(file));
            continue;
        }
        BulkRow row;
        row.path = file;
        row.emotion = static_cast<int>(emotion_);
        Emotion detectedEmotion = emotion_;
        int detectedDirection = 0;
        if (parseSpriteFileName(fsx::stem(file), detectedEmotion, detectedDirection)) {
            row.direction = detectedDirection;
        } else {
            row.direction = freeDirection(bulkRows_, row.emotion);
            bulkUnrecognised_.push_back(fsx::fileName(file));
        }
        bulkRows_.push_back(row);
    }
    rebuildBulkSummary();
    showBulk_ = true;
}

void App::beginBulkDirectoryImport()
{
    std::string folder;
    if (!pickFolder(folder, "Choose character sprite folder")) return;

    std::vector<std::string> files;
    std::string error;
    if (!scanCharacterDirectory(folder, files, error)) {
        setStatus("Cannot read that folder: " + error);
        return;
    }
    if (files.empty()) {
        setStatus("No image files were found in that folder.");
        return;
    }

    const ImportPlan plan = planDirectoryImport(project_.character, files);
    bulkMode_ = 1;
    bulkRows_.clear();
    bulkUnsupported_ = plan.unsupported;
    bulkUnrecognised_ = plan.unrecognised;
    for (const ImportAssignment& assignment : plan.assignments) {
        BulkRow row;
        row.path = assignment.sourcePath;
        row.emotion = static_cast<int>(assignment.emotion);
        row.direction = assignment.direction;
        row.enabled = !assignment.duplicate;
        bulkRows_.push_back(row);
    }
    if (bulkRows_.empty()) {
        setStatus("No files matched the naming convention (for example normal_00.png).");
        return;
    }
    rebuildBulkSummary();
    showBulk_ = true;
}

void App::rebuildBulkSummary()
{
    bulkNotes_.clear();
    bulkDuplicateCount_ = 0;
    bulkReplacementCount_ = 0;
    bulkMissingCount_ = 0;

    std::map<int, std::string> occupied;
    std::map<int, int> perEmotion;
    for (const BulkRow& row : bulkRows_) {
        if (!row.enabled) continue;
        const int key = row.emotion * kDirectionCount + row.direction;
        if (occupied.count(key) != 0) {
            ++bulkDuplicateCount_;
            bulkNotes_.push_back(fsx::fileName(occupied[key]) + " and " + fsx::fileName(row.path) +
                                 " both target " + emotionDisplayName(static_cast<Emotion>(row.emotion)) +
                                 " " + std::to_string(row.direction) + ".");
            continue;
        }
        occupied[key] = row.path;
        perEmotion[row.emotion] += 1;
        if (project_.character.slot(static_cast<Emotion>(row.emotion), row.direction).hasSprite()) {
            ++bulkReplacementCount_;
        }
    }

    for (const auto& entry : perEmotion) {
        const int missing = kDirectionCount - entry.second;
        if (missing > 0) {
            bulkMissingCount_ += missing;
            bulkNotes_.push_back(std::string(emotionDisplayName(static_cast<Emotion>(entry.first))) + ": " +
                                 std::to_string(missing) + " direction(s) will stay empty.");
        }
    }
}

void App::confirmBulkImport()
{
    ImportPlan plan;
    for (const BulkRow& row : bulkRows_) {
        if (!row.enabled) continue;
        ImportAssignment assignment;
        assignment.emotion = static_cast<Emotion>(row.emotion);
        assignment.direction = row.direction;
        assignment.sourcePath = row.path;
        plan.assignments.push_back(assignment);
    }
    std::string error;
    if (!project_.applyImportPlan(plan, error)) {
        setStatus("Import failed: " + error);
        return;
    }
    textures_.clear();
    reportDirty_ = true;
    showBulk_ = false;
    setStatus("Imported " + std::to_string(plan.assignments.size()) + " sprite(s).");
}

// ---------------------------------------------------------------------------
// Windows
// ---------------------------------------------------------------------------

void App::drawNewCharacterWindow()
{
    if (showNewCharacter_ && !ImGui::IsPopupOpen("New character")) {
        ImGui::OpenPopup("New character");
        if (newFolder_[0] == '\0') {
            std::snprintf(newFolder_, sizeof(newFolder_), "%s", fsx::currentDirectory().c_str());
        }
        if (newName_[0] == '\0') std::snprintf(newName_, sizeof(newName_), "My Character");
        if (newId_[0] == '\0') std::snprintf(newId_, sizeof(newId_), "my_character");
    }
    if (!ImGui::BeginPopupModal("New character", &showNewCharacter_,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextColored(kMuted, "Only sprite-related information is stored.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(360.0f);
    ImGui::InputText("Name", newName_, sizeof(newName_));
    ImGui::SetNextItemWidth(360.0f);
    ImGui::InputText("Folder id", newId_, sizeof(newId_));
    ImGui::TextColored(kMuted, "Characters are saved to: <folder>/<folder id>/");
    ImGui::SetNextItemWidth(360.0f);
    ImGui::InputText("Parent folder", newFolder_, sizeof(newFolder_));
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
        std::string folder;
        if (pickFolder(folder, "Choose where to create the character")) {
            std::snprintf(newFolder_, sizeof(newFolder_), "%s", folder.c_str());
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("Create", ImVec2(140.0f, 32.0f))) newProjectNow();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 32.0f))) {
        showNewCharacter_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::drawOverviewWindow()
{
    if (!showOverview_) return;
    ImGui::SetNextWindowSize(ImVec2(820.0f, 460.0f), ImGuiCond_Appearing);
    if (!ImGui::Begin("Sprite overview", &showOverview_)) {
        ImGui::End();
        return;
    }

    const int imported = project_.character.importedCount();
    ImGui::Text("Total: %d / %d sprites", imported, kSpriteSlotCount);
    ImGui::SameLine();
    if (ImGui::Button("Next missing")) jumpToNextMissing();
    ImGui::Spacing();

    for (int e = 0; e < kEmotionCount; ++e) {
        const Emotion emotion = static_cast<Emotion>(e);
        ImGui::TextColored(e == static_cast<int>(emotion_) ? kAccent : kMuted, "%s: %d/16",
                           emotionDisplayName(emotion), project_.character.importedCount(emotion));
        if (e != kEmotionCount - 1) ImGui::SameLine();
    }

    ImGui::Separator();
    if (ImGui::BeginTable("##overview", kDirectionCount + 1,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Emotion", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        for (int d = 0; d < kDirectionCount; ++d) {
            char header[4];
            std::snprintf(header, sizeof(header), "%02d", d);
            ImGui::TableSetupColumn(header, ImGuiTableColumnFlags_WidthFixed, 40.0f);
        }
        ImGui::TableHeadersRow();

        for (int e = 0; e < kEmotionCount; ++e) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(emotionDisplayName(static_cast<Emotion>(e)));
            for (int d = 0; d < kDirectionCount; ++d) {
                ImGui::TableSetColumnIndex(d + 1);
                const SpriteSlot& slot = project_.character.slot(static_cast<Emotion>(e), d);
                char label[4];
                std::snprintf(label, sizeof(label), "%02d", d);
                ImGui::PushID(e * kDirectionCount + d);
                if (slot.hasSprite()) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.44f, 0.28f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.54f, 0.34f, 1.0f));
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.40f, 0.20f, 0.20f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.50f, 0.26f, 0.26f, 1.0f));
                }
                if (ImGui::Button(label, ImVec2(34.0f, 26.0f))) {
                    emotion_ = static_cast<Emotion>(e);
                    selectDirection(d);
                }
                ImGui::PopStyleColor(2);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s %02d\n%s", emotionDisplayName(static_cast<Emotion>(e)), d,
                                      slot.hasSprite() ? slot.relativePath.c_str() : "empty");
                }
                if (slot.pivotOverridden) {
                    ImGui::SameLine(0.0f, -4.0f);
                    ImGui::TextColored(kAccent, ".");
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextColored(kMuted, "Green = imported, red = missing, blue dot = custom pivot.");
    ImGui::End();
}

void App::drawValidationWindow()
{
    if (!showValidation_) return;
    ImGui::SetNextWindowSize(ImVec2(700.0f, 460.0f), ImGuiCond_Appearing);
    if (!ImGui::Begin("Validation", &showValidation_)) {
        ImGui::End();
        return;
    }

    ensureReport();
    if (ImGui::Button("Check again")) {
        reportDirty_ = true;
        ensureReport();
    }
    ImGui::SameLine();
    ImGui::TextColored(report_.errorCount > 0 ? kBad : kGood, "%d error(s), %d warning(s)",
                       report_.errorCount, report_.warningCount);
    ImGui::Separator();

    ImGui::BeginChild("##issues");
    for (const ValidationIssue& issue : report_.issues) {
        const ImVec4 color = issue.severity == IssueSeverity::Error ? kBad : kWarn;
        ImGui::TextColored(color, issue.severity == IssueSeverity::Error ? "[error]" : "[warning]");
        ImGui::SameLine();
        ImGui::TextWrapped("%s", issue.message.c_str());
        if (issue.hasSlot()) {
            ImGui::SameLine();
            ImGui::PushID(&issue);
            if (ImGui::SmallButton("Show")) {
                emotion_ = static_cast<Emotion>(issue.emotion);
                selectDirection(issue.direction);
            }
            ImGui::PopID();
        }
    }
    if (report_.issues.empty()) {
        ImGui::TextColored(kGood, "No problems found.");
    }
    ImGui::EndChild();
    ImGui::TextColored(kMuted, "Warnings never block saving. Errors mean a sprite cannot be loaded.");
    ImGui::End();
}

void App::drawBulkImportWindow()
{
    if (showBulk_ && !ImGui::IsPopupOpen("Import sprites")) {
        ImGui::OpenPopup("Import sprites");
    }
    ImGui::SetNextWindowSize(ImVec2(820.0f, 560.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Import sprites", &showBulk_, ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    ImGui::TextColored(kMuted, bulkMode_ == 0
                                   ? "Assign every selected file to a direction. Nothing is imported until you confirm."
                                   : "Detected from the folder. Review the assignments before importing.");
    ImGui::Separator();

    if (!bulkUnsupported_.empty()) {
        ImGui::TextColored(kBad, "%d unsupported file(s) will be skipped:",
                           static_cast<int>(bulkUnsupported_.size()));
        for (const std::string& name : bulkUnsupported_) {
            ImGui::SameLine();
            ImGui::TextUnformatted(name.c_str());
        }
    }
    if (!bulkUnrecognised_.empty()) {
        ImGui::TextColored(kWarn, "%d file name(s) had no direction in the name and were assigned to a free slot.",
                           static_cast<int>(bulkUnrecognised_.size()));
    }

    ImGui::BeginChild("##rows", ImVec2(0.0f, 360.0f), ImGuiChildFlags_Border);
    if (ImGui::BeginTable("##mapping", 5,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Use", ImGuiTableColumnFlags_WidthFixed, 40.0f);
        ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Emotion", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableSetupColumn("Direction", ImGuiTableColumnFlags_WidthFixed, 130.0f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableHeadersRow();

        for (size_t i = 0; i < bulkRows_.size(); ++i) {
            BulkRow& row = bulkRows_[i];
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(i));

            ImGui::TableSetColumnIndex(0);
            ImGui::Checkbox("##use", &row.enabled);

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(fsx::fileName(row.path).c_str());

            ImGui::TableSetColumnIndex(2);
            ImGui::SetNextItemWidth(-1.0f);
            const char* emotions[kEmotionCount] = {"Normal", "Happy", "Scared", "Sad"};
            if (ImGui::Combo("##emotion", &row.emotion, emotions, kEmotionCount)) {
                rebuildBulkSummary();
            }

            ImGui::TableSetColumnIndex(3);
            ImGui::SetNextItemWidth(-1.0f);
            std::string directionLabel = std::to_string(row.direction) + "  " +
                                         directionInfo(row.direction).name;
            if (ImGui::BeginCombo("##direction", directionLabel.c_str())) {
                for (int d = 0; d < kDirectionCount; ++d) {
                    char label[64];
                    std::snprintf(label, sizeof(label), "%02d  %s", d, directionInfo(d).name);
                    if (ImGui::Selectable(label, d == row.direction)) {
                        row.direction = d;
                        rebuildBulkSummary();
                    }
                }
                ImGui::EndCombo();
            }

            ImGui::TableSetColumnIndex(4);
            const SpriteSlot& slot =
                project_.character.slot(static_cast<Emotion>(row.emotion), row.direction);
            if (!row.enabled) ImGui::TextColored(kMuted, "skipped");
            else if (slot.hasSprite()) ImGui::TextColored(kWarn, "replaces");
            else ImGui::TextColored(kGood, "new");

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    if (bulkDuplicateCount_ > 0) {
        ImGui::TextColored(kBad, "%d duplicate assignment(s) - fix them before importing.",
                           bulkDuplicateCount_);
    }
    if (bulkReplacementCount_ > 0) {
        ImGui::TextColored(kWarn, "%d existing sprite(s) will be replaced (undo is available).",
                           bulkReplacementCount_);
    }
    if (bulkMissingCount_ > 0) {
        ImGui::TextColored(kMuted, "%d direction(s) will stay empty.", bulkMissingCount_);
    }
    for (const std::string& note : bulkNotes_) {
        if (note.find("both target") != std::string::npos) ImGui::TextColored(kBad, "%s", note.c_str());
        else ImGui::TextColored(kMuted, "%s", note.c_str());
    }

    ImGui::Separator();
    ImGui::BeginDisabled(bulkDuplicateCount_ > 0 || bulkRows_.empty());
    if (ImGui::Button("Import", ImVec2(140.0f, 32.0f))) {
        confirmBulkImport();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 32.0f))) {
        showBulk_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::drawExportDone()
{
    if (showExportDone_ && !ImGui::IsPopupOpen("Export complete")) {
        ImGui::OpenPopup("Export complete");
    }
    if (!ImGui::BeginPopupModal("Export complete", &showExportDone_,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextWrapped("%s", exportDoneText_.c_str());
    ImGui::Spacing();
    if (ImGui::Button("OK", ImVec2(120.0f, 30.0f))) {
        showExportDone_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::drawExportConfirm()
{
    if (showExportConfirm_ && !ImGui::IsPopupOpen("Export over existing pack")) {
        ImGui::OpenPopup("Export over existing pack");
    }
    if (!ImGui::BeginPopupModal("Export over existing pack", &showExportConfirm_,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextWrapped("That pack folder already exists. Replace its files?");
    ImGui::TextColored(kMuted, "%s", pendingExportFolder_.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Replace", ImVec2(130.0f, 30.0f))) {
        doExport(pendingExportFolder_);
        showExportConfirm_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(110.0f, 30.0f))) {
        showExportConfirm_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Pack editor
// ---------------------------------------------------------------------------

void App::refreshPackList()
{
    if (gameContentRoot_.empty()) gameContentRoot_ = findGameContentRoot();
    packFolders_ = Pack::discover(gameContentRoot_);
    if (packFolders_.empty()) {
        packFolders_ = Pack::discover(fsx::join(fsx::currentDirectory(), "Content"));
    }
}

void App::clearLinkedPack()
{
    linkedPackRoot_.clear();
    linkedCharacterPath_.clear();
    linkedAtlasFileName_.clear();
    linkedKartId_.clear();
    linkedCharacterId_.clear();
}

void App::syncPackEditors()
{
    std::snprintf(packEditorIdEdit_, sizeof(packEditorIdEdit_), "%s", pack_.id.c_str());
    std::snprintf(packEditorNameEdit_, sizeof(packEditorNameEdit_), "%s", pack_.name.c_str());
    std::snprintf(packVersionEdit_, sizeof(packVersionEdit_), "%s", pack_.version.c_str());
    std::snprintf(packGameVersionEdit_, sizeof(packGameVersionEdit_), "%s",
                  pack_.gameVersion.c_str());
    std::snprintf(packAuthorEdit_, sizeof(packAuthorEdit_), "%s", pack_.author.c_str());
    std::snprintf(packDescriptionEdit_, sizeof(packDescriptionEdit_), "%s",
                  pack_.description.c_str());
    std::snprintf(packSoundsEdit_, sizeof(packSoundsEdit_), "%s", pack_.sounds.c_str());
    std::snprintf(packMusicEdit_, sizeof(packMusicEdit_), "%s", pack_.music.c_str());

    const std::string dependencies = joinLines(pack_.dependencies);
    std::snprintf(packDependenciesEdit_, sizeof(packDependenciesEdit_), "%s", dependencies.c_str());
    const std::string characters = joinLines(pack_.characters);
    std::snprintf(packCharactersEdit_, sizeof(packCharactersEdit_), "%s", characters.c_str());
    const std::string karts = joinLines(pack_.karts);
    std::snprintf(packKartsEdit_, sizeof(packKartsEdit_), "%s", karts.c_str());
    const std::string tracks = joinLines(pack_.tracks);
    std::snprintf(packTracksEdit_, sizeof(packTracksEdit_), "%s", tracks.c_str());
    const std::string items = joinLines(pack_.items);
    std::snprintf(packItemsEdit_, sizeof(packItemsEdit_), "%s", items.c_str());
}

void App::openPackRoot(const std::string& folder)
{
    std::string error;
    if (!pack_.load(folder, error)) {
        packStatus_ = "Open pack failed: " + error;
        return;
    }
    packOpen_ = true;
    packDirty_ = false;
    syncPackEditors();
    packStatus_ = "Opened " + pack_.name;
}

void App::savePackEditor()
{
    if (!packOpen_) return;
    pack_.id = packEditorIdEdit_;
    pack_.name = packEditorNameEdit_;
    pack_.version = packVersionEdit_;
    pack_.gameVersion = packGameVersionEdit_;
    pack_.author = packAuthorEdit_;
    pack_.description = packDescriptionEdit_;
    pack_.sounds = packSoundsEdit_;
    pack_.music = packMusicEdit_;
    pack_.dependencies = splitLines(packDependenciesEdit_);
    pack_.characters = splitLines(packCharactersEdit_);
    pack_.karts = splitLines(packKartsEdit_);
    pack_.tracks = splitLines(packTracksEdit_);
    pack_.items = splitLines(packItemsEdit_);

    if (pack_.id.empty()) {
        packStatus_ = "Pack id cannot be empty.";
        return;
    }
    std::string error;
    if (!pack_.save(error)) {
        packStatus_ = "Save failed: " + error;
        return;
    }
    packDirty_ = false;
    packStatus_ = "Saved " + fsx::join(pack_.root, "manifest.json");
    refreshPackList();
    setStatus(packStatus_);
}

void App::newPackNow()
{
    std::string error;
    if (!pack_.create(std::string(newPackFolder_), newPackId_, newPackName_, error)) {
        packStatus_ = "Could not create pack: " + error;
        return;
    }
    packOpen_ = true;
    packDirty_ = false;
    syncPackEditors();
    showNewPack_ = false;
    packStatus_ = "Created " + pack_.name;
    refreshPackList();
    ImGui::CloseCurrentPopup();
}

void App::choosePackImage(bool coverImage)
{
    if (!packOpen_) return;
    std::string file;
    if (!openImageFile(file, coverImage ? "Choose pack cover" : "Choose pack icon")) return;
    std::string error;
    if (!pack_.setImage(coverImage, file, error)) {
        packStatus_ = error;
        return;
    }
    packDirty_ = true;
    textures_.clear();
    packStatus_ = std::string(coverImage ? "Cover" : "Icon") + " set to " + fsx::fileName(file);
}

void App::addCurrentCharacterToPack()
{
    if (!packOpen_) {
        packStatus_ = "Open a pack first.";
        return;
    }
    if (project_.root.empty() || project_.character.importedCount() == 0) {
        packStatus_ = "Open or create a character with sprites first.";
        return;
    }

    EnginePackOptions options;
    options.packId = pack_.id;
    options.packName = pack_.name;
    options.packVersion = pack_.version;
    options.packGameVersion = pack_.gameVersion;
    if (!linkedPackRoot_.empty() &&
        fsx::absolute(linkedPackRoot_) == fsx::absolute(pack_.root)) {
        options.characterId = linkedCharacterId_;
        options.characterPath = linkedCharacterPath_;
        options.atlasFileName = linkedAtlasFileName_;
        options.kartId = linkedKartId_;
    }

    EnginePackResult result;
    std::string error;
    if (!project_.exportEnginePack(pack_.root, options, result, error)) {
        packStatus_ = "Add character failed: " + error;
        return;
    }

    linkedPackRoot_ = pack_.root;
    linkedCharacterPath_ = result.characterRelativePath;
    linkedCharacterId_ = result.characterId;
    linkedAtlasFileName_ = result.atlasFileName;
    linkedKartId_ = options.kartId;
    openPackRoot(pack_.root);
    packStatus_ = "Character written into " + pack_.name + ".";
    setStatus(packStatus_);
}

void App::editCharacterFromPack(const std::string& relativePath)
{
    if (!packOpen_ || relativePath.empty()) return;
    const std::string work = fsx::join(fsx::join(pack_.root, ".sdk"),
                                       fsx::sanitizeName(relativePath));
    Character imported;
    EngineCharacterImportResult result;
    std::string error;
    if (!importEngineCharacter(pack_.root, relativePath, work, imported, result, error)) {
        packStatus_ = "Edit character failed: " + error;
        return;
    }

    project_.character = imported;
    project_.root = result.projectRoot;
    project_.dirty = false;
    project_.lastError.clear();
    project_.clearHistory();
    textures_.clear();
    reportDirty_ = true;
    fit2D_ = true;
    emotion_ = Emotion::Normal;
    selectDirection(0);

    linkedPackRoot_ = result.sourcePackRoot;
    linkedCharacterPath_ = result.characterRelativePath;
    linkedCharacterId_ = result.characterId;
    linkedAtlasFileName_ = result.atlasFileName;
    linkedKartId_ = result.kartId;
    packEditorOpen_ = false;
    setStatus("Editing " + imported.name + " from " + pack_.name +
              ". Export writes back to the same pack.");
}

void App::drawPackEditor()
{
    if (!packEditorOpen_) return;
    ImGui::SetNextWindowSize(ImVec2(1180.0f, 760.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Pack Editor", &packEditorOpen_)) {
        ImGui::End();
        return;
    }

    if (ImGui::Button("New pack...")) showNewPack_ = true;
    ImGui::SameLine();
    if (ImGui::Button("Open folder...")) {
        std::string folder;
        if (pickFolder(folder, "Open pack folder")) openPackRoot(folder);
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        refreshPackList();
        packStatus_ = "Pack list refreshed.";
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!packOpen_);
    if (ImGui::Button("Save pack")) savePackEditor();
    ImGui::EndDisabled();
    if (!packStatus_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "%s", packStatus_.c_str());
    }
    ImGui::Separator();

    ImGui::BeginChild("##packList", ImVec2(280.0f, 0.0f), ImGuiChildFlags_Border);
    ImGui::TextColored(kAccent, "Packs in Content");
    ImGui::TextWrapped("%s", gameContentRoot_.empty() ? "Content folder not found"
                                                       : gameContentRoot_.c_str());
    ImGui::Spacing();
    if (packFolders_.empty()) {
        ImGui::TextColored(kMuted, "No packs found. Create one or open a folder.");
    }
    for (const std::string& folder : packFolders_) {
        const bool selected =
            packOpen_ && fsx::absolute(pack_.root) == fsx::absolute(folder);
        ImGui::PushID(folder.c_str());
        if (ImGui::Selectable(fsx::baseName(folder).c_str(), selected)) openPackRoot(folder);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", folder.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##packBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
    if (!packOpen_) {
        ImGui::TextWrapped("Select a pack on the left, open a pack folder, or create a new pack. "
                           "Existing packs under Content are discovered automatically.");
        ImGui::Spacing();
        ImGui::TextColored(kMuted, "The Kart Editor writes kart JSON files; add them to the content "
                                   "lists below so the game finds them.");
        ImGui::EndChild();
        ImGui::End();
        return;
    }

    ImGui::TextColored(kAccent, "%s", pack_.name.empty() ? pack_.id.c_str() : pack_.name.c_str());
    ImGui::TextColored(kMuted, "%s", pack_.root.c_str());
    ImGui::Separator();

    ImGui::TextColored(kMuted, "Pack id (manifest id)");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packEditorId", packEditorIdEdit_, sizeof(packEditorIdEdit_))) {
        packDirty_ = true;
    }
    ImGui::TextColored(kMuted, "Display name");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packEditorName", packEditorNameEdit_, sizeof(packEditorNameEdit_))) {
        packDirty_ = true;
    }

    ImGui::Columns(3, "##packMeta", false);
    ImGui::TextColored(kMuted, "Version");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packVersion", packVersionEdit_, sizeof(packVersionEdit_))) packDirty_ = true;
    ImGui::NextColumn();
    ImGui::TextColored(kMuted, "Game version");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packGameVersion", packGameVersionEdit_, sizeof(packGameVersionEdit_))) packDirty_ = true;
    ImGui::NextColumn();
    ImGui::TextColored(kMuted, "Author");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packAuthor", packAuthorEdit_, sizeof(packAuthorEdit_))) packDirty_ = true;
    ImGui::Columns(1);

    ImGui::TextColored(kMuted, "Description");
    if (ImGui::InputTextMultiline("##packDescription", packDescriptionEdit_,
                                  sizeof(packDescriptionEdit_), ImVec2(-1.0f, 70.0f))) {
        packDirty_ = true;
    }
    ImGui::TextColored(kMuted, "Dependencies (one pack id per line)");
    if (ImGui::InputTextMultiline("##packDependencies", packDependenciesEdit_,
                                  sizeof(packDependenciesEdit_), ImVec2(-1.0f, 54.0f))) {
        packDirty_ = true;
    }

    ImGui::Spacing();
    ImGui::TextColored(kAccent, "Visuals");
    auto imageBox = [&](const char* label, bool coverImage, const std::string& path,
                        float boxWidth, float boxHeight) {
        ImGui::BeginGroup();
        ImGui::TextColored(kMuted, "%s", label);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(origin,
                                ImVec2(origin.x + boxWidth, origin.y + boxHeight),
                                IM_COL32(24, 26, 30, 255), 6.0f);
        if (!path.empty()) {
            const TextureCache::Entry& entry = textures_.get(path);
            if (entry.texture != 0 && entry.width > 0 && entry.height > 0) {
                const float scale = std::min((boxWidth - 12.0f) / static_cast<float>(entry.width),
                                             (boxHeight - 12.0f) / static_cast<float>(entry.height));
                const float halfW = static_cast<float>(entry.width) * scale * 0.5f;
                const float halfH = static_cast<float>(entry.height) * scale * 0.5f;
                const ImVec2 center(origin.x + boxWidth * 0.5f, origin.y + boxHeight * 0.5f);
                drawList->AddImage(toTex(entry.texture), ImVec2(center.x - halfW, center.y - halfH),
                                   ImVec2(center.x + halfW, center.y + halfH), ImVec2(0, 0),
                                   ImVec2(1, 1));
            } else {
                drawList->AddText(ImVec2(origin.x + 12.0f, origin.y + boxHeight * 0.5f),
                                  IM_COL32(230, 120, 110, 255), "load failed");
            }
        } else {
            drawList->AddText(ImVec2(origin.x + 12.0f, origin.y + boxHeight * 0.5f),
                              IM_COL32(120, 128, 140, 255), "optional");
        }
        ImGui::Dummy(ImVec2(boxWidth, boxHeight));
        if (ImGui::Button((std::string("Choose...##") + label).c_str(), ImVec2(boxWidth, 0.0f))) {
            choosePackImage(coverImage);
        }
        ImGui::BeginDisabled(path.empty());
        if (ImGui::Button((std::string("Remove##") + label).c_str(), ImVec2(boxWidth, 0.0f))) {
            pack_.clearImage(coverImage);
            packDirty_ = true;
            textures_.clear();
        }
        ImGui::EndDisabled();
        ImGui::EndGroup();
    };
    imageBox("Pack icon", false, pack_.imagePath(false), 180.0f, 100.0f);
    ImGui::SameLine();
    imageBox("Pack cover", true, pack_.imagePath(true), 300.0f, 120.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kAccent, "Content");
    ImGui::TextWrapped("Paths are relative to the pack root. Characters can be added from the current "
                       "character project or edited directly from an existing engine character.");

    if (ImGui::Button("Add current character to pack")) addCurrentCharacterToPack();
    if (!linkedPackRoot_.empty() &&
        fsx::absolute(linkedPackRoot_) == fsx::absolute(pack_.root)) {
        ImGui::SameLine();
        ImGui::TextColored(kGood, "Linked: %s", linkedCharacterPath_.c_str());
    }

    ImGui::TextColored(kMuted, "Characters (one JSON path per line)");
    if (ImGui::InputTextMultiline("##packCharacters", packCharactersEdit_,
                                  sizeof(packCharactersEdit_), ImVec2(-1.0f, 100.0f))) {
        packDirty_ = true;
    }
    const std::vector<std::string> characterLines = splitLines(packCharactersEdit_);
    if (ImGui::BeginTable("##packCharacterEdit", 3,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(-1.0f, 116.0f))) {
        ImGui::TableSetupColumn("Character", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Edit", ImGuiTableColumnFlags_WidthFixed, 64.0f);
        ImGui::TableSetupColumn("Remove", ImGuiTableColumnFlags_WidthFixed, 72.0f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < characterLines.size(); ++i) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(characterLines[i].c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::SmallButton("Edit")) editCharacterFromPack(characterLines[i]);
            ImGui::TableSetColumnIndex(2);
            if (ImGui::SmallButton("Remove")) {
                std::vector<std::string> changed = characterLines;
                changed.erase(changed.begin() + static_cast<std::ptrdiff_t>(i));
                std::snprintf(packCharactersEdit_, sizeof(packCharactersEdit_), "%s",
                              joinLines(changed).c_str());
                packDirty_ = true;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::TextColored(kMuted, "Karts (one JSON path per line)");
    if (ImGui::InputTextMultiline("##packKarts", packKartsEdit_, sizeof(packKartsEdit_),
                                  ImVec2(-1.0f, 52.0f))) {
        packDirty_ = true;
    }
    ImGui::TextColored(kMuted, "Tracks (one JSON path per line)");
    if (ImGui::InputTextMultiline("##packTracks", packTracksEdit_, sizeof(packTracksEdit_),
                                  ImVec2(-1.0f, 52.0f))) {
        packDirty_ = true;
    }
    ImGui::TextColored(kMuted, "Items (one JSON path per line)");
    if (ImGui::InputTextMultiline("##packItems", packItemsEdit_, sizeof(packItemsEdit_),
                                  ImVec2(-1.0f, 52.0f))) {
        packDirty_ = true;
    }

    ImGui::Columns(2, "##packSoundFolders", false);
    ImGui::TextColored(kMuted, "Sounds folder");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packSounds", packSoundsEdit_, sizeof(packSoundsEdit_))) packDirty_ = true;
    ImGui::NextColumn();
    ImGui::TextColored(kMuted, "Music folder");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##packMusic", packMusicEdit_, sizeof(packMusicEdit_))) packDirty_ = true;
    ImGui::Columns(1);

    ImGui::Spacing();
    if (ImGui::Button("Save pack", ImVec2(180.0f, 32.0f))) savePackEditor();
    if (packDirty_) {
        ImGui::SameLine();
        ImGui::TextColored(kWarn, "Unsaved pack changes");
    }

    ImGui::EndChild();
    ImGui::End();
}

// ---------------------------------------------------------------------------
// Kart editor
// ---------------------------------------------------------------------------

void App::refreshKartList()
{
    if (gameContentRoot_.empty()) gameContentRoot_ = findGameContentRoot();
    std::vector<std::string> roots;
    if (!gameContentRoot_.empty()) roots.push_back(fsx::join(gameContentRoot_, "Packs"));
    roots.push_back(fsx::join(fsx::join(fsx::currentDirectory(), "Content"), "Packs"));
    roots.push_back(fsx::join(fsx::join(fsx::join(fsx::currentDirectory(), "Build"), "Content"),
                             "Packs"));

    std::vector<std::string> found;
    for (const std::string& root : roots) {
        if (fsx::isDirectory(root)) collectKartFiles(root, 6, found);
    }

    kartFiles_.clear();
    std::set<std::string> seen;
    for (const std::string& path : found) {
        const std::string key = fsx::absolute(path);
        if (seen.insert(key).second) kartFiles_.push_back(path);
    }
    std::sort(kartFiles_.begin(), kartFiles_.end());
    kartListLoaded_ = true;
    kartStatus_ = std::to_string(kartFiles_.size()) + " kart(s) found.";
}

void App::syncKartEditors()
{
    std::snprintf(kartIdEdit_, sizeof(kartIdEdit_), "%s", kart_.id.c_str());
    std::snprintf(kartNameEdit_, sizeof(kartNameEdit_), "%s", kart_.displayName.c_str());
    std::snprintf(kartDescriptionEdit_, sizeof(kartDescriptionEdit_), "%s", kart_.description.c_str());
    std::snprintf(kartModelEdit_, sizeof(kartModelEdit_), "%s", kart_.model.c_str());
    kartDirty_ = false;
}

void App::openKartPath(const std::string& path)
{
    Kart loaded;
    std::string error;
    if (!loaded.loadFromFile(path, error)) {
        kartStatus_ = "Open failed: " + error;
        setStatus(kartStatus_);
        return;
    }
    kart_ = loaded;
    kartPath_ = path;
    syncKartEditors();
    kartStatus_ = "Opened " + fsx::baseName(fsx::parent(path));
    setStatus("Opened kart: " + path);
}

void App::openKartEditorForProbe(const std::string& kartPath)
{
    kartEditorOpen_ = true;
    if (kartPath.empty()) refreshKartList();
    else openKartPath(kartPath);
}

void App::newKartNow()
{
    std::string path;
    if (!saveJsonFile(path, "kart.json", "Create kart JSON")) return;

    Kart created;
    const std::string folder = fsx::baseName(fsx::parent(path));
    std::string id = fsx::sanitizeName(folder);
    if (id == "character") id = "my_kart";
    created.id = id;
    created.displayName = folder.empty() ? id : folder;
    created.description.clear();
    created.visualScale = 1.0f;
    created.model = "kart_model.obj";
    created.bodyColor = {0.85f, 0.25f, 0.2f};
    created.accentColor = {0.2f, 0.2f, 0.22f};
    created.characterMount = {0.0f, 0.52f, 0.05f};
    created.collisionHalfExtents = {0.8f, 0.5f, 1.25f};
    created.collisionRadius = 1.1f;
    created.wheels.push_back({-0.72f, 0.30f, 0.78f});
    created.wheels.push_back({0.72f, 0.30f, 0.78f});
    created.wheels.push_back({-0.78f, 0.32f, -0.72f});
    created.wheels.push_back({0.78f, 0.32f, -0.72f});
    created.physics["max_speed"] = 27.0f;
    created.physics["acceleration"] = 20.0f;

    std::string error;
    if (!created.saveToFile(path, error)) {
        kartStatus_ = "Create failed: " + error;
        setStatus(kartStatus_);
        return;
    }
    kart_ = created;
    kartPath_ = path;
    syncKartEditors();
    refreshKartList();
    kartStatus_ = "Created " + path;
    setStatus(kartStatus_);
}

void App::saveKartEditor(bool saveAs)
{
    if (kartPath_.empty() || saveAs) {
        std::string path;
        const std::string suggestion = kartPath_.empty() ? "kart.json" : fsx::fileName(kartPath_);
        if (!saveJsonFile(path, suggestion, "Save kart JSON")) return;
        kartPath_ = path;
    }

    kart_.id = kartIdEdit_;
    kart_.displayName = kartNameEdit_;
    kart_.description = kartDescriptionEdit_;
    kart_.model = kartModelEdit_;

    std::string error;
    if (!kart_.saveToFile(kartPath_, error)) {
        kartStatus_ = "Save failed: " + error;
        setStatus(kartStatus_);
        return;
    }
    kartDirty_ = false;
    kartStatus_ = "Saved " + kartPath_;
    setStatus(kartStatus_);
    refreshKartList();
}

void App::drawKartEditor()
{
    if (!kartEditorOpen_) return;
    if (!kartListLoaded_) refreshKartList();

    ImGui::SetNextWindowSize(ImVec2(1280.0f, 760.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Kart Editor", &kartEditorOpen_)) {
        ImGui::End();
        return;
    }

    if (ImGui::Button("New kart...")) newKartNow();
    ImGui::SameLine();
    if (ImGui::Button("Open kart...")) {
        std::string file;
        if (openJsonFile(file, "Open kart JSON")) openKartPath(file);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(kartPath_.empty());
    if (ImGui::Button("Save")) saveKartEditor(false);
    ImGui::SameLine();
    if (ImGui::Button("Save As...")) saveKartEditor(true);
    ImGui::SameLine();
    if (ImGui::Button("Reload")) openKartPath(kartPath_);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Refresh list")) refreshKartList();
    if (kartDirty_) {
        ImGui::SameLine();
        ImGui::TextColored(kWarn, "unsaved");
    }
    if (!kartStatus_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "%s", kartStatus_.c_str());
    }
    ImGui::Separator();

    // Left: every kart.json found under Content/Packs.
    ImGui::BeginChild("##kartList", ImVec2(220.0f, 0.0f), ImGuiChildFlags_Border);
    ImGui::TextColored(kAccent, "Karts");
    ImGui::TextColored(kMuted, "%d found", static_cast<int>(kartFiles_.size()));
    ImGui::Separator();
    for (const std::string& file : kartFiles_) {
        const std::string pack = fsx::baseName(fsx::parent(fsx::parent(file)));
        const std::string label = fsx::stem(fsx::parent(file)) + "  [" + pack + "]";
        const bool selected = !kartPath_.empty() &&
                              fsx::absolute(kartPath_) == fsx::absolute(file);
        ImGui::PushID(file.c_str());
        if (ImGui::Selectable(label.c_str(), selected)) openKartPath(file);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.c_str());
        ImGui::PopID();
    }
    if (kartFiles_.empty()) {
        ImGui::TextColored(kMuted, "No kart.json files found.\nUse Open kart... to browse.");
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // Middle: fields.
    ImGui::BeginChild("##kartFields", ImVec2(500.0f, 0.0f), ImGuiChildFlags_Border);
    if (kartPath_.empty()) {
        ImGui::TextWrapped("Open a kart JSON, or create a new one. The editor writes the same "
                           "fields the engine reads.");
        ImGui::Spacing();
        ImGui::TextColored(kMuted, "Kart fields: id, display_name, description, visual_scale, "
                                   "model, body_color, accent_color, character_mount, "
                                   "collision, wheels, physics.");
    } else {
        ImGui::TextColored(kAccent, "Identity");
        ImGui::TextColored(kMuted, "Id");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##kid", kartIdEdit_, sizeof(kartIdEdit_))) {
            kart_.id = kartIdEdit_;
            kartDirty_ = true;
        }
        ImGui::TextColored(kMuted, "Display name");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##kname", kartNameEdit_, sizeof(kartNameEdit_))) {
            kart_.displayName = kartNameEdit_;
            kartDirty_ = true;
        }
        ImGui::TextColored(kMuted, "Description");
        if (ImGui::InputTextMultiline("##kdesc", kartDescriptionEdit_, sizeof(kartDescriptionEdit_),
                                      ImVec2(-1.0f, 54.0f))) {
            kart_.description = kartDescriptionEdit_;
            kartDirty_ = true;
        }
        ImGui::TextColored(kMuted, "Model file");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("##kmodel", kartModelEdit_, sizeof(kartModelEdit_))) {
            kart_.model = kartModelEdit_;
            kartDirty_ = true;
        }
        ImGui::TextColored(kMuted, "Visual scale");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##kvs", &kart_.visualScale, 0.1f, 3.0f)) kartDirty_ = true;

        ImGui::Spacing();
        ImGui::TextColored(kAccent, "Colors");
        if (ImGui::ColorEdit3("Body##kart", kart_.bodyColor.data())) kartDirty_ = true;
        if (ImGui::ColorEdit3("Accent##kart", kart_.accentColor.data())) kartDirty_ = true;

        ImGui::Spacing();
        ImGui::TextColored(kAccent, "Seat and collision");
        ImGui::TextColored(kMuted, "Seat mount");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragFloat3("##kartseat", kart_.characterMount.data(), 0.01f, -3.0f, 3.0f,
                              "%.2f")) kartDirty_ = true;
        ImGui::TextColored(kMuted, "Collision half extents");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragFloat3("##kartcollision", kart_.collisionHalfExtents.data(),
                              0.01f, 0.05f, 5.0f, "%.2f")) kartDirty_ = true;
        ImGui::TextColored(kMuted, "Collision radius");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::DragFloat("##kartradius", &kart_.collisionRadius, 0.01f, 0.1f, 5.0f,
                             "%.2f")) kartDirty_ = true;

        ImGui::Spacing();
        ImGui::TextColored(kAccent, "Wheels");
        ImGui::TextColored(kMuted, "Order: front-left, front-right, rear-left, rear-right.");
        const char* wheelNames[4] = {"FL", "FR", "RL", "RR"};
        int removeWheel = -1;
        for (size_t i = 0; i < kart_.wheels.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (i < 4) {
                ImGui::TextColored(kMuted, "%s", wheelNames[i]);
            } else {
                ImGui::TextColored(kMuted, "Wheel %zu", i);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-40.0f);
            if (ImGui::DragFloat3("##kw", kart_.wheels[i].data(), 0.01f, -5.0f, 5.0f, "%.2f")) {
                kartDirty_ = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("X")) removeWheel = static_cast<int>(i);
            ImGui::PopID();
        }
        if (removeWheel >= 0) {
            kart_.wheels.erase(kart_.wheels.begin() + removeWheel);
            kartDirty_ = true;
        }
        if (ImGui::Button("Add wheel")) {
            kart_.wheels.push_back({0.0f, 0.3f, 0.0f});
            kartDirty_ = true;
        }
        if (kart_.wheels.empty()) {
            if (ImGui::Button("Add four wheels")) {
                kart_.wheels.push_back({-0.72f, 0.30f, 0.78f});
                kart_.wheels.push_back({0.72f, 0.30f, 0.78f});
                kart_.wheels.push_back({-0.78f, 0.32f, -0.72f});
                kart_.wheels.push_back({0.78f, 0.32f, -0.72f});
                kartDirty_ = true;
            }
        }

        ImGui::Spacing();
        ImGui::TextColored(kAccent, "Physics");
        for (auto& kv : kart_.physics) {
            float value = kv.second;
            char label[128];
            std::snprintf(label, sizeof(label), "%s##kphysics", kv.first.c_str());
            if (ImGui::InputFloat(label, &value, 0.1f, 1.0f, "%.2f")) {
                kv.second = value;
                kartDirty_ = true;
            }
        }

        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button("Save kart", ImVec2(180.0f, 32.0f))) saveKartEditor(false);
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // Right: live 3D preview.
    ImGui::BeginChild("##kartPreview", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
    if (kartPath_.empty()) {
        ImGui::TextWrapped("Open or create a kart to see the body, wheels, seat point and character.");
    } else {
        ImGui::TextColored(kMuted, "Preview (body, wheels, green seat, character)");
        ImVec2 area = ImGui::GetContentRegionAvail();
        if (area.y > 90.0f) area.y -= 62.0f;
        if (area.y < 160.0f) area.y = 160.0f;
        ImGui::BeginChild("##kartView", ImVec2(0.0f, area.y), ImGuiChildFlags_Border,
                          ImGuiWindowFlags_NoScrollbar);
        const ImVec2 viewSize = ImGui::GetContentRegionAvail();
        if (viewSize.x >= 16.0f && viewSize.y >= 16.0f) {
            KartDraw kartDraw;
            kartDraw.enabled = true;
            kartDraw.halfExtents = kart_.collisionHalfExtents;
            kartDraw.bodyColor = kart_.bodyColor;
            kartDraw.accentColor = kart_.accentColor;
            kartDraw.characterMount = kart_.characterMount;
            kartDraw.wheels = kart_.wheels;

            BillboardDraw billboard;
            billboard.height = project_.root.empty() ? 1.0f : project_.character.worldHeight;
            billboard.aspect = 0.55f;
            billboard.position = kart_.characterMount;
            billboard.overlay = true;
            if (!project_.root.empty()) {
                const int spriteForCamera = directionForAzimuth(kartCamera_.azimuthDegrees);
                const SpriteSlot& cameraSlot = project_.character.slot(emotion_, spriteForCamera);
                billboard.pivotU = pivotU(project_.character, cameraSlot);
                billboard.pivotV = pivotV(project_.character, cameraSlot);
                if (cameraSlot.hasSprite()) {
                    const TextureCache::Entry& entry =
                        textures_.get(project_.slotAbsolutePath(emotion_, spriteForCamera));
                    billboard.texture = entry.texture;
                    if (entry.height > 0) {
                        billboard.aspect = static_cast<float>(entry.width) /
                                           static_cast<float>(entry.height);
                    }
                }
            }

            preview_.render(static_cast<int>(viewSize.x), static_cast<int>(viewSize.y), kartCamera_,
                            billboard, showGrid_, showShadow_, checkerBackground_, false, &kartDraw);
            ImGui::Image(toTex(preview_.colorTexture()), viewSize, ImVec2(0, 1), ImVec2(1, 0));

            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                const float wheel = ImGui::GetIO().MouseWheel;
                if (wheel != 0.0f) {
                    kartCamera_.distance = clampValue(kartCamera_.distance * (1.0f - wheel * 0.12f),
                                                      1.5f, 16.0f);
                }
            }
            if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                kartCamera_.azimuthDegrees += delta.x * 0.45f;
                kartCamera_.elevationDegrees =
                    clampValue(kartCamera_.elevationDegrees - delta.y * 0.35f, -20.0f, 80.0f);
                while (kartCamera_.azimuthDegrees >= 360.0f) kartCamera_.azimuthDegrees -= 360.0f;
                while (kartCamera_.azimuthDegrees < 0.0f) kartCamera_.azimuthDegrees += 360.0f;
            }
        }
        ImGui::EndChild();

        if (ImGui::Button("Reset camera")) {
            kartCamera_.azimuthDegrees = 35.0f;
            kartCamera_.elevationDegrees = 20.0f;
            kartCamera_.distance = 5.5f;
        }
        ImGui::SameLine();
        ImGui::Checkbox("Grid##kart", &showGrid_);
        ImGui::SameLine();
        ImGui::Checkbox("Shadow##kart", &showShadow_);
        ImGui::SameLine();
        ImGui::Checkbox("Checker##kart", &checkerBackground_);
        ImGui::TextColored(kMuted, "Drag to orbit. Mouse wheel zooms.");

        if (!kart_.model.empty()) {
            std::string modelPath = kart_.model;
            if (!fsx::exists(modelPath)) {
                modelPath = fsx::join(fsx::parent(kartPath_), kart_.model);
            }
            if (fsx::exists(modelPath)) {
                ImGui::TextColored(kGood, "Model found: %s", kart_.model.c_str());
            } else {
                ImGui::TextColored(kWarn, "Model not found: %s", modelPath.c_str());
            }
        }
        if (project_.root.empty()) {
            ImGui::TextColored(kMuted, "Open a character to preview it on the seat.");
        }
    }
    ImGui::EndChild();

    ImGui::End();
}

void App::drawNewPackWindow()
{
    if (showNewPack_ && !ImGui::IsPopupOpen("New pack")) {
        ImGui::OpenPopup("New pack");
        if (newPackFolder_[0] == '\0') {
            std::snprintf(newPackFolder_, sizeof(newPackFolder_), "%s",
                          gameContentRoot_.empty() ? fsx::currentDirectory().c_str()
                                                   : fsx::join(gameContentRoot_, "Packs").c_str());
        }
        if (newPackName_[0] == '\0') std::snprintf(newPackName_, sizeof(newPackName_), "My Pack");
        if (newPackId_[0] == '\0') std::snprintf(newPackId_, sizeof(newPackId_), "my_pack");
    }
    if (!ImGui::BeginPopupModal("New pack", &showNewPack_, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextColored(kMuted, "Creates a pack folder and a manifest.json.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(420.0f);
    ImGui::InputText("Name", newPackName_, sizeof(newPackName_));
    ImGui::SetNextItemWidth(420.0f);
    ImGui::InputText("Folder id", newPackId_, sizeof(newPackId_));
    ImGui::SetNextItemWidth(420.0f);
    ImGui::InputText("Parent folder", newPackFolder_, sizeof(newPackFolder_));
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
        std::string folder;
        if (pickFolder(folder, "Choose where to create the pack")) {
            std::snprintf(newPackFolder_, sizeof(newPackFolder_), "%s", folder.c_str());
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("Create", ImVec2(140.0f, 32.0f))) newPackNow();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120.0f, 32.0f))) {
        showNewPack_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::drawExitPrompt()
{
    if (quitRequested_ && !project_.dirty) {
        quit_ = true;
        return;
    }
    if (quitRequested_ && !ImGui::IsPopupOpen("Unsaved changes")) {
        ImGui::OpenPopup("Unsaved changes");
    }
    if (!ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextWrapped("This character has unsaved changes.");
    ImGui::Spacing();
    if (ImGui::Button("Save and exit", ImVec2(140.0f, 30.0f))) {
        saveProject(false);
        if (!project_.dirty) quit_ = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Exit without saving", ImVec2(160.0f, 30.0f))) {
        quit_ = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(100.0f, 30.0f))) {
        quitRequested_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace sdk
