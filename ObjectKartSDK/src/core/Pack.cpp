#include "core/Pack.h"

#include "assets/ImageIO.h"
#include "platform/PathUtil.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <set>

namespace sdk {
namespace {

std::string withSlashes(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

void collectJsonFiles(const std::string& dir, const std::string& root,
                      std::vector<std::string>& out)
{
    std::vector<fsx::DirItem> entries;
    std::string listError;
    if (!fsx::listDirectory(dir, entries, listError)) return;
    for (const fsx::DirItem& entry : entries) {
        if (entry.name == "." || entry.name == "..") continue;
        const std::string full = fsx::join(dir, entry.name);
        if (entry.isDirectory) {
            // A nested folder with its own manifest is another pack.
            if (fsx::exists(fsx::join(full, "manifest.json"))) continue;
            collectJsonFiles(full, root, out);
            continue;
        }
        if (entry.name == "manifest.json") continue;
        if (fsx::extension(entry.name) != "json") continue;
        std::string relative = full;
        if (full.size() > root.size() && full.compare(0, root.size(), root) == 0) {
            relative = full.substr(root.size());
            while (!relative.empty() && (relative.front() == '/' || relative.front() == '\\')) {
                relative.erase(relative.begin());
            }
        }
        out.push_back(withSlashes(relative));
    }
}

void addUnique(std::vector<std::string>& list, const std::string& value)
{
    if (value.empty()) return;
    for (const std::string& item : list) {
        if (item == value) return;
    }
    list.push_back(value);
}

void readStringArray(const nlohmann::json& root, const char* key,
                     std::vector<std::string>& out, const std::string& packRoot)
{
    if (!root.contains(key) || !root[key].is_array()) return;
    for (const auto& entry : root[key]) {
        if (!entry.is_string()) continue;
        const std::string value = withSlashes(entry.get<std::string>());
        if (value.empty()) continue;
        addUnique(out, value);
    }
    (void)packRoot;
}

void mergeDiscovered(const std::string& packRoot, const std::string& folder,
                     std::vector<std::string>& out)
{
    std::vector<std::string> found;
    collectJsonFiles(fsx::join(packRoot, folder), packRoot, found);
    std::sort(found.begin(), found.end());
    for (const std::string& path : found) addUnique(out, path);
}

} // namespace

bool Pack::load(const std::string& directory, std::string& error)
{
    if (directory.empty()) {
        error = "Choose a pack folder.";
        return false;
    }
    const std::string manifestPath = fsx::join(directory, "manifest.json");
    std::string text;
    if (!fsx::readTextFile(manifestPath, text, error)) {
        error = "Cannot read manifest.json in that folder.";
        return false;
    }
    nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        error = "manifest.json is not valid JSON.";
        return false;
    }

    Pack loaded;
    loaded.root = fsx::absolute(directory);
    loaded.id = json.value("id", std::string());
    if (loaded.id.empty()) {
        error = "manifest.json has no 'id' field.";
        return false;
    }
    loaded.name = json.value("name", loaded.id);
    loaded.version = json.value("version", "0.1.0");
    loaded.gameVersion = json.value("game_version", "0.1.0");
    loaded.description = json.value("description", std::string());
    loaded.author = json.value("author", std::string());
    loaded.icon = withSlashes(json.value("icon", std::string()));
    loaded.cover = withSlashes(json.value("cover", std::string()));
    loaded.sounds = json.value("sounds", std::string("Sounds"));
    loaded.music = json.value("music", std::string("Music"));

    if (json.contains("dependencies") && json["dependencies"].is_array()) {
        for (const auto& entry : json["dependencies"]) {
            if (entry.is_string()) addUnique(loaded.dependencies, entry.get<std::string>());
        }
    }
    readStringArray(json, "characters", loaded.characters, loaded.root);
    readStringArray(json, "karts", loaded.karts, loaded.root);
    readStringArray(json, "tracks", loaded.tracks, loaded.root);
    readStringArray(json, "items", loaded.items, loaded.root);

    // Existing manifests may omit lists (the engine auto-detects them).
    mergeDiscovered(loaded.root, "Characters", loaded.characters);
    mergeDiscovered(loaded.root, "Karts", loaded.karts);
    mergeDiscovered(loaded.root, "Tracks", loaded.tracks);
    mergeDiscovered(loaded.root, "Items", loaded.items);

