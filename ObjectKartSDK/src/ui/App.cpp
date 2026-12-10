#include "ui/App.h"

#include "assets/ImageIO.h"
#include "platform/FileDialog.h"
#include "platform/PathUtil.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace sdk {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

const ImVec4 kAccent(0.36f, 0.72f, 0.98f, 1.0f);
const ImVec4 kGood(0.42f, 0.80f, 0.50f, 1.0f);
const ImVec4 kWarn(0.95f, 0.72f, 0.30f, 1.0f);
const ImVec4 kBad(0.92f, 0.42f, 0.40f, 1.0f);
const ImVec4 kMuted(0.55f, 0.58f, 0.63f, 1.0f);

ImTextureID toTex(unsigned int texture)
{
    return reinterpret_cast<ImTextureID>(static_cast<intptr_t>(texture));
}

std::string formatText(const char* fmt, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

float clampf(float value, float lo, float hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

void drawCheckerboard(ImDrawList* drawList, const ImVec2& min, const ImVec2& max, float cell)
{
    drawList->AddRectFilled(min, max, IM_COL32(34, 36, 41, 255));
    const int columns = static_cast<int>((max.x - min.x) / cell) + 1;
    const int rows = static_cast<int>((max.y - min.y) / cell) + 1;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            if (((x + y) & 1) == 0) continue;
            const ImVec2 a(min.x + x * cell, min.y + y * cell);
            ImVec2 b(a.x + cell, a.y + cell);
            if (b.x > max.x) b.x = max.x;
            if (b.y > max.y) b.y = max.y;
            if (b.x <= a.x || b.y <= a.y) continue;
            drawList->AddRectFilled(a, b, IM_COL32(52, 55, 62, 255));
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

bool App::init(SDL_Window* window, std::string& error)
{
    window_ = window;
    if (!preview_.init(error)) return false;
    kartCamera_.azimuthDegrees = 35.0f;
    kartCamera_.elevationDegrees = 20.0f;
    kartCamera_.distance = 5.5f;
    setStatus("Select a direction and import a sprite to begin.");
    return true;
}

void App::shutdown()
{
    textures_.clear();
    preview_.shutdown();
}

void App::handleEvent(const SDL_Event& event)
{
    if (event.type == SDL_DROPFILE && event.drop.file) {
        pendingDrop_ = event.drop.file;
        SDL_free(event.drop.file);
    }
}

void App::setStatus(const std::string& message)
{
    status_ = message;
    statusTime_ = ImGui::GetTime();
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void App::frame()
{
    ImGuiIO& io = ImGui::GetIO();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                     ImGuiWindowFlags_NoScrollbar);

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float splitterWidth = 6.0f;
    const float toolbarHeight = 46.0f;
    const float statusHeight = 26.0f;
    float mainHeight = available.y - toolbarHeight - statusHeight - 14.0f;
    if (mainHeight < 240.0f) mainHeight = 240.0f;

    if (project_.dirty) {
        const std::string title = std::string("ObjectKart SDK  |  ") +
                                  (project_.character.name.empty() ? project_.character.id
                                                                   : project_.character.name) +
                                  " *";
        SDL_SetWindowTitle(window_, title.c_str());
    } else {
        SDL_SetWindowTitle(window_, "ObjectKart SDK");
    }

    // Global shortcuts (ignored while typing into a field).
    if (!io.WantTextInput) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) showNewCharacter_ = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) openProject();
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) saveProject(false);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) saveProject(true);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) project_.undo();
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) project_.redo();
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) selectDirection((direction_ + kDirectionCount - 1) % kDirectionCount);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) selectDirection((direction_ + 1) % kDirectionCount);
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            emotion_ = static_cast<Emotion>((static_cast<int>(emotion_) + kEmotionCount - 1) % kEmotionCount);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            emotion_ = static_cast<Emotion>((static_cast<int>(emotion_) + 1) % kEmotionCount);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Delete) && !project_.root.empty()) removeSelected();
    }

    drawToolbar(available.x);

    // Drag-and-drop: resolve the drop target using the wheel bounds recorded
    // last frame, then import into that slot.
    if (!pendingDrop_.empty()) {
        if (project_.root.empty()) {
            setStatus("Create or open a character before dropping images.");
        } else {
            const ImVec2 mouse = ImGui::GetMousePos();
            const float dx = mouse.x - wheelCenter_.x;
            const float dy = mouse.y - wheelCenter_.y;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (wheelRadius_ > 0.0f && distance < wheelRadius_ + 34.0f) {
                float angle = std::atan2(dy, dx) * 180.0f / kPi + 90.0f;
                while (angle < 0.0f) angle += 360.0f;
                direction_ = directionForAzimuth(angle);
            }
            importFilesIntoSelection({pendingDrop_});
        }
        pendingDrop_.clear();
    }

    // ---- main three-column layout
    float usableWidth = available.x - splitterWidth * 2.0f;
    leftWidth_ = clampf(leftWidth_, 250.0f, usableWidth * 0.42f);
    rightWidth_ = clampf(rightWidth_, 260.0f, usableWidth * 0.40f);
    float centerWidth = usableWidth - leftWidth_ - rightWidth_;
    if (centerWidth < 400.0f) {
        const float deficit = 400.0f - centerWidth;
        leftWidth_ = std::max(250.0f, leftWidth_ - deficit * 0.5f);
        rightWidth_ = std::max(260.0f, rightWidth_ - deficit * 0.5f);
        centerWidth = std::max(240.0f, usableWidth - leftWidth_ - rightWidth_);
    }

    ImGui::BeginChild("##left", ImVec2(leftWidth_, mainHeight), ImGuiChildFlags_Border);
    drawLeftPanel(leftWidth_, mainHeight);
    ImGui::EndChild();

    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##splitL", ImVec2(splitterWidth, mainHeight));
    if (ImGui::IsItemActive()) {
        leftWidth_ = clampf(leftWidth_ + io.MouseDelta.x, 250.0f, 560.0f);
    }
    ImGui::SameLine(0, 0);

    ImGui::BeginChild("##center", ImVec2(centerWidth, mainHeight), ImGuiChildFlags_Border);
    drawCenterPanel(centerWidth, mainHeight);
    ImGui::EndChild();

    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##splitR", ImVec2(splitterWidth, mainHeight));
    if (ImGui::IsItemActive()) {
        rightWidth_ = clampf(rightWidth_ - io.MouseDelta.x, 260.0f, 520.0f);
    }
    ImGui::SameLine(0, 0);

    ImGui::BeginChild("##right", ImVec2(rightWidth_, mainHeight), ImGuiChildFlags_Border);
    drawRightPanel(rightWidth_, mainHeight);
    ImGui::EndChild();

    drawStatusBar(available.x);

    // Popups must be opened from the same window scope they are declared in.
    drawOverviewWindow();
    drawValidationWindow();
    drawNewCharacterWindow();
    drawBulkImportWindow();
    drawExportConfirm();
    drawExportDone();
    drawPackEditor();
    drawKartEditor();
    drawNewPackWindow();
    drawExitPrompt();

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Toolbar
// ---------------------------------------------------------------------------

