#pragma once

#include "Math/Math.h"
#include "Rendering/Renderer.h"

#include <vector>

namespace ok {

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
};

// Accumulates procedural geometry (karts, track, scenery) into one buffer so
// each logical object becomes a single draw call.
class MeshBuilder {
public:
    void clear() { data_.vertices.clear(); data_.indices.clear(); }

    void addTriangle(const Vec3& a, const Vec3& b, const Vec3& c, const Color& color,
                     const Vec3& normal);
    void addQuad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                 const Color& color, const Vec3& normal, const Vec2& uv0 = Vec2(0, 0),
                 const Vec2& uv1 = Vec2(1, 0), const Vec2& uv2 = Vec2(1, 1),
                 const Vec2& uv3 = Vec2(0, 1));

    // Axis-aligned box in local space, optionally transformed.
    void addBox(const Vec3& center, const Vec3& halfExtents, const Color& color,
                const Mat4& transform = Mat4::identity());

    // Box with independent top/bottom scales (used for tapered kart bodies).
    void addTaperedBox(const Vec3& center, f32 halfX, f32 halfY, f32 halfZ,
                       f32 topScaleX, f32 topScaleZ, const Color& color,
                       const Mat4& transform = Mat4::identity());

    // Cylinder whose axis is local X (wheels), or Y/Z when requested.
    void addCylinderX(const Vec3& center, f32 radius, f32 halfWidth, int segments,
                      const Color& color, const Mat4& transform = Mat4::identity());
    void addCylinderY(const Vec3& center, f32 radius, f32 halfHeight, int segments,
                      const Color& color, const Mat4& transform = Mat4::identity());

    void addConeY(const Vec3& baseCenter, f32 radius, f32 height, int segments,
                  const Color& color, const Mat4& transform = Mat4::identity());

    void append(const MeshData& other, const Mat4& transform, const Color& tint);

    const MeshData& data() const { return data_; }
    bool empty() const { return data_.indices.empty(); }
    size_t vertexCount() const { return data_.vertices.size(); }

private:
    MeshData data_;
};

} // namespace ok
