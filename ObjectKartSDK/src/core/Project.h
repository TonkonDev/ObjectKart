#pragma once

#include "core/Character.h"
#include "core/EnginePack.h"
#include "core/ImportPlan.h"

#include <string>
#include <vector>

namespace sdk {

// Owns the character being edited plus its on-disk project folder, undo history
// and all file operations. Every mutation that changes metadata goes through
// this class so saving and undo stay consistent.
class Project {
public:
    Character character;
    std::string root;       // absolute project folder, empty until created/opened
    bool dirty = false;
    std::string lastError;

    // Undo snapshots keep the complete character; 100 steps is far more than a
    // sprite editing session needs and costs a few kilobytes each.
    static constexpr size_t kMaxUndo = 100;

    bool createNew(const std::string& directory, const std::string& id, const std::string& name,
                   std::string& error);
    bool open(const std::string& directory, std::string& error);
    bool save(std::string& error);

    // Writes an ObjectKart content pack: one sprite-sheet PNG plus engine-format
    // JSON and a manifest. See core/EnginePack.h.
    bool exportEnginePack(const std::string& packDirectory, const EnginePackOptions& options,
                          EnginePackResult& result, std::string& error);

    // Copies an image into the project as the character icon.
    bool setIcon(const std::string& sourcePath, std::string& error);
    void clearIcon();
    std::string iconAbsolutePath() const;

    // Imports one image into a slot. The source file is copied byte for byte;
    // it is never resized, re-encoded or cropped.
    bool importSprite(Emotion emotion, int direction, const std::string& sourcePath,
                      std::string& error, bool* replacedExisting = nullptr,
                      bool recordUndo = true);
    bool removeSprite(Emotion emotion, int direction, std::string& error, bool recordUndo = true);

    // Applies a reviewed bulk import plan as a single undo step.
    bool applyImportPlan(const ImportPlan& plan, std::string& error);

    void setSlotPivot(Emotion emotion, int direction, float u, float v, bool overridePivot);
    void setDefaultPivot(float u, float v);
    void copyPivotToDirectionAllEmotions(int direction);

    // Fills empty sprite slots with horizontally mirrored copies of their
    // counterpart (direction d mirrors to (16 - d) mod 16). Only slots that
    // are currently empty are touched; imported sprites are never replaced.
    // Returns the number of slots filled.
    bool fillSymmetricalSprites(std::string& error, int* filledCount = nullptr);

    std::string metadataPath() const { return root.empty() ? std::string() : fsxJoin(root, "character.json"); }
    std::string iconPath() const { return iconAbsolutePath(); }
    std::string slotAbsolutePath(Emotion emotion, int direction) const;
    bool slotFileExists(Emotion emotion, int direction) const;

    // ---------------------------------------------------------------- undo/redo
    void pushUndo(const std::string& label);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::string undoLabel() const { return undo_.empty() ? std::string() : undo_.back().label; }
    std::string redoLabel() const { return redo_.empty() ? std::string() : redo_.back().label; }
    void undo();
    void redo();
    void clearHistory();
    size_t undoDepth() const { return undo_.size(); }

private:
    struct Snapshot {
        std::string label;
        Character character;
    };
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;

    static std::string fsxJoin(const std::string& a, const std::string& b);
};

} // namespace sdk