void App::drawToolbar(float width)
{
    ImGui::BeginChild("##toolbar", ImVec2(width, 46.0f), ImGuiChildFlags_Border,
                      ImGuiWindowFlags_NoScrollbar);

    if (ImGui::Button("Pack Editor")) {
        if (packFolders_.empty()) refreshPackList();
        packEditorOpen_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Kart Editor")) kartEditorOpen_ = true;
    ImGui::SameLine();
    ImGui::TextColored(kMuted, "|");
    ImGui::SameLine();

    if (ImGui::Button("New")) showNewCharacter_ = true;
    ImGui::SameLine();
    if (ImGui::Button("Open")) openProject();
    ImGui::SameLine();
    ImGui::BeginDisabled(project_.root.empty());
    if (ImGui::Button("Save")) saveProject(false);
    ImGui::SameLine();
    if (ImGui::Button("Save As")) saveProject(true);
    ImGui::SameLine();
    if (ImGui::Button(linkedPackRoot_.empty() ? "Export" : "Export to Pack")) exportProject();
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!project_.canUndo());
    if (ImGui::Button("Undo")) project_.undo();
    if (ImGui::IsItemHovered() && project_.canUndo()) ImGui::SetTooltip("%s", project_.undoLabel().c_str());
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!project_.canRedo());
    if (ImGui::Button("Redo")) project_.redo();
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(project_.root.empty());
    if (ImGui::Button("Validate")) runValidation();
    ImGui::SameLine();
    if (ImGui::Button("Overview")) showOverview_ = true;
    ImGui::EndDisabled();

    // Completion indicator, right aligned inside the toolbar padding.
    const int imported = project_.character.importedCount();
    char countText[64];
    std::snprintf(countText, sizeof(countText), "%d/%d sprites", imported, kSpriteSlotCount);
    const float barWidth = 90.0f;
    const float blockWidth = ImGui::CalcTextSize(countText).x + ImGui::GetStyle().ItemSpacing.x + barWidth;
    const float targetX = ImGui::GetWindowWidth() - blockWidth - ImGui::GetStyle().WindowPadding.x - 8.0f;
    ImGui::SameLine(std::max(targetX, ImGui::GetCursorPosX()));
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(imported == kSpriteSlotCount ? kGood : kMuted, "%s", countText);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(barWidth);
    ImGui::ProgressBar(static_cast<float>(imported) / static_cast<float>(kSpriteSlotCount),
                       ImVec2(barWidth, 16.0f), "");

    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// Left panel: emotions + radial selector
// ---------------------------------------------------------------------------

void App::drawLeftPanel(float width, float height)
{
    (void)width;
    (void)height;
    if (project_.root.empty()) {
        ImGui::TextColored(kMuted, "No character open");
        ImGui::Spacing();
        ImGui::TextWrapped("Create a new character or open an existing character project to start "
                           "importing directional sprites.");
        return;
    }

    ImGui::TextColored(kAccent, "%s", project_.character.name.empty() ? project_.character.id.c_str()
                                                                    : project_.character.name.c_str());
    ImGui::TextColored(kMuted, "id: %s", project_.character.id.c_str());
    ImGui::Spacing();

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float buttonWidth = (ImGui::GetContentRegionAvail().x - spacing * 3.0f) / 4.0f;
    for (int e = 0; e < kEmotionCount; ++e) {
        const Emotion emotion = static_cast<Emotion>(e);
        const bool selected = emotion_ == emotion;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.34f, 0.50f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.40f, 0.58f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.22f, 0.40f, 0.58f, 1.0f));
        }
        const std::string label = formatText("%s\n%d/16", emotionDisplayName(emotion),
                                             project_.character.importedCount(emotion));
        ImGui::PushID(e);
        if (ImGui::Button(label.c_str(), ImVec2(buttonWidth, 46.0f))) {
            emotion_ = emotion;
            reportDirty_ = true;
        }
        ImGui::PopID();
        if (selected) ImGui::PopStyleColor(3);
        if (e != kEmotionCount - 1) ImGui::SameLine();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kMuted, "Directions - click to select");
    ImGui::Spacing();

    drawDirectionWheel(ImGui::GetContentRegionAvail().x);

    ImGui::Spacing();
    if (ImGui::Button("Next missing", ImVec2(-1.0f, 0.0f))) jumpToNextMissing();
    ImGui::TextColored(kMuted, "Double-click an empty slot to import.\nDrag an image onto a slot to drop it there.");
}

