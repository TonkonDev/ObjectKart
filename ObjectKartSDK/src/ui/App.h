#pragma once

#include "core/Kart.h"
#include "core/Pack.h"
#include "core/Project.h"
#include "gfx/Preview3D.h"
#include "gfx/TextureCache.h"

#include <SDL.h>

#include "imgui.h"

#include <string>
#include <vector>

namespace sdk {

// Single-window editor: toolbar, emotion + radial direction panel, preview,
// sprite inspector. Everything character-sprite related lives here; gameplay
// values deliberately do not.
class App {
public:
    bool init(SDL_Window* window, std::string& error);
    void handleEvent(const SDL_Event& event);
    void frame();
    void shutdown();

    void requestQuit() { quitRequested_ = true; }
    bool shouldQuit() const { return quit_; }

    // Opens a character folder (used by the offscreen probes as well as the
    // normal Open action).
    bool loadProject(const std::string& folder, std::string& error);
    // Forces the right-hand tab: 0 = Sprite, 1 = Character, 2 = Personality & AI.
    void selectRightTab(int tab) { probeTab_ = tab; }
    // Opens the kart editor (used by the offscreen UI probe).
    void openKartEditorForProbe(const std::string& kartPath);

    // One reviewed row of a bulk import. Public so the mapping window helpers
    // can iterate it.
    struct BulkRow {
        std::string path;
        int emotion = 0;
        int direction = 0;
        bool enabled = true;
    };

private:
    // --------------------------------------------------------------- layout
    void drawToolbar(float width);
    void drawLeftPanel(float width, float height);
    void drawCenterPanel(float width, float height);
    void drawRightPanel(float width, float height);
    void drawIdentityPanel();
    void drawPersonalityPanel();
    void syncIdentity();
    void chooseIcon();
    void removeIcon();
    void drawStatusBar(float width);
    void drawDirectionWheel(float availableWidth);
    void drawInspector2D(float width, float height);
    void drawOverviewWindow();
    void drawValidationWindow();
    void drawNewCharacterWindow();
    void drawBulkImportWindow();
    void drawExitPrompt();
    void drawExportConfirm();
    void drawExportDone();
    void drawPackEditor();
    void drawKartEditor();
    void drawNewPackWindow();

    // ------------------------------------------------------------- kart editor
    void refreshKartList();
    void syncKartEditors();
    void openKartPath(const std::string& path);
    void newKartNow();
    void saveKartEditor(bool saveAs);
    bool doExport(const std::string& directory);

    // ------------------------------------------------------------- pack editor
    void refreshPackList();
    void syncPackEditors();
    void openPackRoot(const std::string& folder);
    void savePackEditor();
    void newPackNow();
    void choosePackImage(bool coverImage);
    void addCurrentCharacterToPack();
    void editCharacterFromPack(const std::string& relativePath);
    void clearLinkedPack();

    // ------------------------------------------------------------ behaviour
    void selectDirection(int direction, bool syncCamera = true);
    void importIntoSelected();
    void replaceSelected();
    void removeSelected();
    void importFilesIntoSelection(const std::vector<std::string>& files);
    void beginBulkEmotionImport();
    void beginBulkDirectoryImport();
    void confirmBulkImport();
    void rebuildBulkSummary();
    void saveProject(bool saveAs);
    void openProject();
    void newProjectNow();
    void exportProject();
    void runValidation();
    void ensureReport();
    void setStatus(const std::string& message);
    std::string selectedSpritePath() const;
    void syncCameraToDirection();
    void jumpToNextMissing();

    // ----------------------------------------------------------------- data
    Project project_;
    TextureCache textures_;
    Preview3D preview_;

    Emotion emotion_ = Emotion::Normal;
    int direction_ = 0;
    PreviewCamera camera_;
    bool preview3D_ = true;
    bool showGrid_ = true;
    bool showShadow_ = true;
    bool showKartBox_ = true;
    bool checkerBackground_ = false;

