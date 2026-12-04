#pragma once

#include "Gameplay/KartPhysics.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// Rubber laid down by sliding tyres: short flat quads just above the road
// surface, kept in a fixed ring so a long drift never allocates. The quads go
// through the renderer's dynamic batch, so a full trail costs one draw call.
class SkidMarks {
public:
    bool init(Renderer& renderer, std::string& error);
    void shutdown(Renderer& renderer);
    void clear();

    // Ages the segments; call once per rendered frame.
    void update(f32 dt);

    // Lays a strip between the tyre's previous and current position. `emit`
    // false breaks the trail (airborne, stopped kart or respawn).
    void trackWheel(int trackIndex, const Vec3& position, bool emit);

    void render(Renderer& renderer);

    int count() const { return count_; }

private:
    struct Segment {
        Vec3 a;
        Vec3 b;
        Vec3 c;
        Vec3 d;
        f32 life = 0.0f;
    };

    struct Trail {
        Vec3 last;
        bool has = false;
    };

    static constexpr int kMaxSegments = 900;
    static constexpr int kMaxTracks = 24;
    static constexpr f32 kSegmentLength = 0.26f;
    static constexpr f32 kHalfWidth = 0.155f;
    static constexpr f32 kLifetime = 7.0f;
    static constexpr f32 kFadeTime = 1.6f;

    void addSegment(const Vec3& from, const Vec3& to);

    Segment segments_[kMaxSegments];
    int count_ = 0;
    Trail trails_[kMaxTracks];
    TextureHandle markTexture_ = kInvalidTexture;
};

} // namespace ok