void App::drawDirectionWheel(float availableWidth)
{
    const float size = std::max(220.0f, std::min(availableWidth, 380.0f));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(size, size));

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 center(origin.x + size * 0.5f, origin.y + size * 0.5f);
    const float radius = size * 0.5f - 38.0f;
    wheelCenter_ = center;
    wheelRadius_ = radius;

    drawList->AddCircleFilled(center, radius + 30.0f, IM_COL32(22, 24, 29, 255));
    drawList->AddCircle(center, radius, IM_COL32(66, 72, 84, 255), 64, 1.4f);

    const ImVec2 after(origin.x, origin.y + size + 6.0f);

    for (int i = 0; i < kDirectionCount; ++i) {
        const float angle = -kPi * 0.5f + static_cast<float>(i) * (2.0f * kPi / kDirectionCount);
        const ImVec2 position(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius);

        drawList->AddLine(center, position, IM_COL32(50, 55, 64, 255), 1.0f);

        const SpriteSlot& slot = project_.character.slot(emotion_, i);
        const bool selected = (i == direction_);

        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(position.x - 21.0f, position.y - 21.0f));
        ImGui::InvisibleButton("##node", ImVec2(42.0f, 42.0f));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            selectDirection(i);
        }
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !slot.hasSprite()) {
            selectDirection(i);
            importIntoSelected();
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            selectDirection(i);
            ImGui::OpenPopup("##slotmenu");
        }
        if (hovered) {
            ImGui::SetTooltip("%02d  %s\n%.1f degrees\n%s", i, directionInfo(i).name,
                              static_cast<double>(directionInfo(i).degrees),
                              slot.hasSprite() ? "Imported" : "Empty");
        }

        drawList->AddCircleFilled(position, 22.0f, IM_COL32(27, 29, 35, 255));
        if (slot.hasSprite()) {
            const std::string path = project_.slotAbsolutePath(emotion_, i);
            const TextureCache::Entry& entry = textures_.get(path);
            if (entry.texture != 0) {
                // Fit the thumbnail inside the circle without distorting it.
                const float scale = std::min(34.0f / static_cast<float>(entry.width),
                                             34.0f / static_cast<float>(entry.height));
                const float halfW = static_cast<float>(entry.width) * scale * 0.5f;
                const float halfH = static_cast<float>(entry.height) * scale * 0.5f;
                drawList->AddImageRounded(toTex(entry.texture),
                                          ImVec2(position.x - halfW, position.y - halfH),
                                          ImVec2(position.x + halfW, position.y + halfH),
                                          ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 10.0f);
            } else {
                drawList->AddText(ImVec2(position.x - 4.0f, position.y - 8.0f),
                                  IM_COL32(230, 120, 110, 255), "!");
            }
            if (slot.pivotOverridden) {
                drawList->AddCircleFilled(ImVec2(position.x + 15.0f, position.y - 15.0f), 4.0f,
                                          IM_COL32(90, 180, 250, 255));
            }
        } else {
            drawList->AddLine(ImVec2(position.x - 7.0f, position.y), ImVec2(position.x + 7.0f, position.y),
                              IM_COL32(120, 128, 140, 255), 1.6f);
            drawList->AddLine(ImVec2(position.x, position.y - 7.0f), ImVec2(position.x, position.y + 7.0f),
                              IM_COL32(120, 128, 140, 255), 1.6f);
        }

        ImU32 ring = IM_COL32(70, 76, 88, 255);
        if (selected) ring = IM_COL32(92, 184, 250, 255);
        else if (hovered) ring = IM_COL32(130, 140, 155, 255);
        drawList->AddCircle(position, 22.0f, ring, 48, selected ? 2.6f : 1.4f);

        char label[4];
        std::snprintf(label, sizeof(label), "%02d", i);
        const ImVec2 labelSize = ImGui::CalcTextSize(label);
        drawList->AddText(ImVec2(position.x - labelSize.x * 0.5f, position.y + 23.0f),
                          selected ? IM_COL32(235, 242, 250, 255) : IM_COL32(140, 148, 160, 255), label);

        // Context menu
        if (ImGui::BeginPopup("##slotmenu")) {
            ImGui::TextColored(kMuted, "%s / %02d %s", emotionDisplayName(emotion_), i,
                               directionInfo(i).name);
            ImGui::Separator();
            ImGui::BeginDisabled(!slot.hasSprite());
            if (ImGui::MenuItem("Replace...")) { selectDirection(i); replaceSelected(); }
            if (ImGui::MenuItem("Remove")) { selectDirection(i); removeSelected(); }
            if (ImGui::MenuItem("View Image")) {
                selectDirection(i);
                preview3D_ = false;
                fit2D_ = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Copy sprite to all emotions")) {
                selectDirection(i);
                project_.pushUndo("Copy sprite to all emotions");
                for (int e = 0; e < kEmotionCount; ++e) {
                    if (static_cast<int>(emotion_) == e) continue;
                    if (project_.character.slot(emotion_, i).hasSprite()) {
                        std::string error;
                        project_.importSprite(static_cast<Emotion>(e), i,
                                              project_.slotAbsolutePath(emotion_, i), error, nullptr, false);
                        (void)error;
                    }
                }
                setStatus("Copied the sprite to the same direction in every emotion.");
                reportDirty_ = true;
            }
            if (ImGui::MenuItem("Copy pivot to all emotions")) {
                selectDirection(i);
                project_.pushUndo("Copy pivot to all emotions");
                project_.copyPivotToDirectionAllEmotions(i);
                setStatus("Pivot copied to the same direction in every emotion.");
            }
            ImGui::EndDisabled();
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    // Centre well: preview of the selected sprite.
    drawList->AddCircleFilled(center, 44.0f, IM_COL32(30, 33, 39, 255));
    drawList->AddCircle(center, 44.0f, IM_COL32(62, 68, 80, 255), 48, 1.2f);
    const SpriteSlot& current = project_.character.slot(emotion_, direction_);
    if (current.hasSprite()) {
        const TextureCache::Entry& entry = textures_.get(project_.slotAbsolutePath(emotion_, direction_));
        if (entry.texture != 0) {
            const float scale = std::min(74.0f / static_cast<float>(entry.width),
                                         74.0f / static_cast<float>(entry.height));
            const float halfW = static_cast<float>(entry.width) * scale * 0.5f;
            const float halfH = static_cast<float>(entry.height) * scale * 0.5f;
            drawList->AddImage(toTex(entry.texture), ImVec2(center.x - halfW, center.y - halfH),
                               ImVec2(center.x + halfW, center.y + halfH), ImVec2(0, 0), ImVec2(1, 1));
        }
    } else {
        const char* text = "empty";
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        drawList->AddText(ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
                          IM_COL32(120, 128, 140, 255), text);
    }

    ImGui::SetCursorScreenPos(after);
}

// ---------------------------------------------------------------------------
// Centre panel: 3D billboard / 2D inspector
// ---------------------------------------------------------------------------

