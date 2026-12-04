#pragma once

#include "Content/ContentTypes.h"

#include <set>
#include <string>
#include <vector>

namespace ok {

// Loads brand data, pack manifests and all content definitions from disk.
// Fatal problems are reported through errors(); the game keeps running with
// fallbacks so a broken mod cannot prevent startup.
class ContentRegistry {
public:
    bool load(const std::string& contentRoot);

    const Brand& brand() const { return brand_; }
    const std::vector<CharacterDef>& characters() const { return characters_; }
    const std::vector<KartDef>& karts() const { return karts_; }
    const std::vector<TrackDef>& tracks() const { return tracks_; }
    const std::vector<ItemDef>& items() const { return items_; }
    const std::vector<PackDef>& packs() const { return packs_; }

    const CharacterDef* findCharacter(const std::string& id) const;
    const KartDef* findKart(const std::string& id) const;
    const TrackDef* findTrack(const std::string& id) const;
    const ItemDef* findItem(const std::string& id) const;

    const std::vector<std::string>& errors() const { return errors_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    bool loaded() const { return loaded_; }
    const std::string& root() const { return contentRoot_; }

private:
    Brand brand_;
    std::vector<CharacterDef> characters_;
    std::vector<KartDef> karts_;
    std::vector<TrackDef> tracks_;
    std::vector<ItemDef> items_;
    std::vector<PackDef> packs_;
    std::vector<std::string> errors_;
    std::vector<std::string> warnings_;
    std::string contentRoot_;
    bool loaded_ = false;

    void addError(const std::string& text) { errors_.push_back(text); }
    void addWarning(const std::string& text) { warnings_.push_back(text); }

    bool loadBrand(const std::string& baseDir);
    bool loadPacks(const std::string& baseDir);
    bool loadModPacks(const std::string& modsDir);
    bool loadPack(const std::string& packRoot, std::set<std::string>& packIds);
    bool loadCharacter(const std::string& path, const std::string& packId);
    bool loadKart(const std::string& path, const std::string& packId);
    bool loadTrack(const std::string& path, const std::string& packId);
    bool loadItem(const std::string& path, const std::string& packId);
};

} // namespace ok
