#include "Resources/ModelLoader.h"

#include "Core/FileIO.h"
#include "Core/Log.h"
#include "Math/Math.h"
#include "Rendering/Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace ok {

namespace {

struct Vec3f { f32 x = 0, y = 0, z = 0; };
struct Vec2f { f32 u = 0, v = 0; };

int resolveIndex(int idx, size_t count)
{
    if (idx > 0) return idx - 1;
    if (idx < 0) return static_cast<int>(count) + idx;
    return -1;
}

Vec3f cross(const Vec3f& a, const Vec3f& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

void normalize(Vec3f& v)
{
    const f32 len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len > 1e-8f) { v.x /= len; v.y /= len; v.z /= len; }
}

} // namespace

bool loadOBJ(const std::string& path, MeshData& out, std::string& error)
{
    std::string text;
    if (!fileio::readText(path, text)) {
        error = "failed to read OBJ '" + path + "'";
        return false;
    }

    std::vector<Vec3f> positions;
    std::vector<Vec3f> normals;
    std::vector<Vec2f> uvs;

    struct FaceVertex {
        int p = -1;
        int t = -1;
        int n = -1;
    };

    std::vector<std::vector<FaceVertex>> faces;

    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        // Trim leading whitespace.
        size_t start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos) continue;
        line = line.substr(start);
        if (line.empty() || line[0] == '#') continue;

        std::istringstream ls(line);
        std::string token;
        ls >> token;
        if (token == "v") {
            Vec3f v;
            ls >> v.x >> v.y >> v.z;
            positions.push_back(v);
        } else if (token == "vn") {
            Vec3f v;
            ls >> v.x >> v.y >> v.z;
            normals.push_back(v);
        } else if (token == "vt") {
            Vec2f v;
            ls >> v.u >> v.v;
            uvs.push_back(v);
        } else if (token == "f") {
            std::vector<FaceVertex> face;
            std::string vert;
            while (ls >> vert) {
                FaceVertex fv;
                // Format: p/t/n or p//n or p/t or p
                size_t slash1 = vert.find('/');
                if (slash1 == std::string::npos) {
                    fv.p = std::stoi(vert);
                } else {
                    fv.p = std::stoi(vert.substr(0, slash1));
                    size_t slash2 = vert.find('/', slash1 + 1);
                    if (slash2 == std::string::npos) {
                        if (slash1 + 1 < vert.size()) fv.t = std::stoi(vert.substr(slash1 + 1));
                    } else {
                        if (slash2 > slash1 + 1) fv.t = std::stoi(vert.substr(slash1 + 1, slash2 - slash1 - 1));
                        if (slash2 + 1 < vert.size()) fv.n = std::stoi(vert.substr(slash2 + 1));
                    }
                }
                fv.p = resolveIndex(fv.p, positions.size());
                fv.t = (fv.t >= 0) ? resolveIndex(fv.t, uvs.size()) : -1;
                fv.n = (fv.n >= 0) ? resolveIndex(fv.n, normals.size()) : -1;
                face.push_back(fv);
            }
            if (face.size() >= 3) faces.push_back(face);
        }
    }

    if (positions.empty() || faces.empty()) {
        error = "OBJ '" + path + "' has no geometry";
        return false;
    }

    // Build vertex list with de-duplication by (p,t,n) not required; just expand.
    // First pass: triangulate and collect per-triangle vertex indices into arrays.
    struct Tri { int a, b, c; };
    std::vector<Tri> tris;
    // We'll store expanded face vertices as indices into positions/normals/uvs via parallel arrays.
    // Simpler: create a flat list of "expanded" vertices (one per corner) and triangle indices.
    std::vector<int> pIdx, tIdx, nIdx;
    auto addCorner = [&](const FaceVertex& fv) -> int {
        pIdx.push_back(fv.p);
        tIdx.push_back(fv.t);
        nIdx.push_back(fv.n);
        return static_cast<int>(pIdx.size() - 1);
    };

    for (const auto& face : faces) {
        // Fan triangulation.
        int first = addCorner(face[0]);
        for (size_t i = 1; i + 1 < face.size(); ++i) {
            int b = addCorner(face[i]);
            int c = addCorner(face[i + 1]);
            tris.push_back({first, b, c});
        }
    }

    const size_t cornerCount = pIdx.size();
    // Compute missing normals: if a corner has n < 0, compute face normal and assign.
    // First, ensure all corners have a valid normal index or compute.
    std::vector<Vec3f> cornerNormal(cornerCount);
    for (size_t i = 0; i < cornerCount; ++i) {
        if (nIdx[i] >= 0 && nIdx[i] < static_cast<int>(normals.size())) {
            cornerNormal[i] = normals[nIdx[i]];
            normalize(cornerNormal[i]);
        } else {
            cornerNormal[i] = {0, 0, 0};
        }
    }

    // For corners with zero normal, compute from triangles.
    for (const auto& tri : tris) {
        Vec3f a = positions[pIdx[tri.a]];
        Vec3f b = positions[pIdx[tri.b]];
        Vec3f c = positions[pIdx[tri.c]];
        Vec3f ab = {b.x - a.x, b.y - a.y, b.z - a.z};
        Vec3f ac = {c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3f n = cross(ab, ac);
        normalize(n);
        for (int ci : {tri.a, tri.b, tri.c}) {
            if (nIdx[ci] < 0) {
                // accumulate
                cornerNormal[ci].x += n.x;
                cornerNormal[ci].y += n.y;
                cornerNormal[ci].z += n.z;
            }
        }
    }
    for (size_t i = 0; i < cornerCount; ++i) {
        if (nIdx[i] < 0) normalize(cornerNormal[i]);
        if (cornerNormal[i].x == 0 && cornerNormal[i].y == 0 && cornerNormal[i].z == 0) {
            cornerNormal[i] = {0, 1, 0};
        }
    }

    // Build de-duplicated vertex buffer? We'll just create one vertex per corner (simple).
    // Map corner -> vertex index.
    out.vertices.clear();
    out.indices.clear();
    out.vertices.reserve(cornerCount);
    for (size_t i = 0; i < cornerCount; ++i) {
        Vertex v;
        v.pos = Vec3(positions[pIdx[i]].x, positions[pIdx[i]].y, positions[pIdx[i]].z);
        v.normal = Vec3(cornerNormal[i].x, cornerNormal[i].y, cornerNormal[i].z);
        v.color = Color(1, 1, 1, 1);
        if (tIdx[i] >= 0 && tIdx[i] < static_cast<int>(uvs.size())) {
            v.uv = Vec2(uvs[tIdx[i]].u, uvs[tIdx[i]].v);
        } else {
            v.uv = Vec2(0, 0);
        }
        v.uv2 = Vec2(0, 0);
        out.vertices.push_back(v);
    }
    for (const auto& tri : tris) {
        out.indices.push_back(static_cast<u32>(tri.a));
        out.indices.push_back(static_cast<u32>(tri.b));
        out.indices.push_back(static_cast<u32>(tri.c));
    }

    if (out.indices.empty()) {
        error = "OBJ '" + path + "' produced no triangles";
        return false;
    }
    return true;
}

} // namespace ok