void App::drawCenterPanel(float width, float height)
{
    if (project_.root.empty()) {
        ImGui::TextColored(kMuted, "Nothing to preview yet");
        ImGui::Spacing();
        ImGui::TextWrapped("Create a new character, then pick an emotion and a direction on the left.");
        return;
    }

    if (ImGui::Button(preview3D_ ? "3D Preview  [active]" : "3D Preview", ImVec2(140.0f, 0.0f))) {
        preview3D_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(preview3D_ ? "2D Inspector" : "2D Inspector  [active]", ImVec2(140.0f, 0.0f))) {
        preview3D_ = false;
        fit2D_ = true;
    }

    ImGui::SameLine();
    const SpriteSlot& slot = project_.character.slot(emotion_, direction_);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kMuted, "%s  |  %02d %s  |  %.1f degrees", emotionDisplayName(emotion_),
                       direction_, directionInfo(direction_).name,
                       static_cast<double>(directionInfo(direction_).degrees));

    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 150.0f);
    ImGui::AlignTextToFramePadding();
    if (slot.hasSprite()) {
        ImGui::TextColored(kGood, "%dx%d px", slot.sourceWidth, slot.sourceHeight);
    } else {
        ImGui::TextColored(kWarn, "no sprite");
    }

    ImGui::Separator();

    if (preview3D_) {
        // Auto rotation advances the camera before the sprite is chosen.
        if (camera_.autoRotate && !camera_.autoRotatePaused && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            camera_.azimuthDegrees += 22.5f * ImGui::GetIO().DeltaTime;
        }
        while (camera_.azimuthDegrees >= 360.0f) camera_.azimuthDegrees -= 360.0f;
        while (camera_.azimuthDegrees < 0.0f) camera_.azimuthDegrees += 360.0f;

        const float controlsHeight = 96.0f;
        ImVec2 area(width - 20.0f, height - ImGui::GetCursorPosY() - controlsHeight);
        if (area.y < 140.0f) area.y = 140.0f;

        ImGui::BeginChild("##view3d", area, ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar);
        const ImVec2 viewSize = ImGui::GetContentRegionAvail();
        if (viewSize.x >= 16.0f && viewSize.y >= 16.0f) {
            const int spriteForCamera = directionForAzimuth(camera_.azimuthDegrees);
            const SpriteSlot& cameraSlot = project_.character.slot(emotion_, spriteForCamera);
            BillboardDraw billboard;
            billboard.height = project_.character.worldHeight;
            billboard.pivotU = pivotU(project_.character, cameraSlot);
            billboard.pivotV = pivotV(project_.character, cameraSlot);
            if (cameraSlot.hasSprite()) {
                const TextureCache::Entry& entry =
                    textures_.get(project_.slotAbsolutePath(emotion_, spriteForCamera));
                billboard.texture = entry.texture;
                billboard.aspect = entry.height > 0
                                       ? static_cast<float>(entry.width) / static_cast<float>(entry.height)
                                       : 1.0f;
            }

            preview_.render(static_cast<int>(viewSize.x), static_cast<int>(viewSize.y), camera_,
                            billboard, showGrid_, showShadow_, checkerBackground_, showKartBox_);
            ImGui::Image(toTex(preview_.colorTexture()), viewSize, ImVec2(0, 1), ImVec2(1, 0));

            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                const float wheel = ImGui::GetIO().MouseWheel;
                if (wheel != 0.0f) {
                    camera_.distance = clampf(camera_.distance * (1.0f - wheel * 0.12f), 1.2f, 14.0f);
                }
            }
            if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                camera_.azimuthDegrees += delta.x * 0.45f;
                camera_.elevationDegrees = clampf(camera_.elevationDegrees - delta.y * 0.35f, -30.0f, 75.0f);
                camera_.autoRotate = false;
                while (camera_.azimuthDegrees >= 360.0f) camera_.azimuthDegrees -= 360.0f;
                while (camera_.azimuthDegrees < 0.0f) camera_.azimuthDegrees += 360.0f;
            }

            // Overlay text.
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const ImVec2 imageMin = ImGui::GetItemRectMin();
            ImGui::SetCursorScreenPos(ImVec2(imageMin.x + 12.0f, imageMin.y + 10.0f));
            ImGui::BeginGroup();
            ImGui::TextColored(ImVec4(0.85f, 0.88f, 0.92f, 0.95f), "camera %.1f deg -> sprite %02d",
                               static_cast<double>(camera_.azimuthDegrees), spriteForCamera);
            if (!cameraSlot.hasSprite()) {
                ImGui::TextColored(kWarn, "Missing sprite for %s %02d - import it to preview",
                                   emotionDisplayName(emotion_), spriteForCamera);
            } else if (billboard.texture == 0) {
                ImGui::TextColored(kBad, "Image could not be loaded: %s",
                                   fsx::fileName(cameraSlot.relativePath).c_str());
            }
            ImGui::EndGroup();
            (void)drawList;
        }
        ImGui::EndChild();

        const int spriteForCamera = directionForAzimuth(camera_.azimuthDegrees);
        if (spriteForCamera != direction_) direction_ = spriteForCamera;

        if (ImGui::Button("Reset camera")) {
            camera_.azimuthDegrees = static_cast<float>(direction_) * kDegreesPerDirection;
            camera_.elevationDegrees = 16.0f;
            camera_.distance = 4.6f;
            camera_.autoRotate = false;
        }
        ImGui::SameLine();
        ImGui::Checkbox("Auto rotate", &camera_.autoRotate);
        ImGui::SameLine();
        ImGui::BeginDisabled(!camera_.autoRotate);
        ImGui::Checkbox("Paused", &camera_.autoRotatePaused);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &snapToDirections_);
        ImGui::SameLine();
        ImGui::Checkbox("Grid", &showGrid_);
        ImGui::SameLine();
        ImGui::Checkbox("Shadow", &showShadow_);
        ImGui::SameLine();
        ImGui::Checkbox("Checker", &checkerBackground_);
        ImGui::SameLine();
        if (ImGui::Checkbox("Kart box", &showKartBox_)) {
            if (showKartBox_) setStatus("Amber box = kart body: 1.6 x 2.5 m, 1.0 m tall.");
        }

        if (snapToDirections_ && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const float snapped = std::round(camera_.azimuthDegrees / kDegreesPerDirection) * kDegreesPerDirection;
            camera_.azimuthDegrees = snapped >= 360.0f ? 0.0f : snapped;
        }

        ImGui::SetNextItemWidth(130.0f);
        if (ImGui::SliderFloat("Yaw", &camera_.azimuthDegrees, 0.0f, 360.0f, "%.1f deg")) {
            camera_.autoRotate = false;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0f);
        ImGui::SliderFloat("Pitch", &camera_.elevationDegrees, -30.0f, 75.0f, "%.0f deg");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0f);
        ImGui::SliderFloat("Distance", &camera_.distance, 1.2f, 14.0f, "%.1f m");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        float worldHeight = project_.character.worldHeight;
        if (ImGui::SliderFloat("Height", &worldHeight, 0.4f, 2.5f, "%.2f m")) {
            project_.character.worldHeight = worldHeight;
            project_.dirty = true;
            reportDirty_ = true;
        }
        if (ImGui::IsItemActivated()) project_.pushUndo("World height");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("How tall the character is drawn in the game (exported as 'height').\n"
                              "Compare it with the amber kart box: 1.0 m tall, 2.5 m long.");
        }
    } else {
        drawInspector2D(width, height);
    }
}