    // 2D inspector state
    float zoom2D_ = 1.0f;
    float pan2Dx_ = 0.0f;
    float pan2Dy_ = 0.0f;
    bool fit2D_ = true;
    bool axes2D_ = true;
    bool lightBackground2D_ = false;
    bool pivotDragging_ = false;
    float clipboardPivotU_ = 0.5f;
    float clipboardPivotV_ = 1.0f;

    // Panel sizing (resizable with the splitters).
    float leftWidth_ = 340.0f;
    float rightWidth_ = 330.0f;

    // Windows / dialogs
    bool showOverview_ = false;
    bool showValidation_ = false;
    bool showNewCharacter_ = false;
    bool showBulk_ = false;
    bool showExitPrompt_ = false;
    bool showExportConfirm_ = false;
    bool showExportDone_ = false;
    std::string pendingExportFolder_;
    std::string exportDoneText_;

    char nameEdit_[96] = "";
    char descriptionEdit_[1024] = "";
    char packIdEdit_[64] = "";
    char packNameEdit_[96] = "";
    bool installToGame_ = true;

    // Pack editor state (a separate top-level window).
    Pack pack_;
    bool packOpen_ = false;

    // Kart editor state.
    sdk::Kart kart_;
    std::string kartPath_;
    std::string kartStatus_;
    std::vector<std::string> kartFiles_;
    bool kartListLoaded_ = false;
    PreviewCamera kartCamera_;
    bool kartDirty_ = false;
    char kartIdEdit_[96] = "";
    char kartNameEdit_[96] = "";
    char kartDescriptionEdit_[1024] = "";
    char kartModelEdit_[512] = "";
    bool packDirty_ = false;
    bool packEditorOpen_ = false;
    bool kartEditorOpen_ = false;
    bool showNewPack_ = false;
    std::vector<std::string> packFolders_;
    std::string packStatus_;
    char packEditorIdEdit_[64] = "";
    char packEditorNameEdit_[96] = "";
    char packVersionEdit_[32] = "";
    char packGameVersionEdit_[32] = "";
    char packAuthorEdit_[96] = "";
    char packDescriptionEdit_[2048] = "";
    char packDependenciesEdit_[2048] = "";
    char packCharactersEdit_[8192] = "";
    char packKartsEdit_[4096] = "";
    char packTracksEdit_[4096] = "";
    char packItemsEdit_[4096] = "";
    char packSoundsEdit_[64] = "";
    char packMusicEdit_[64] = "";
    char newPackFolder_[1024] = "";
    char newPackId_[64] = "";
    char newPackName_[96] = "";

    // A character imported from Content/Packs keeps its original destination so
    // Export writes back to the same pack instead of asking for a new folder.
    std::string linkedPackRoot_;
    std::string linkedCharacterPath_;
    std::string linkedAtlasFileName_;
    std::string linkedKartId_;
    std::string linkedCharacterId_;

    std::string gameContentRoot_;
    std::string syncedRoot_;
    bool snapToDirections_ = false;
    bool quitRequested_ = false;
    bool quit_ = false;

    char newName_[96] = "";
    char newId_[96] = "";
    char newFolder_[1024] = "";

    int probeTab_ = -1;
    int bulkMode_ = 0; // 0 = 16 images into one emotion, 1 = character folder
    std::vector<BulkRow> bulkRows_;
    std::vector<std::string> bulkNotes_;
    std::vector<std::string> bulkUnsupported_;
    std::vector<std::string> bulkUnrecognised_;
    int bulkEmotion_ = 0;
    int bulkDuplicateCount_ = 0;
    int bulkReplacementCount_ = 0;
    int bulkMissingCount_ = 0;

    ValidationReport report_;
    bool reportDirty_ = true;

    std::string pendingDrop_;
    std::string status_;
    double statusTime_ = 0.0;

    ImVec2 wheelCenter_{0.0f, 0.0f};
    float wheelRadius_ = 0.0f;
    SDL_Window* window_ = nullptr;
};

} // namespace sdk
