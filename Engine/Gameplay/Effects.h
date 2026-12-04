#pragma once

#include "Math/Math.h"
#include "Rendering/Renderer.h"

#include <string>

namespace ok {

// One camera-facing soft particle. Deliberately a plain struct so the whole
// pool can live in a fixed array: no per-frame allocation on PC or 3DS.
struct Particle {
    Vec3 position;
    Vec3 velocity;
    f32 life = 0.0f;
    f32 maxLife = 1.0f;
    f32 size = 0.4f;
    f32 growth = 0.0f;
    f32 gravity = 0.0f;
    f32 drag = 1.0f;       // velocity multiplier per second
    f32 rotation = 0.0f;
    f32 spin = 0.0f;
    Color color;
    bool additive = false;
};

// Fixed-capacity particle pool used for drift smoke, boost flames, dust and
// collision sparks. Rendering is one billboard per particle.
class ParticleSystem {
public:
    bool init(Renderer& renderer, std::string& error);
    void shutdown(Renderer& renderer);

    void clear();
    void emit(const Particle& particle);
    void update(f32 dt);
    void render(Renderer& renderer) const;

    int count() const { return count_; }
    static constexpr int capacity() { return kMaxParticles; }

private:
    static constexpr int kMaxParticles = 160;
    Particle particles_[kMaxParticles];
    int count_ = 0;
    TextureHandle texture_ = kInvalidTexture;
};

} // namespace ok