void App::drawInspector2D(float width, float height)
{
    const SpriteSlot& slot = project_.character.slot(emotion_, direction_);

    const float controlsHeight = 74.0f;
    ImVec2 area(width - 20.0f, height - ImGui::GetCursorPosY() - controlsHeight);
    if (area.y < 140.0f) area.y = 140.0f;

    ImGui::BeginChild("##view2d", area, ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
    const ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##canvas", canvasSize,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle |
                               ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    if (checkerBackground_) drawCheckerboard(drawList, canvasMin, ImVec2(canvasMin.x + canvasSize.x,
                                                                        canvasMin.y + canvasSize.y), 16.0f);
    else drawList->AddRectFilled(canvasMin, ImVec2(canvasMin.x + canvasSize.x, canvasMin.y + canvasSize.y),
                                 lightBackground2D_ ? IM_COL32(214, 218, 224, 255)
                                                    : IM_COL32(24, 26, 30, 255));

    if (!slot.hasSprite()) {
        const char* text = "No sprite in this direction";
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        drawList->AddText(ImVec2(canvasMin.x + (canvasSize.x - textSize.x) * 0.5f,
                                 canvasMin.y + (canvasSize.y - textSize.y) * 0.5f),
                          IM_COL32(120, 128, 140, 255), text);
        ImGui::EndChild();
        ImGui::TextColored(kMuted, "Import an image to inspect and align it.");
        return;
    }

    const TextureCache::Entry& entry = textures_.get(project_.slotAbsolutePath(emotion_, direction_));
    if (entry.texture == 0) {
        drawList->AddText(ImVec2(canvasMin.x + 12.0f, canvasMin.y + 12.0f),
                          IM_COL32(230, 120, 110, 255), "Image file could not be loaded.");
        ImGui::EndChild();
        return;
    }

    const float imageWidth = static_cast<float>(entry.width);
    const float imageHeight = static_cast<float>(entry.height);
    if (fit2D_) {
        const float fitScale = std::min((canvasSize.x - 60.0f) / imageWidth,
                                        (canvasSize.y - 60.0f) / imageHeight);
        zoom2D_ = clampf(fitScale, 0.05f, 8.0f);
        pan2Dx_ = 0.0f;
        pan2Dy_ = 0.0f;
        fit2D_ = false;
    }

    if (hovered && ImGui::GetIO().MouseWheel != 0.0f) {
        zoom2D_ = clampf(zoom2D_ * (1.0f + ImGui::GetIO().MouseWheel * 0.12f), 0.05f, 16.0f);
    }

    const float drawWidth = imageWidth * zoom2D_;
    const float drawHeight = imageHeight * zoom2D_;

    // Pivot handle position in screen space (updated after pan is resolved).
    float pivotScreenX = 0.0f;
    float pivotScreenY = 0.0f;
    bool pivotHot = false;

    if (active && !ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        const float u = pivotU(project_.character, slot);
        const float v = pivotV(project_.character, slot);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float currentMinX = canvasMin.x + (canvasSize.x - drawWidth) * 0.5f + pan2Dx_;
        const float currentMinY = canvasMin.y + (canvasSize.y - drawHeight) * 0.5f + pan2Dy_;
        pivotScreenX = currentMinX + u * drawWidth;
        pivotScreenY = currentMinY + v * drawHeight;
        pivotHot = std::fabs(mouse.x - pivotScreenX) < 14.0f && std::fabs(mouse.y - pivotScreenY) < 14.0f;
    }

    if (active && (pivotDragging_ || pivotHot || ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const float minX = canvasMin.x + (canvasSize.x - drawWidth) * 0.5f + pan2Dx_;
        const float minY = canvasMin.y + (canvasSize.y - drawHeight) * 0.5f + pan2Dy_;
        const float u = clampf((mouse.x - minX) / drawWidth, 0.0f, 1.0f);
        const float v = clampf((mouse.y - minY) / drawHeight, 0.0f, 1.0f);
        const bool nearPivot =
            std::fabs(mouse.x - (minX + pivotU(project_.character, slot) * drawWidth)) < 16.0f &&
            std::fabs(mouse.y - (minY + pivotV(project_.character, slot) * drawHeight)) < 16.0f;
        if (pivotDragging_ || pivotHot || nearPivot) {
            if (!pivotDragging_) {
                project_.pushUndo("Move pivot");
                pivotDragging_ = true;
            }
            project_.setSlotPivot(emotion_, direction_, u, v, true);
        } else {
            pan2Dx_ += ImGui::GetIO().MouseDelta.x;
            pan2Dy_ += ImGui::GetIO().MouseDelta.y;
        }
    }
    if (pivotDragging_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) pivotDragging_ = false;

    const float minX = canvasMin.x + (canvasSize.x - drawWidth) * 0.5f + pan2Dx_;
    const float minY = canvasMin.y + (canvasSize.y - drawHeight) * 0.5f + pan2Dy_;
    const ImVec2 imageMin(minX, minY);
    const ImVec2 imageMax(minX + drawWidth, minY + drawHeight);

    drawList->AddImage(toTex(entry.texture), imageMin, imageMax, ImVec2(0, 0), ImVec2(1, 1));
    drawList->AddRect(imageMin, imageMax, IM_COL32(90, 96, 108, 200));

    const float u = pivotU(project_.character, slot);
    const float v = pivotV(project_.character, slot);
    pivotScreenX = minX + u * drawWidth;
    pivotScreenY = minY + v * drawHeight;

    if (axes2D_) {
        // Horizontal / vertical axes through the pivot and the ground baseline.
        drawList->AddLine(ImVec2(minX, pivotScreenY), ImVec2(imageMax.x, pivotScreenY),
                          IM_COL32(90, 200, 120, 190), 1.0f);
        drawList->AddLine(ImVec2(pivotScreenX, minY), ImVec2(pivotScreenX, imageMax.y),
                          IM_COL32(220, 110, 110, 190), 1.0f);
        drawList->AddLine(ImVec2(minX, pivotScreenY), ImVec2(imageMax.x, pivotScreenY),
                          IM_COL32(220, 200, 90, 230), 1.4f);
        // Centre guide.
        const float centreX = minX + drawWidth * 0.5f;
        for (float y = minY; y < imageMax.y; y += 8.0f) {
            drawList->AddLine(ImVec2(centreX, y), ImVec2(centreX, std::min(y + 4.0f, imageMax.y)),
                              IM_COL32(120, 130, 150, 120), 1.0f);
        }
    }

    // Pivot handle.
    drawList->AddCircle(ImVec2(pivotScreenX, pivotScreenY), 8.0f, IM_COL32(255, 220, 120, 255), 20, 2.0f);
    drawList->AddLine(ImVec2(pivotScreenX - 12.0f, pivotScreenY), ImVec2(pivotScreenX + 12.0f, pivotScreenY),
                      IM_COL32(255, 220, 120, 255), 1.0f);
    drawList->AddLine(ImVec2(pivotScreenX, pivotScreenY - 12.0f), ImVec2(pivotScreenX, pivotScreenY + 12.0f),
                      IM_COL32(255, 220, 120, 255), 1.0f);

    const std::string info = formatText("%dx%d px   zoom %.0f%%   pivot %.3f, %.3f", entry.width,
                                        entry.height, static_cast<double>(zoom2D_ * 100.0f),
                                        static_cast<double>(u), static_cast<double>(v));
    drawList->AddText(ImVec2(canvasMin.x + 10.0f, canvasMin.y + 8.0f), IM_COL32(200, 206, 216, 220),
                      info.c_str());

    ImGui::EndChild();

    if (ImGui::Button("Fit")) fit2D_ = true;
    ImGui::SameLine();
    if (ImGui::Button("100%")) { zoom2D_ = 1.0f; pan2Dx_ = 0.0f; pan2Dy_ = 0.0f; }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0f);
    ImGui::SliderFloat("Zoom", &zoom2D_, 0.05f, 8.0f, "%.2fx");
    ImGui::SameLine();
    ImGui::Checkbox("Checker", &checkerBackground_);
    ImGui::SameLine();
    ImGui::Checkbox("Guides", &axes2D_);
    ImGui::SameLine();
    ImGui::Checkbox("Light bg", &lightBackground2D_);
    ImGui::TextColored(kMuted, "Drag the yellow pivot handle to align the sprite; drag elsewhere to pan.");
}

// ---------------------------------------------------------------------------
// Right panel: selected sprite
// ---------------------------------------------------------------------------

void App::drawRightPanel(float width, float height)
{
    (void)width;
    (void)height;
    if (project_.root.empty()) {
        ImGui::TextColored(kMuted, "No character open");
        return;
    }

    const bool tabsOpen = ImGui::BeginTabBar("##rightTabs");
    const ImGuiTabItemFlags spriteFlags =
        probeTab_ == 0 ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    if (tabsOpen && ImGui::BeginTabItem("Sprite", nullptr, spriteFlags)) {
    const SpriteSlot& slot = project_.character.slot(emotion_, direction_);
    ImGui::TextColored(kAccent, "Selected sprite");
    ImGui::Text("%s  -  direction %02d", emotionDisplayName(emotion_), direction_);
    ImGui::TextColored(kMuted, "%s (%.1f degrees)", directionInfo(direction_).name,
                       static_cast<double>(directionInfo(direction_).degrees));
    ImGui::Separator();

    const float thumbBox = 150.0f;
    const ImVec2 thumbOrigin = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(thumbOrigin, ImVec2(thumbOrigin.x + thumbBox, thumbOrigin.y + thumbBox),
                            IM_COL32(24, 26, 30, 255), 6.0f);
    if (checkerBackground_) {
        drawCheckerboard(drawList, thumbOrigin, ImVec2(thumbOrigin.x + thumbBox, thumbOrigin.y + thumbBox), 12.0f);
    }
    if (slot.hasSprite()) {
        const std::string path = project_.slotAbsolutePath(emotion_, direction_);
        const TextureCache::Entry& entry = textures_.get(path);
        if (entry.texture != 0) {
            const float scale = std::min((thumbBox - 12.0f) / static_cast<float>(entry.width),
                                         (thumbBox - 12.0f) / static_cast<float>(entry.height));
            const float halfW = static_cast<float>(entry.width) * scale * 0.5f;
            const float halfH = static_cast<float>(entry.height) * scale * 0.5f;
            const ImVec2 center(thumbOrigin.x + thumbBox * 0.5f, thumbOrigin.y + thumbBox * 0.5f);
            drawList->AddImage(toTex(entry.texture), ImVec2(center.x - halfW, center.y - halfH),
                               ImVec2(center.x + halfW, center.y + halfH), ImVec2(0, 0), ImVec2(1, 1));
        } else {
            drawList->AddText(ImVec2(thumbOrigin.x + 10.0f, thumbOrigin.y + 10.0f),
                              IM_COL32(230, 120, 110, 255), "load failed");
        }
    } else {
        drawList->AddText(ImVec2(thumbOrigin.x + 48.0f, thumbOrigin.y + 66.0f),
                          IM_COL32(120, 128, 140, 255), "empty");
    }
    ImGui::Dummy(ImVec2(thumbBox, thumbBox));
    ImGui::Spacing();

    if (slot.hasSprite()) {
        const std::string path = project_.slotAbsolutePath(emotion_, direction_);
        ImGui::TextColored(kMuted, "File");
        ImGui::TextWrapped("%s", fsx::fileName(slot.relativePath).c_str());
        ImGui::TextColored(kMuted, "Path");
        ImGui::TextWrapped("%s", slot.relativePath.c_str());
        ImGui::TextColored(kMuted, "Original size");
        ImGui::Text("%d x %d px", slot.sourceWidth, slot.sourceHeight);
        const std::uint64_t bytes = fsx::fileSize(path);
        ImGui::TextColored(kMuted, "On disk");
        ImGui::Text("%.1f KB", static_cast<double>(bytes) / 1024.0);
        if (!fsx::exists(path)) {
            ImGui::TextColored(kBad, "File is missing on disk.");
        }
    } else {
        ImGui::TextColored(kMuted, "No image in this direction yet.");
    }

    ImGui::Spacing();
    const float buttonWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(slot.hasSprite() ? "Replace..." : "Import...", ImVec2(buttonWidth, 30.0f))) {
        if (slot.hasSprite()) replaceSelected();
        else importIntoSelected();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!slot.hasSprite());
    if (ImGui::Button("Remove", ImVec2(buttonWidth, 30.0f))) removeSelected();
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kAccent, "Pivot");

    bool overridePivot = slot.pivotOverridden;
    float pivotUValue = pivotU(project_.character, slot);
    float pivotVValue = pivotV(project_.character, slot);
    ImGui::SetNextItemWidth(-60.0f);
    const bool uChanged = ImGui::SliderFloat("Pivot X", &pivotUValue, 0.0f, 1.0f, "%.3f");
    if (ImGui::IsItemActivated()) project_.pushUndo("Pivot");
    if (uChanged) project_.setSlotPivot(emotion_, direction_, pivotUValue, pivotVValue, true);
    ImGui::SetNextItemWidth(-60.0f);
    const bool vChanged = ImGui::SliderFloat("Pivot Y", &pivotVValue, 0.0f, 1.0f, "%.3f");
    if (ImGui::IsItemActivated()) project_.pushUndo("Pivot");
    if (vChanged) project_.setSlotPivot(emotion_, direction_, pivotUValue, pivotVValue, true);

    if (ImGui::Checkbox("Custom pivot for this sprite", &overridePivot)) {
        project_.pushUndo("Pivot override");
        project_.setSlotPivot(emotion_, direction_, pivotUValue, pivotVValue, overridePivot);
    }
    ImGui::TextColored(kMuted, "Shared default: %.3f, %.3f",
                       static_cast<double>(project_.character.defaultPivotU),
                       static_cast<double>(project_.character.defaultPivotV));

    if (ImGui::Button("Bottom centre", ImVec2(buttonWidth, 0.0f))) {
        project_.pushUndo("Reset pivot");
        project_.setSlotPivot(emotion_, direction_, 0.5f, 1.0f, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Use shared", ImVec2(buttonWidth, 0.0f))) {
        project_.pushUndo("Use shared pivot");
        project_.setSlotPivot(emotion_, direction_, project_.character.defaultPivotU,
                              project_.character.defaultPivotV, false);
    }
    if (ImGui::Button("Copy pivot", ImVec2(buttonWidth, 0.0f))) {
        clipboardPivotU_ = pivotUValue;
        clipboardPivotV_ = pivotVValue;
        setStatus("Pivot copied.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Paste pivot", ImVec2(buttonWidth, 0.0f))) {
        project_.pushUndo("Paste pivot");
        project_.setSlotPivot(emotion_, direction_, clipboardPivotU_, clipboardPivotV_, true);
    }
    if (ImGui::Button("Make default", ImVec2(buttonWidth, 0.0f))) {
        project_.pushUndo("Set default pivot");
        project_.setDefaultPivot(pivotUValue, pivotVValue);
        setStatus("Shared default pivot updated.");
    }
    ImGui::SameLine();
    if (ImGui::Button("All emotions", ImVec2(buttonWidth, 0.0f))) {
        project_.pushUndo("Copy pivot to all emotions");
        project_.copyPivotToDirectionAllEmotions(direction_);
        setStatus("Pivot copied to the same direction in every emotion.");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kAccent, "Bulk import");
    if (ImGui::Button("Import 16 images...", ImVec2(-1.0f, 0.0f))) beginBulkEmotionImport();
    if (ImGui::Button("Import character folder...", ImVec2(-1.0f, 0.0f))) beginBulkDirectoryImport();
    if (ImGui::Button("Fill by symmetrical sprites", ImVec2(-1.0f, 0.0f))) {
        int filled = 0;
        std::string error;
        if (project_.fillSymmetricalSprites(error, &filled)) {
            setStatus(std::to_string(filled) + " symmetrical sprite(s) filled.");
        } else {
            setStatus(error);
        }
    }
    ImGui::TextColored(kMuted,
                       "Imports only one side, then mirrors the filled slots horizontally.");

        ImGui::EndTabItem();
    }
    const ImGuiTabItemFlags identityFlags =
        probeTab_ == 1 ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    if (tabsOpen && ImGui::BeginTabItem("Character", nullptr, identityFlags)) {
        drawIdentityPanel();
        ImGui::EndTabItem();
    }

    const ImGuiTabItemFlags aiFlags =
        probeTab_ == 2 ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    if (tabsOpen && ImGui::BeginTabItem("Personality & AI", nullptr, aiFlags)) {
        drawPersonalityPanel();
        ImGui::EndTabItem();
    }
    if (tabsOpen) {
        ImGui::EndTabBar();
        probeTab_ = -1;
    }
}

