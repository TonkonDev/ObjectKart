#include "core/Kart.h"

#include "platform/PathUtil.h"

#include "nlohmann/json.hpp"

#include <fstream>

namespace sdk {

namespace {
std::array<float,3> readVec3(const nlohmann::json& j, const char* key, std::array<float,3> fallback) {
    if (!j.contains(key) || !j[key].is_array() || j[key].size() < 3) return fallback;
    std::array<float,3> v = fallback;
    for (int i = 0; i < 3; ++i) if (j[key][i].is_number()) v[i] = j[key][i].get<float>();
    return v;
}
}

bool Kart::loadFromFile(const std::string& path, std::string& error) {
    std::ifstream f(path);
    if (!f) { error = "Cannot open kart file."; return false; }
    nlohmann::json j;
    try { f >> j; } catch (...) { error = "Invalid JSON."; return false; }
    if (!j.is_object()) { error = "Kart root must be an object."; return false; }
    id = j.value("id", "");
    displayName = j.value("display_name", id);
    description = j.value("description", "");
    visualScale = j.value("visual_scale", 1.0f);
    model = j.value("model", "");
    bodyColor = readVec3(j, "body_color", bodyColor);
    accentColor = readVec3(j, "accent_color", accentColor);
    characterMount = readVec3(j, "character_mount", characterMount);
    if (j.contains("collision") && j["collision"].is_object()) {
        collisionHalfExtents = readVec3(j["collision"], "half_extents", collisionHalfExtents);
        collisionRadius = j["collision"].value("radius", collisionRadius);
    }
    wheels.clear();
    if (j.contains("wheels") && j["wheels"].is_array()) {
        for (auto& w : j["wheels"]) {
            if (!w.is_array() || w.size() < 3) continue;
            std::array<float,3> v = {0,0,0};
            for (int i=0;i<3;i++) if (w[i].is_number()) v[i]=w[i].get<float>();
            wheels.push_back(v);
        }
    }
    if (j.contains("physics") && j["physics"].is_object()) {
        for (auto it = j["physics"].begin(); it != j["physics"].end(); ++it) {
            if (it.value().is_number()) physics[it.key()] = it.value().get<float>();
        }
    }
    return true;
}

bool Kart::saveToFile(const std::string& path, std::string& error) const {
    nlohmann::ordered_json j;
    j["schema"] = 1;
    j["id"] = id;
    j["display_name"] = displayName;
    if (!description.empty()) j["description"] = description;
    j["visual_scale"] = visualScale;
    j["model"] = model;
    j["body_color"] = nlohmann::json::array({bodyColor[0], bodyColor[1], bodyColor[2]});
    j["accent_color"] = nlohmann::json::array({accentColor[0], accentColor[1], accentColor[2]});
    j["character_mount"] = nlohmann::json::array({characterMount[0], characterMount[1], characterMount[2]});
    nlohmann::ordered_json c;
    c["half_extents"] = nlohmann::json::array({collisionHalfExtents[0], collisionHalfExtents[1], collisionHalfExtents[2]});
    c["radius"] = collisionRadius;
    j["collision"] = c;
    nlohmann::json w = nlohmann::json::array();
    for (auto& v : wheels) w.push_back(nlohmann::json::array({v[0], v[1], v[2]}));
    j["wheels"] = w;
    nlohmann::ordered_json p = nlohmann::ordered_json::object();
    for (auto& kv : physics) p[kv.first] = kv.second;
    j["physics"] = p;
    std::ofstream f(path);
    if (!f) { error = "Cannot write kart file."; return false; }
    f << j.dump(2);
    return true;
}

} // namespace sdk
