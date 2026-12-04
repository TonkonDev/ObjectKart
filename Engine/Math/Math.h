#pragma once

#include "Core/Types.h"

#include <cmath>

namespace ok {

constexpr f32 PI = 3.14159265358979323846f;
constexpr f32 TAU = 6.28318530717958647692f;

inline f32 clampf(f32 v, f32 lo, f32 hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline f32 lerpf(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
inline f32 minf(f32 a, f32 b) { return a < b ? a : b; }
inline f32 maxf(f32 a, f32 b) { return a > b ? a : b; }
inline f32 signf(f32 v) { return v < 0.0f ? -1.0f : 1.0f; }
inline bool nearZero(f32 v, f32 eps = 1e-6f) { return std::fabs(v) <= eps; }

// Wraps an angle to (-PI, PI].
inline f32 wrapPi(f32 a)
{
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a + PI, TAU);
    if (a < 0.0f) a += TAU;
    a -= PI;
    if (a <= -PI + 1e-6f) a = PI;
    return a;
}

inline f32 lerpAngle(f32 a, f32 b, f32 t) { return a + wrapPi(b - a) * t; }

inline f32 deg2rad(f32 d) { return d * (PI / 180.0f); }
inline f32 rad2deg(f32 r) { return r * (180.0f / PI); }

struct Vec2 {
    f32 x = 0.0f;
    f32 y = 0.0f;

    Vec2() = default;
    Vec2(f32 x_, f32 y_) : x(x_), y(y_) {}
};

inline Vec2 operator+(const Vec2& a, const Vec2& b) { return Vec2(a.x + b.x, a.y + b.y); }
inline Vec2 operator-(const Vec2& a, const Vec2& b) { return Vec2(a.x - b.x, a.y - b.y); }
inline Vec2 operator*(const Vec2& a, f32 s) { return Vec2(a.x * s, a.y * s); }

struct Vec3 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    Vec3() = default;
    Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}
    explicit Vec3(f32 v) : x(v), y(v), z(v) {}
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3(a.x + b.x, a.y + b.y, a.z + b.z); }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3(a.x - b.x, a.y - b.y, a.z - b.z); }
inline Vec3 operator-(const Vec3& a) { return Vec3(-a.x, -a.y, -a.z); }
inline Vec3 operator*(const Vec3& a, f32 s) { return Vec3(a.x * s, a.y * s, a.z * s); }
inline Vec3 operator*(f32 s, const Vec3& a) { return Vec3(a.x * s, a.y * s, a.z * s); }
inline Vec3& operator+=(Vec3& a, const Vec3& b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
inline Vec3& operator-=(Vec3& a, const Vec3& b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
inline Vec3& operator*=(Vec3& a, f32 s) { a.x *= s; a.y *= s; a.z *= s; return a; }

inline f32 dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b)
{
    return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
inline f32 lengthSq(const Vec3& a) { return dot(a, a); }
inline f32 length(const Vec3& a) { return std::sqrt(lengthSq(a)); }
inline Vec3 normalize(const Vec3& a)
{
    const f32 len = length(a);
    return len > 1e-6f ? a * (1.0f / len) : Vec3(0.0f, 0.0f, 0.0f);
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, f32 t) { return a + (b - a) * t; }

struct Vec4 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 0.0f;

    Vec4() = default;
    Vec4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
};

struct Color {
    f32 r = 1.0f;
    f32 g = 1.0f;
    f32 b = 1.0f;
    f32 a = 1.0f;

    Color() = default;
    Color(f32 r_, f32 g_, f32 b_, f32 a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
};

inline Color lerpColor(const Color& a, const Color& b, f32 t)
{
    return Color(lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t), lerpf(a.a, b.a, t));
}

// Row-vector matrix convention: v' = v * M, translation lives in m[12..14].
// This is what Citro3D's Mtx_* helpers use; OpenGL receives a transposed upload.
struct Mat4 {
    f32 m[16] = {1, 0, 0, 0,
                 0, 1, 0, 0,
                 0, 0, 1, 0,
                 0, 0, 0, 1};

    static Mat4 identity() { return Mat4(); }

    static Mat4 translation(const Vec3& t)
    {
        Mat4 r;
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static Mat4 rotationY(f32 yaw)
    {
        const f32 c = std::cos(yaw);
        const f32 s = std::sin(yaw);
        Mat4 r;
        r.m[0] = c;
        r.m[2] = -s;
        r.m[8] = s;
        r.m[10] = c;
        return r;
    }

    static Mat4 rotationX(f32 angle)
    {
        const f32 c = std::cos(angle);
        const f32 s = std::sin(angle);
        Mat4 r;
        r.m[5] = c;
        r.m[6] = s;
        r.m[9] = -s;
        r.m[10] = c;
        return r;
    }

    static Mat4 rotationZ(f32 angle)
    {
        const f32 c = std::cos(angle);
        const f32 s = std::sin(angle);
        Mat4 r;
        r.m[0] = c;
        r.m[1] = s;
        r.m[4] = -s;
        r.m[5] = c;
        return r;
    }

    // Scales the axes of a local frame. Uniform usage is expected.
    static Mat4 scale(const Vec3& s)
    {
        Mat4 r;
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        return r;
    }

    Mat4 operator*(const Mat4& b) const
    {
        Mat4 r;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                f32 sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += m[row * 4 + k] * b.m[k * 4 + col];
                r.m[row * 4 + col] = sum;
            }
        }
        return r;
    }

    Vec3 transformPoint(const Vec3& p) const
    {
        const f32 x = p.x * m[0] + p.y * m[4] + p.z * m[8] + m[12];
        const f32 y = p.x * m[1] + p.y * m[5] + p.z * m[9] + m[13];
        const f32 z = p.x * m[2] + p.y * m[6] + p.z * m[10] + m[14];
        const f32 w = p.x * m[3] + p.y * m[7] + p.z * m[11] + m[15];
        if (std::fabs(w) > 1e-6f) return Vec3(x / w, y / w, z / w);
        return Vec3(x, y, z);
    }

    Vec3 transformDirection(const Vec3& d) const
    {
        return Vec3(d.x * m[0] + d.y * m[4] + d.z * m[8],
                    d.x * m[1] + d.y * m[5] + d.z * m[9],
                    d.x * m[2] + d.y * m[6] + d.z * m[10]);
    }
};