void App::syncIdentity()
{
    if (syncedRoot_ == project_.root) return;
    syncedRoot_ = project_.root;
    std::snprintf(nameEdit_, sizeof(nameEdit_), "%s", project_.character.name.c_str());
    std::snprintf(descriptionEdit_, sizeof(descriptionEdit_), "%s",
                  project_.character.description.c_str());
    const std::string id = project_.character.id.empty() ? "my_character" : project_.character.id;
    std::snprintf(packIdEdit_, sizeof(packIdEdit_), "%s",
                  sanitizePackId(id + "_pack").c_str());
    std::snprintf(packNameEdit_, sizeof(packNameEdit_), "%s",
                  project_.character.name.empty() ? id.c_str() : project_.character.name.c_str());
    gameContentRoot_ = findGameContentRoot();
}

void App::chooseIcon()
{
    if (project_.root.empty()) {
        setStatus("Create or open a character first.");
        return;
    }
    std::string file;
    if (!openImageFile(file, "Choose character icon")) return;
    project_.pushUndo("Icon");
    std::string error;
    if (!project_.setIcon(file, error)) {
        setStatus(error);
        return;
    }
    textures_.clear();
    reportDirty_ = true;
    setStatus("Icon set to " + fsx::fileName(file));
}

void App::removeIcon()
{
    if (project_.character.iconFile.empty()) return;
    project_.pushUndo("Remove icon");
    project_.clearIcon();
    textures_.clear();
    reportDirty_ = true;
    setStatus("Icon removed.");
}

