#pragma once

#include "Rendering/MeshBuilder.h"

#include <string>

namespace ok {

// Loads a Wavefront OBJ file into MeshData. Positions, normals and UVs are
// read; polygons are triangulated; missing normals are computed from face
// geometry. Returns false and sets error on failure.
bool loadOBJ(const std::string& path, MeshData& out, std::string& error);

} // namespace ok
