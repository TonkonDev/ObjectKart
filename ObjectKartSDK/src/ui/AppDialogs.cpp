// Actions and modal windows for the editor. Split out of App.cpp to keep the
// main UI file readable.

#include "ui/App.h"

#include "assets/ImageIO.h"
#include "platform/FileDialog.h"
#include "platform/PathUtil.h"

#include "imgui.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace sdk {
namespace {

const ImVec4 kAccent(0.36f, 0.72f, 0.98f, 1.0f);
const ImVec4 kGood(0.42f, 0.80f, 0.50f, 1.0f);
const ImVec4 kWarn(0.95f, 0.72f, 0.30f, 1.0f);
const ImVec4 kBad(0.92f, 0.42f, 0.40f, 1.0f);
const ImVec4 kMuted(0.55f, 0.58f, 0.63f, 1.0f);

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

    EnginePackResult result;
    std::string error;
    const std::string packDirectory = fsx::join(directory, options.packId);
    if (!project_.exportEnginePack(packDirectory, options, result, error)) {
        setStatus("Export failed: " + error);
        return false;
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
                      "Use Open in the game folder or copy the pack into Content/Packs and add it "
                      "to Content/Base/packs.json.";
        } else if (!installEnginePack(packDirectory, gameContentRoot_, options.packId, error)) {
            report += "\nInstall into the game failed: " + error;
        } else {
            report += "\nInstalled into the game:\n" +
                      fsx::join(fsx::join(gameContentRoot_, "Packs"), options.packId) +
                      "\nand registered in Content/Base/packs.json.\n"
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
