#pragma once

#include <string>
#include <vector>

namespace sdk {

// A complete ObjectKart content pack. The model deliberately keeps every
// content section as a list of paths relative to the pack root, so future kart
// and track editors can add files without changing the pack format.
struct Pack {
    std::string root;  // absolute pack folder
    std::string id;
    std::string name;
    std::string version = "0.1.0";
    std::string gameVersion = "0.1.0";
    std::string description;
    std::string author;

    // Optional images, stored inside the pack and referenced by manifest path.
    std::string icon;
    std::string cover;

    std::vector<std::string> dependencies;
    std::vector<std::string> characters;
    std::vector<std::string> karts;
    std::vector<std::string> tracks;
    std::vector<std::string> items;

    std::string sounds = "Sounds";
    std::string music = "Music";

    bool load(const std::string& directory, std::string& error);
    // Creates <parentDirectory>/<id>/manifest.json.
    bool create(const std::string& parentDirectory, const std::string& id,
                const std::string& name, std::string& error);
    bool save(std::string& error);

    bool setImage(bool coverImage, const std::string& sourcePath, std::string& error);
    void clearImage(bool coverImage);
    std::string imagePath(bool coverImage) const;

    // Pack folders inside <contentRoot>/Packs and <contentRoot>/Mods.
    static std::vector<std::string> discover(const std::string& contentRoot);
};

} // namespace sdk
