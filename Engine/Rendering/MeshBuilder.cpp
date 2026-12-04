#include "Rendering/MeshBuilder.h"

#include <cmath>

namespace ok {

void MeshBuilder::addTriangle(const Vec3& a, const Vec3& b, const Vec3& c, const Color& color,
                              const Vec3& normal)
{
    Vertex va;
    va.pos = a;
    va.normal = normal;
    va.color = color;
    va.uv = Vec2(0, 0);
    va.uv2 = Vec2(0, 0);
    Vertex vb = va;
    vb.pos = b;
    Vertex vc = va;
    vc.pos = c;

    const u32 base = static_cast<u32>(data_.vertices.size());
    data_.vertices.push_back(va);
    data_.vertices.push_back(vb);
    data_.vertices.push_back(vc);
    data_.indices.push_back(base);
    data_.indices.push_back(base + 1);
    data_.indices.push_back(base + 2);
}

void MeshBuilder::addQuad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                          const Color& color, const Vec3& normal, const Vec2& uv0,
                          const Vec2& uv1, const Vec2& uv2, const Vec2& uv3)
{
    const u32 base = static_cast<u32>(data_.vertices.size());
    const Vec3 positions[4] = {a, b, c, d};
    const Vec2 uvs[4] = {uv0, uv1, uv2, uv3};
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.pos = positions[i];
        v.normal = normal;
        v.color = color;
        v.uv = uvs[i];
        v.uv2 = Vec2(0, 0);
        data_.vertices.push_back(v);
    }
    data_.indices.push_back(base + 0);
    data_.indices.push_back(base + 1);
    data_.indices.push_back(base + 2);
    data_.indices.push_back(base + 0);
    data_.indices.push_back(base + 2);
    data_.indices.push_back(base + 3);
}

void MeshBuilder::addBox(const Vec3& center, const Vec3& halfExtents, const Color& color,
                         const Mat4& transform)
{
    const Vec3 h = halfExtents;
    const Vec3 local[8] = {
        Vec3(center.x - h.x, center.y - h.y, center.z - h.z),
        Vec3(center.x + h.x, center.y - h.y, center.z - h.z),
        Vec3(center.x + h.x, center.y - h.y, center.z + h.z),
        Vec3(center.x - h.x, center.y - h.y, center.z + h.z),
        Vec3(center.x - h.x, center.y + h.y, center.z - h.z),
        Vec3(center.x + h.x, center.y + h.y, center.z - h.z),
        Vec3(center.x + h.x, center.y + h.y, center.z + h.z),
        Vec3(center.x - h.x, center.y + h.y, center.z + h.z),
    };
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) p[i] = transform.transformPoint(local[i]);
    const Vec3 n[6] = {
        transform.transformDirection(Vec3(0, 0, -1)),
        transform.transformDirection(Vec3(0, 0, 1)),
        transform.transformDirection(Vec3(-1, 0, 0)),
        transform.transformDirection(Vec3(1, 0, 0)),
        transform.transformDirection(Vec3(0, -1, 0)),
        transform.transformDirection(Vec3(0, 1, 0)),
    };
    // front/back
    addQuad(p[0], p[3], p[2], p[1], color, n[0]);
    addQuad(p[4], p[5], p[6], p[7], color, n[1]);
    // left/right
    addQuad(p[0], p[4], p[7], p[3], color, n[2]);
    addQuad(p[1], p[2], p[6], p[5], color, n[3]);
    // bottom/top
    addQuad(p[0], p[1], p[5], p[4], color, n[4]);
    addQuad(p[3], p[7], p[6], p[2], color, n[5]);
}

