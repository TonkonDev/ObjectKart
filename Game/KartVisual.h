#pragma once

#include "Content/ContentTypes.h"
#include "Gameplay/KartPhysics.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// Renders a kart built at runtime from the kart definition. Swapping in a
// Blender model later only changes this class, not physics or gameplay.
class KartVisual {
public:
    bool init(Renderer& renderer, const KartDef& def, const Color& racerColor, std::string& error);
    void shutdown(Renderer& renderer);

    void render(Renderer& renderer, const KartBody& body) const;

    const KartDef& def() const { return *def_; }

private:
    const KartDef* def_ = nullptr;
    MeshHandle chassis_ = kInvalidMesh;
    MeshHandle wheel_ = kInvalidMesh;
    Color racerColor_;
};

} // namespace ok
