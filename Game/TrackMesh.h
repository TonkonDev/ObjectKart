#pragma once

#include "Gameplay/Track.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

struct TrackVisual {
    MeshHandle mesh = kInvalidMesh;
    int vertexCount = 0;
    int triangleCount = 0;
};

// Builds the road, curbs, barriers, start line, gantry and scenery as one
// vertex-colored mesh. Replaced later by a Blender-exported mesh.
bool buildTrackVisual(Renderer& renderer, const Track& track, TrackVisual& out,
                      std::string& error);

} // namespace ok