void App::drawIdentityPanel()
{
    syncIdentity();

    ImGui::TextColored(kAccent, "Character");
    ImGui::TextWrapped("Name, description and icon travel with the exported character and are shown "
                       "on the race setup screen.");
    ImGui::Spacing();

    ImGui::TextColored(kMuted, "Display name");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##charName", nameEdit_, sizeof(nameEdit_))) {
        project_.character.name = nameEdit_;
        project_.dirty = true;
        reportDirty_ = true;
    }
    if (ImGui::IsItemActivated()) project_.pushUndo("Character name");

    ImGui::TextColored(kMuted, "Description");
    if (ImGui::InputTextMultiline("##charDescription", descriptionEdit_, sizeof(descriptionEdit_),
                                  ImVec2(-1.0f, 84.0f))) {
        project_.character.description = descriptionEdit_;
        project_.dirty = true;
    }
    if (ImGui::IsItemActivated()) project_.pushUndo("Description");

    ImGui::TextColored(kMuted, "Icon");
    const float iconBox = 84.0f;
    const ImVec2 iconOrigin = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(iconOrigin,
                            ImVec2(iconOrigin.x + iconBox, iconOrigin.y + iconBox),
                            IM_COL32(24, 26, 30, 255), 6.0f);
    if (!project_.character.iconFile.empty()) {
        const TextureCache::Entry& entry = textures_.get(project_.iconAbsolutePath());
        if (entry.texture != 0 && entry.width > 0 && entry.height > 0) {
            const float scale = std::min((iconBox - 12.0f) / static_cast<float>(entry.width),
                                         (iconBox - 12.0f) / static_cast<float>(entry.height));
            const float halfW = static_cast<float>(entry.width) * scale * 0.5f;
            const float halfH = static_cast<float>(entry.height) * scale * 0.5f;
            const ImVec2 center(iconOrigin.x + iconBox * 0.5f, iconOrigin.y + iconBox * 0.5f);
            drawList->AddImage(toTex(entry.texture), ImVec2(center.x - halfW, center.y - halfH),
                               ImVec2(center.x + halfW, center.y + halfH), ImVec2(0, 0),
                               ImVec2(1, 1));
        } else {
            drawList->AddText(ImVec2(iconOrigin.x + 12.0f, iconOrigin.y + 36.0f),
                              IM_COL32(230, 120, 110, 255), "load failed");
        }
    } else {
        drawList->AddText(ImVec2(iconOrigin.x + 22.0f, iconOrigin.y + 36.0f),
                          IM_COL32(120, 128, 140, 255), "no icon");
    }
    ImGui::Dummy(ImVec2(iconBox, iconBox));
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (ImGui::Button("Choose icon...", ImVec2(160.0f, 0.0f))) chooseIcon();
    ImGui::BeginDisabled(project_.character.iconFile.empty());
    if (ImGui::Button("Remove icon", ImVec2(160.0f, 0.0f))) removeIcon();
    ImGui::EndDisabled();
    ImGui::TextColored(kMuted, "%.0f x %.0f px recommended", 128.0, 128.0);
    ImGui::EndGroup();

    ImGui::TextColored(kMuted, "World height");
    float worldHeight = project_.character.worldHeight;
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##worldHeight", &worldHeight, 0.4f, 2.5f, "%.2f m")) {
        project_.character.worldHeight = worldHeight;
        project_.dirty = true;
        reportDirty_ = true;
    }
    if (ImGui::IsItemActivated()) project_.pushUndo("World height");
    ImGui::TextColored(kMuted, "Drawn this tall in the game. The amber box in the 3D preview is a "
                               "kart body: 1.6 x 2.5 m, 1.0 m tall.");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kAccent, "Game pack");
    ImGui::TextWrapped("Export builds one sprite sheet plus the pack manifest the game reads.");
    ImGui::TextColored(kMuted, "Pack id (folder name)");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##packId", packIdEdit_, sizeof(packIdEdit_));
    ImGui::TextColored(kMuted, "Pack name");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##packName", packNameEdit_, sizeof(packNameEdit_));

    const AtlasPlan plan = planAtlasLayout(project_.character);
    if (plan.cellCount == 0) {
        ImGui::TextColored(kWarn, "Import sprites to build a sprite sheet.");
    } else {
        ImGui::TextWrapped("Sheet: %d x %d frames of %d x %d px = %d x %d px", plan.columns,
                           plan.rows, plan.frameWidth, plan.frameHeight, plan.atlasWidth,
                           plan.atlasHeight);
        if (plan.cellCount < kSpriteSlotCount) {
            ImGui::TextWrapped("%d of %d sprites packed; empty directions reuse the nearest frame.",
                               plan.cellCount, kSpriteSlotCount);
        }
        if (!plan.warning.empty()) ImGui::TextColored(kWarn, "%s", plan.warning.c_str());
    }

    ImGui::Checkbox("Install into game Content/Packs", &installToGame_);
    if (gameContentRoot_.empty()) {
        ImGui::TextColored(kWarn, "Game Content folder not found next to this editor.");
    } else {
        ImGui::TextWrapped("%s", gameContentRoot_.c_str());
    }
}