void MeshBuilder::addTaperedBox(const Vec3& center, f32 halfX, f32 halfY, f32 halfZ,
                                f32 topScaleX, f32 topScaleZ, const Color& color,
                                const Mat4& transform)
{
    const f32 bx = halfX;
    const f32 bz = halfZ;
    const f32 tx = halfX * topScaleX;
    const f32 tz = halfZ * topScaleZ;
    Vec3 local[8] = {
        Vec3(center.x - bx, center.y - halfY, center.z - bz),
        Vec3(center.x + bx, center.y - halfY, center.z - bz),
        Vec3(center.x + bx, center.y - halfY, center.z + bz),
        Vec3(center.x - bx, center.y - halfY, center.z + bz),
        Vec3(center.x - tx, center.y + halfY, center.z - tz),
        Vec3(center.x + tx, center.y + halfY, center.z - tz),
        Vec3(center.x + tx, center.y + halfY, center.z + tz),
        Vec3(center.x - tx, center.y + halfY, center.z + tz),
    };
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) p[i] = transform.transformPoint(local[i]);

    const Vec3 sideLeft = normalize(cross(p[3] - p[0], p[7] - p[3]));
    const Vec3 sideRight = normalize(cross(p[1] - p[2], p[6] - p[1]));
    const Vec3 front = normalize(cross(p[3] - p[0], p[4] - p[0]));
    const Vec3 back = normalize(cross(p[1] - p[2], p[5] - p[1]));

    addQuad(p[0], p[3], p[2], p[1], color, front);
    addQuad(p[4], p[5], p[6], p[7], color, back);
    addQuad(p[0], p[4], p[7], p[3], color, sideLeft);
    addQuad(p[1], p[2], p[6], p[5], color, sideRight);
    addQuad(p[0], p[1], p[5], p[4], color, Vec3(0, -1, 0));
    addQuad(p[3], p[7], p[6], p[2], color, Vec3(0, 1, 0));
}

void MeshBuilder::addCylinderX(const Vec3& center, f32 radius, f32 halfWidth, int segments,
                               const Color& color, const Mat4& transform)
{
    if (segments < 3) segments = 3;
    const int start = static_cast<int>(data_.vertices.size());
    for (int i = 0; i <= segments; ++i) {
        const f32 t = (static_cast<f32>(i) / static_cast<f32>(segments)) * TAU;
        const f32 y = std::cos(t) * radius;
        const f32 z = std::sin(t) * radius;
        for (int side = 0; side < 2; ++side) {
            const f32 x = side == 0 ? -halfWidth : halfWidth;
            Vertex v;
            v.pos = transform.transformPoint(Vec3(center.x + x, center.y + y, center.z + z));
            v.normal = transform.transformDirection(Vec3(0, std::cos(t), std::sin(t)));
            v.color = color;
            v.uv = Vec2(static_cast<f32>(i) / static_cast<f32>(segments), static_cast<f32>(side));
            v.uv2 = Vec2(0, 0);
            data_.vertices.push_back(v);
        }
    }
    for (int i = 0; i < segments; ++i) {
        const int a = start + i * 2;
        const int b = a + 1;
        const int c = a + 2;
        const int d = a + 3;
        data_.indices.push_back(static_cast<u32>(a));
        data_.indices.push_back(static_cast<u32>(b));
        data_.indices.push_back(static_cast<u32>(d));
        data_.indices.push_back(static_cast<u32>(a));
        data_.indices.push_back(static_cast<u32>(d));
        data_.indices.push_back(static_cast<u32>(c));
    }
    // Flat caps (low-poly wheels still need to look closed).
    for (int side = 0; side < 2; ++side) {
        const f32 x = side == 0 ? -halfWidth : halfWidth;
        const Vec3 capCenter = transform.transformPoint(Vec3(center.x + x, center.y, center.z));
        const Vec3 capNormal = transform.transformDirection(Vec3(side == 0 ? -1.0f : 1.0f, 0, 0));
        for (int i = 0; i < segments; ++i) {
            const f32 t0 = (static_cast<f32>(i) / static_cast<f32>(segments)) * TAU;
            const f32 t1 = (static_cast<f32>(i + 1) / static_cast<f32>(segments)) * TAU;
            const Vec3 p0 = transform.transformPoint(
                Vec3(center.x + x, center.y + std::cos(t0) * radius, center.z + std::sin(t0) * radius));
            const Vec3 p1 = transform.transformPoint(
                Vec3(center.x + x, center.y + std::cos(t1) * radius, center.z + std::sin(t1) * radius));
            if (side == 0)
                addTriangle(capCenter, p1, p0, color, capNormal);
            else
                addTriangle(capCenter, p0, p1, color, capNormal);
        }
    }
}