inline Mat4 perspective(f32 fovYRadians, f32 aspect, f32 nearZ, f32 farZ)
{
    const f32 f = 1.0f / std::tan(fovYRadians * 0.5f);
    Mat4 r;
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
    r.m[0] = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5] = f;
    r.m[10] = (farZ + nearZ) / (nearZ - farZ);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
    return r;
}

inline Mat4 ortho(f32 left, f32 right, f32 bottom, f32 top, f32 nearZ, f32 farZ)
{
    Mat4 r;
    r.m[0] = 2.0f / (right - left);
    r.m[5] = 2.0f / (top - bottom);
    r.m[10] = -2.0f / (farZ - nearZ);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[14] = -(farZ + nearZ) / (farZ - nearZ);
    r.m[15] = 1.0f;
    return r;
}

inline Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
{
    const Vec3 f = normalize(target - eye);
    Vec3 right = normalize(cross(f, up));
    if (lengthSq(right) < 1e-6f) right = Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 u = cross(right, f);

    // Row-vector view matrix: p' = p * M, so the three basis vectors are the
    // columns of M (translation lives in the fourth row).
    Mat4 r;
    r.m[0] = right.x;
    r.m[1] = u.x;
    r.m[2] = -f.x;
    r.m[3] = 0.0f;
    r.m[4] = right.y;
    r.m[5] = u.y;
    r.m[6] = -f.y;
    r.m[7] = 0.0f;
    r.m[8] = right.z;
    r.m[9] = u.z;
    r.m[10] = -f.z;
    r.m[11] = 0.0f;
    r.m[12] = -dot(right, eye);
    r.m[13] = -dot(u, eye);
    r.m[14] = dot(f, eye);
    r.m[15] = 1.0f;
    return r;
}

} // namespace ok