void App::drawPersonalityPanel()
{
    ImGui::TextColored(kAccent, "Personality");
    ImGui::TextWrapped("How computer-controlled racers using this character behave. Your own kart "
                       "is never affected by these values.");
    ImGui::Spacing();

    auto applyPreset = [this](const char* label, float skill, float aggression) {
        if (!ImGui::Button(label)) return;
        project_.pushUndo("AI personality");
        project_.character.aiSkill = skill;
        project_.character.aiAggression = aggression;
        project_.dirty = true;
        reportDirty_ = true;
    };

    float skill = project_.character.aiSkill;
    ImGui::SetNextItemWidth(-104.0f);
    const bool skillChanged = ImGui::SliderFloat("AI skill", &skill, kAiSkillMin, kAiSkillMax, "%.3f");
    if (ImGui::IsItemActivated()) project_.pushUndo("AI skill");
    if (skillChanged) {
        project_.character.aiSkill = skill;
        project_.dirty = true;
        reportDirty_ = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Scales an AI racer's top speed and acceleration.\n"
                          "1.000 is the authored baseline; lower values are slower.");
    }
    ImGui::TextColored(kMuted, "  top speed x%.3f   acceleration x%.3f",
                       1.0f - (1.0f - project_.character.aiSkill) * 0.55f,
                       1.0f - (1.0f - project_.character.aiSkill) * 0.40f);

    ImGui::Spacing();
    float aggression = project_.character.aiAggression;
    ImGui::SetNextItemWidth(-104.0f);
    const bool aggressionChanged =
        ImGui::SliderFloat("AI aggression", &aggression, kAiAggressionMin, kAiAggressionMax, "%.3f");
    if (ImGui::IsItemActivated()) project_.pushUndo("AI aggression");
    if (aggressionChanged) {
        project_.character.aiAggression = aggression;
        project_.dirty = true;
        reportDirty_ = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Scales AI steering gain, corner commitment and risk taking.\n"
                          "Higher values overtake and defend more, lower values stay tidy.");
    }
    ImGui::TextColored(kMuted, "  steering x%.3f   corner speed x%.3f",
                       static_cast<double>(project_.character.aiAggression),
                       static_cast<double>(0.99f + 0.03f * project_.character.aiAggression));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kMuted, "Presets");
    applyPreset("Rookie", 0.86f, 0.86f);
    ImGui::SameLine();
    applyPreset("Balanced", 1.0f, 1.0f);
    ImGui::SameLine();
    applyPreset("Aggressive", 1.0f, 1.2f);
    ImGui::SameLine();
    applyPreset("Champion", 1.04f, 1.05f);

    ImGui::Spacing();
    ImGui::TextColored(kMuted, "Engine range: skill %.2f - %.2f, aggression %.2f - %.2f.",
                       static_cast<double>(kAiSkillMin), static_cast<double>(kAiSkillMax),
                       static_cast<double>(kAiAggressionMin), static_cast<double>(kAiAggressionMax));
    ImGui::TextWrapped("Values are written as ai_skill and ai_aggression in character.json, exactly as "
                       "the game reads them.");

    ImGui::Spacing();
    if (ImGui::Button("Reset to balanced", ImVec2(-1.0f, 0.0f))) {
        project_.pushUndo("Reset AI personality");
        project_.character.aiSkill = kAiSkillDefault;
        project_.character.aiAggression = kAiAggressionDefault;
        project_.dirty = true;
        reportDirty_ = true;
    }
}

// ---------------------------------------------------------------------------
// Status bar
// ---------------------------------------------------------------------------

void App::drawStatusBar(float width)
{
    (void)width;
    ImGui::Separator();
    if (!status_.empty() && ImGui::GetTime() - statusTime_ < 6.0) {
        ImGui::TextColored(kAccent, "%s", status_.c_str());
    } else {
        ensureReport();
        ImGui::TextColored(kMuted, "Ready");
        if (!project_.root.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kMuted, "| %d/%d sprites", project_.character.importedCount(),
                               kSpriteSlotCount);
            ImGui::SameLine();
            if (report_.errorCount > 0) ImGui::TextColored(kBad, "| %d errors, %d warnings",
                                                           report_.errorCount, report_.warningCount);
            else if (report_.warningCount > 0) ImGui::TextColored(kWarn, "| %d warnings",
                                                                  report_.warningCount);
            else ImGui::TextColored(kGood, "| all checks pass");
        }
    }
}

} // namespace sdk
