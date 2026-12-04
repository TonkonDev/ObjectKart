#include "Gameplay/Effects.h"

#include <cmath>
#include <vector>

namespace ok {

bool ParticleSystem::init(Renderer& renderer, std::string& error)
{
    // Soft round sprite generated once; no asset dependency.
    constexpr int kSize = 32;
    std::vector<u8> pixels(static_cast<size_t>(kSize * kSize * 4));
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const f32 dx = (static_cast<f32>(x) + 0.5f) / (kSize * 0.5f) - 1.0f;
            const f32 dy = (static_cast<f32>(y) + 0.5f) / (kSize * 0.5f) - 1.0f;
            const f32 r2 = dx * dx + dy * dy;
            f32 alpha = clampf(1.0f - r2, 0.0f, 1.0f);
            alpha *= alpha;
            const size_t index = static_cast<size_t>((y * kSize + x) * 4);
            pixels[index + 0] = 255;
            pixels[index + 1] = 255;
            pixels[index + 2] = 255;
            pixels[index + 3] = static_cast<u8>(alpha * 255.0f);
        }
    }
    texture_ = renderer.createTexture(pixels.data(), kSize, kSize);
    if (texture_ == kInvalidTexture) {
        error = "failed to upload particle texture";
        return false;
    }
    return true;
}

void ParticleSystem::shutdown(Renderer& renderer)
{
    if (texture_ != kInvalidTexture) {
        renderer.destroyTexture(texture_);
        texture_ = kInvalidTexture;
    }
    count_ = 0;
}

void ParticleSystem::clear()
{
    count_ = 0;
}

void ParticleSystem::emit(const Particle& particle)
{
    if (count_ >= kMaxParticles) return;
    Particle& slot = particles_[count_++];
    slot = particle;
    if (slot.maxLife <= 0.0f) slot.maxLife = 0.01f;
}

void ParticleSystem::update(f32 dt)
{
    if (dt <= 0.0f) return;
    for (int i = 0; i < count_;) {
        Particle& particle = particles_[i];
        particle.life -= dt;
        if (particle.life <= 0.0f) {
            // Swap-remove keeps the pool compact without allocating.
            particles_[i] = particles_[count_ - 1];
            --count_;
            continue;
        }
        particle.velocity.y -= particle.gravity * dt;
        particle.velocity *= std::pow(maxf(0.0f, particle.drag), dt);
        particle.position += particle.velocity * dt;
        particle.size += particle.growth * dt;
        particle.rotation += particle.spin * dt;
        if (particle.position.y < 0.0f) {
            particle.position.y = 0.0f;
            particle.velocity.y = 0.0f;
        }
        ++i;
    }
}

void ParticleSystem::render(Renderer& renderer) const
{
    if (texture_ == kInvalidTexture) return;
    const Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    const Vec2 pivot(0.5f, 0.5f);

    // Opaque smoke first, then additive flames/sparks, so additive passes do
    // not get hidden by smoke drawn later.
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < count_; ++i) {
            const Particle& particle = particles_[i];
            if (particle.additive != (pass == 1)) continue;
            const f32 t = clampf(particle.life / particle.maxLife, 0.0f, 1.0f);
            Color tint = particle.color;
            tint.a *= t;
            if (tint.a <= 0.002f || particle.size <= 0.0f) continue;
            renderer.drawBillboard(texture_, particle.position, particle.size, particle.size,
                                   pivot, uv, tint, particle.rotation, particle.additive);
        }
    }
}

} // namespace ok