    *this = loaded;
    error.clear();
    return true;
}

bool Pack::create(const std::string& parentDirectory, const std::string& id,
                  const std::string& name, std::string& error)
{
    if (parentDirectory.empty()) {
        error = "Choose where to create the pack.";
        return false;
    }
    const std::string cleanId = fsx::sanitizeName(id.empty() ? name : id);
    if (cleanId.empty()) {
        error = "Pack id is empty.";
        return false;
    }
    const std::string folder = fsx::join(parentDirectory, cleanId);
    if (fsx::exists(fsx::join(folder, "manifest.json"))) {
        error = "A pack already exists in that folder.";
        return false;
    }
    if (!fsx::createDirectories(folder)) {
        error = "Pack folder could not be created.";
        return false;
    }

    Pack fresh;
    fresh.root = fsx::absolute(folder);
    fresh.id = cleanId;
    fresh.name = name.empty() ? cleanId : name;
    *this = fresh;
    return save(error);
}

bool Pack::save(std::string& error)
{
    if (root.empty()) {
        error = "The pack has no folder.";
        return false;
    }
    if (!fsx::createDirectories(root)) {
        error = "Pack folder could not be created.";
        return false;
    }

    nlohmann::ordered_json json;
    const std::string manifestPath = fsx::join(root, "manifest.json");
    if (fsx::exists(manifestPath)) {
        std::string text;
        if (!fsx::readTextFile(manifestPath, text, error)) return false;
        nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
        if (parsed.is_discarded() || !parsed.is_object()) {
            error = "manifest.json is not valid JSON.";
            return false;
        }
        json = nlohmann::ordered_json::parse(parsed.dump(), nullptr, false);
        if (json.is_discarded()) json = nlohmann::ordered_json::object();
    } else {
        json = nlohmann::ordered_json::object();
    }

    json["schema"] = 1;
    json["id"] = id;
    json["name"] = name;
    json["version"] = version;
    json["game_version"] = gameVersion;
    if (description.empty()) json.erase("description");
    else json["description"] = description;
    if (author.empty()) json.erase("author");
    else json["author"] = author;
    if (icon.empty()) json.erase("icon");
    else json["icon"] = icon;
    if (cover.empty()) json.erase("cover");
    else json["cover"] = cover;
    json["dependencies"] = dependencies;
    json["characters"] = characters;
    json["karts"] = karts;
    json["tracks"] = tracks;
    json["items"] = items;
    if (sounds.empty()) json.erase("sounds");
    else json["sounds"] = sounds;
    if (music.empty()) json.erase("music");
    else json["music"] = music;

    if (!fsx::writeTextFile(manifestPath, json.dump(2) + "\n", error)) return false;
    error.clear();
    return true;
}

bool Pack::setImage(bool coverImage, const std::string& sourcePath, std::string& error)
{
    if (root.empty()) {
        error = "Open or create a pack first.";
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
    const std::string relative = std::string(coverImage ? "cover." : "icon.") + extension;
    if (!fsx::createDirectories(root)) {
        error = "Pack folder could not be created.";
        return false;
    }
    if (!fsx::copyFile(sourcePath, fsx::join(root, relative), true)) {
        error = "Could not copy the image into the pack.";
        return false;
    }
    std::string& target = coverImage ? cover : icon;
    if (!target.empty() && target != relative) fsx::removeFile(fsx::join(root, target));
    target = relative;
    error.clear();
    return true;
}

void Pack::clearImage(bool coverImage)
{
    std::string& target = coverImage ? cover : icon;
    if (target.empty()) return;
    if (!root.empty()) fsx::removeFile(fsx::join(root, target));
    target.clear();
}

std::string Pack::imagePath(bool coverImage) const
{
    const std::string& relative = coverImage ? cover : icon;
    if (root.empty() || relative.empty()) return std::string();
    return fsx::join(root, relative);
}

std::vector<std::string> Pack::discover(const std::string& contentRoot)
{
    std::vector<std::string> packs;
    if (contentRoot.empty()) return packs;
    const char* roots[] = {"Packs", "Mods"};
    for (const char* folder : roots) {
        const std::string dir = fsx::join(contentRoot, folder);
        std::vector<fsx::DirItem> entries;
        std::string listError;
        if (!fsx::listDirectory(dir, entries, listError)) continue;
        for (const fsx::DirItem& entry : entries) {
            if (!entry.isDirectory) continue;
            if (entry.name == "." || entry.name == "..") continue;
            const std::string candidate = fsx::join(dir, entry.name);
            if (fsx::exists(fsx::join(candidate, "manifest.json"))) {
                packs.push_back(fsx::absolute(candidate));
            }
        }
    }
    std::sort(packs.begin(), packs.end());
    return packs;
}

} // namespace sdk
