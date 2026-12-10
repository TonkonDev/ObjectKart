#pragma once

#include <array>
#include <map>
#include <string>
#include <vector>

namespace sdk {

struct Kart {
    std::string id;
    std::string displayName;
    std::string description;
    float visualScale = 1.0f;
    std::string model;
    std::array<float, 3> bodyColor = {0.85f, 0.25f, 0.2f};
    std::array<float, 3> accentColor = {0.2f, 0.2f, 0.22f};
    std::array<float, 3> characterMount = {0.0f, 0.52f, 0.05f};
    std::array<float, 3> collisionHalfExtents = {0.8f, 0.5f, 1.25f};
    float collisionRadius = 1.1f;
    std::vector<std::array<float, 3>> wheels;
    std::map<std::string, float> physics;

    bool loadFromFile(const std::string& path, std::string& error);
    bool saveToFile(const std::string& path, std::string& error) const;
};

} // namespace sdk