void MeshBuilder::addCylinderY(const Vec3& center, f32 radius, f32 halfHeight, int segments,
                               const Color& color, const Mat4& transform)
{
    if (segments < 3) segments = 3;
    const int start = static_cast<int>(data_.vertices.size());
    for (int i = 0; i <= segments; ++i) {
        const f32 t = (static_cast<f32>(i) / static_cast<f32>(segments)) * TAU;
        const f32 x = std::cos(t) * radius;
        const f32 z = std::sin(t) * radius;
        for (int side = 0; side < 2; ++side) {
            const f32 y = side == 0 ? -halfHeight : halfHeight;
            Vertex v;
            v.pos = transform.transformPoint(Vec3(center.x + x, center.y + y, center.z + z));
            v.normal = transform.transformDirection(Vec3(std::cos(t), 0, std::sin(t)));
            v.color = color;
            v.uv = Vec2(static_cast<f32>(i) / static_cast<f32>(segments), static_cast<f32>(side));
            v.uv2 = Vec2(0, 0);
            data_.vertices.push_back(v);
        }
    }
    for (int i = 0; i < segments; ++i) {
        const int a = start + i * 2;
        data_.indices.push_back(static_cast<u32>(a));
        data_.indices.push_back(static_cast<u32>(a + 1));
        data_.indices.push_back(static_cast<u32>(a + 3));
        data_.indices.push_back(static_cast<u32>(a));
        data_.indices.push_back(static_cast<u32>(a + 3));
        data_.indices.push_back(static_cast<u32>(a + 2));
    }
}

void MeshBuilder::addConeY(const Vec3& baseCenter, f32 radius, f32 height, int segments,
                           const Color& color, const Mat4& transform)
{
    if (segments < 3) segments = 3;
    const Vec3 apex = baseCenter + Vec3(0, height, 0);
    for (int i = 0; i < segments; ++i) {
        const f32 t0 = (static_cast<f32>(i) / static_cast<f32>(segments)) * TAU;
        const f32 t1 = (static_cast<f32>(i + 1) / static_cast<f32>(segments)) * TAU;
        const Vec3 p0 = baseCenter + Vec3(std::cos(t0) * radius, 0, std::sin(t0) * radius);
        const Vec3 p1 = baseCenter + Vec3(std::cos(t1) * radius, 0, std::sin(t1) * radius);
        const Vec3 mid = (p0 + p1) * 0.5f;
        const Vec3 normal = normalize(Vec3(mid.x - baseCenter.x, radius * 0.6f, mid.z - baseCenter.z));
        addTriangle(transform.transformPoint(p0), transform.transformPoint(apex),
                    transform.transformPoint(p1), color,
                    transform.transformDirection(normal));
    }
}

void MeshBuilder::append(const MeshData& other, const Mat4& transform, const Color& tint)
{
    const u32 base = static_cast<u32>(data_.vertices.size());
    data_.vertices.reserve(data_.vertices.size() + other.vertices.size());
    for (const Vertex& src : other.vertices) {
        Vertex v = src;
        v.pos = transform.transformPoint(src.pos);
        v.normal = normalize(transform.transformDirection(src.normal));
        v.color = Color(src.color.r * tint.r, src.color.g * tint.g, src.color.b * tint.b,
                        src.color.a * tint.a);
        data_.vertices.push_back(v);
    }
    data_.indices.reserve(data_.indices.size() + other.indices.size());
    for (u32 index : other.indices) data_.indices.push_back(base + index);
}

} // namespace ok
