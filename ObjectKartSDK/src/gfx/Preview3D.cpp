#include "gfx/Preview3D.h"

#include "gfx/GL.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif

namespace sdk {
namespace {

constexpr float kPi = 3.14159265358979323846f;

float deg2rad(float degrees) { return degrees * (kPi / 180.0f); }

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }

float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b)
{
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 normalize(const Vec3& v)
{
    const float len = std::sqrt(dot(v, v));
    if (len < 1e-6f) return Vec3{0.0f, 0.0f, 0.0f};
    return Vec3{v.x / len, v.y / len, v.z / len};
}

// Column-major matrices, as OpenGL expects them.
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

Mat4 multiply(const Mat4& a, const Mat4& b)
{
    Mat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

Mat4 perspective(float fovY, float aspect, float nearZ, float farZ)
{
    Mat4 r;
    for (float& value : r.m) value = 0.0f;
    const float f = 1.0f / std::tan(fovY * 0.5f);
    r.m[0] = f / (aspect > 1e-6f ? aspect : 1.0f);
    r.m[5] = f;
    r.m[10] = (farZ + nearZ) / (nearZ - farZ);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
    return r;
}

Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up)
{
    const Vec3 f = normalize(target - eye);
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    Mat4 r;
    r.m[0] = s.x;  r.m[4] = s.y;  r.m[8] = s.z;   r.m[12] = -dot(s, eye);
    r.m[1] = u.x;  r.m[5] = u.y;  r.m[9] = u.z;   r.m[13] = -dot(u, eye);
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] = dot(f, eye);
    r.m[3] = 0.0f; r.m[7] = 0.0f; r.m[11] = 0.0f; r.m[15] = 1.0f;
    return r;
}

struct Vertex {
    float x, y, z;
    float u, v;
};

const char* kVertexShader = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main()
{
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* kFragmentShader = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uTex;
uniform int uUseTexture;
uniform int uChecker;
uniform vec4 uTint;
void main()
{
    if (uChecker == 1) {
        vec2 cell = floor(gl_FragCoord.xy / 14.0);
        float m = mod(cell.x + cell.y, 2.0);
        fragColor = vec4(mix(vec3(0.16), vec3(0.22), m), 1.0);
        return;
    }
    if (uUseTexture == 1) {
        vec4 c = texture(uTex, vUV);
        if (c.a < 0.004) discard;
        fragColor = c * uTint;
        return;
    }
    fragColor = uTint;
}
)GLSL";

unsigned int compileShader(unsigned int type, const char* source, std::string& error)
{
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint status = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == 0) {
        char log[1024] = {0};
        glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
        error = std::string("Shader compile failed: ") + log;
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

void addLine(std::vector<Vertex>& out, const Vec3& a, const Vec3& b, float u, float v)
{
    out.push_back(Vertex{a.x, a.y, a.z, u, v});
    out.push_back(Vertex{b.x, b.y, b.z, u, v});
}

void addQuad(std::vector<Vertex>& out, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d)
{
    const Vertex va{a.x, a.y, a.z, 0, 0};
    const Vertex vb{b.x, b.y, b.z, 0, 0};
    const Vertex vc{c.x, c.y, c.z, 0, 0};
    const Vertex vd{d.x, d.y, d.z, 0, 0};
    out.push_back(va);
    out.push_back(vb);
    out.push_back(vc);
    out.push_back(va);
    out.push_back(vc);
    out.push_back(vd);
}

// Adds the six faces of an axis-aligned box. `center` is the box centre.
void addBoxFaces(std::vector<Vertex>& out, const Vec3& center, float hx, float hy, float hz)
{
    const Vec3 p000{center.x - hx, center.y - hy, center.z - hz};
    const Vec3 p001{center.x - hx, center.y - hy, center.z + hz};
    const Vec3 p010{center.x - hx, center.y + hy, center.z - hz};
    const Vec3 p011{center.x - hx, center.y + hy, center.z + hz};
    const Vec3 p100{center.x + hx, center.y - hy, center.z - hz};
    const Vec3 p101{center.x + hx, center.y - hy, center.z + hz};
    const Vec3 p110{center.x + hx, center.y + hy, center.z - hz};
    const Vec3 p111{center.x + hx, center.y + hy, center.z + hz};
    addQuad(out, p000, p100, p110, p010); // bottom
    addQuad(out, p001, p011, p111, p101); // top
    addQuad(out, p010, p110, p111, p011); // front (+Z)
    addQuad(out, p000, p001, p101, p100); // back (-Z)
    addQuad(out, p000, p010, p011, p001); // left (-X)
    addQuad(out, p100, p101, p111, p110); // right (+X)
}

void addBoxEdges(std::vector<Vertex>& out, const Vec3& center, float hx, float hy, float hz)
{
    const Vec3 p000{center.x - hx, center.y - hy, center.z - hz};
    const Vec3 p001{center.x - hx, center.y - hy, center.z + hz};
    const Vec3 p010{center.x - hx, center.y + hy, center.z - hz};
    const Vec3 p011{center.x - hx, center.y + hy, center.z + hz};
    const Vec3 p100{center.x + hx, center.y - hy, center.z - hz};
    const Vec3 p101{center.x + hx, center.y - hy, center.z + hz};
    const Vec3 p110{center.x + hx, center.y + hy, center.z - hz};
    const Vec3 p111{center.x + hx, center.y + hy, center.z + hz};
    addLine(out, p000, p001, 0, 0);
    addLine(out, p001, p011, 0, 0);
    addLine(out, p011, p010, 0, 0);
    addLine(out, p010, p000, 0, 0);
    addLine(out, p100, p101, 0, 0);
    addLine(out, p101, p111, 0, 0);
    addLine(out, p111, p110, 0, 0);
    addLine(out, p110, p100, 0, 0);
    addLine(out, p000, p100, 0, 0);
    addLine(out, p001, p101, 0, 0);
    addLine(out, p010, p110, 0, 0);
    addLine(out, p011, p111, 0, 0);
}

// Adds a wheel as a short cylinder whose axle runs along X.
void addWheel(std::vector<Vertex>& out, const Vec3& center, float radius, float halfWidth,
              int segments)
{
    const Vec3 rightCenter{center.x + halfWidth, center.y, center.z};
    const Vec3 leftCenter{center.x - halfWidth, center.y, center.z};
    for (int i = 0; i < segments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(segments);
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) / static_cast<float>(segments);
        const Vec3 p0{center.x + halfWidth, center.y + std::cos(a0) * radius,
                      center.z + std::sin(a0) * radius};
        const Vec3 p1{center.x + halfWidth, center.y + std::cos(a1) * radius,
                      center.z + std::sin(a1) * radius};
        const Vec3 q0{center.x - halfWidth, center.y + std::cos(a0) * radius,
                      center.z + std::sin(a0) * radius};
        const Vec3 q1{center.x - halfWidth, center.y + std::cos(a1) * radius,
                      center.z + std::sin(a1) * radius};
        addQuad(out, p0, p1, q1, q0);
        out.push_back(Vertex{rightCenter.x, rightCenter.y, rightCenter.z, 0, 0});
        out.push_back(Vertex{p0.x, p0.y, p0.z, 0, 0});
        out.push_back(Vertex{p1.x, p1.y, p1.z, 0, 0});
        out.push_back(Vertex{leftCenter.x, leftCenter.y, leftCenter.z, 0, 0});
        out.push_back(Vertex{q1.x, q1.y, q1.z, 0, 0});
        out.push_back(Vertex{q0.x, q0.y, q0.z, 0, 0});
    }
}

std::vector<Vertex> loadObjModel(const std::string& path)
{
    std::vector<Vertex> out;
    std::ifstream file(path);
    if (!file) return out;
    std::vector<std::array<float,3>> positions;
    std::vector<std::array<float,2>> uvs;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;
        if (tag == "v") {
            float x=0,y=0,z=0; ss >> x >> y >> z;
            positions.push_back({x,y,z});
        } else if (tag == "vt") {
            float u=0,v=0; ss >> u >> v;
            uvs.push_back({u,v});
        } else if (tag == "f") {
            std::vector<std::string> verts;
            std::string tok;
            while (ss >> tok) verts.push_back(tok);
            if (verts.size() < 3) continue;
            // fan triangulation
            for (size_t i = 1; i + 1 < verts.size(); ++i) {
                const std::string* tri[3] = {&verts[0], &verts[i], &verts[i+1]};
                for (int t = 0; t < 3; ++t) {
                    std::string vtok = *tri[t];
                    // parse v/vt/vn
                    size_t s1 = vtok.find('/');
                    int vi = 0, vti = 0;
                    if (s1 == std::string::npos) {
                        vi = std::stoi(vtok);
                    } else {
                        vi = std::stoi(vtok.substr(0,s1));
                        size_t s2 = vtok.find('/', s1+1);
                        std::string vtstr = (s2 == std::string::npos) ? vtok.substr(s1+1) : vtok.substr(s1+1, s2-s1-1);
                        if (!vtstr.empty()) vti = std::stoi(vtstr);
                    }
                    if (vi < 0) vi = (int)positions.size() + vi;
                    else --vi;
                    float x=0,y=0,z=0;
                    if (vi >= 0 && (size_t)vi < positions.size()) { x=positions[vi][0]; y=positions[vi][1]; z=positions[vi][2]; }
                    float u=0,vv=0;
                    if (vti != 0) {
                        int idx = vti < 0 ? (int)uvs.size() + vti : vti - 1;
                        if (idx >= 0 && (size_t)idx < uvs.size()) { u=uvs[idx][0]; vv=uvs[idx][1]; }
                    }
                    out.push_back(Vertex{x,y,z,u,vv});
                }
            }
        }
    }
    return out;
}

} // namespace

bool Preview3D::init(std::string& error)
{
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, kVertexShader, error);
    if (vertex == 0) return false;
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, kFragmentShader, error);
    if (fragment == 0) {
        glDeleteShader(vertex);
        return false;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vertex);
    glAttachShader(program_, fragment);
    glLinkProgram(program_);
    GLint linked = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &linked);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    if (linked == 0) {
        char log[1024] = {0};
        glGetProgramInfoLog(program_, sizeof(log) - 1, nullptr, log);
        error = std::string("Shader link failed: ") + log;
        return false;
    }

    uniformMvp_ = glGetUniformLocation(program_, "uMVP");
    uniformTint_ = glGetUniformLocation(program_, "uTint");
    uniformUseTexture_ = glGetUniformLocation(program_, "uUseTexture");
    uniformSampler_ = glGetUniformLocation(program_, "uTex");
    uniformChecker_ = glGetUniformLocation(program_, "uChecker");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(sizeof(float) * 3));
    glBindVertexArray(0);

    // Soft radial gradient used as the optional contact shadow.
    const int shadowSize = 64;
    std::vector<unsigned char> shadow(static_cast<size_t>(shadowSize) * shadowSize * 4, 0);
    for (int y = 0; y < shadowSize; ++y) {
        for (int x = 0; x < shadowSize; ++x) {
            const float dx = (x + 0.5f) / shadowSize * 2.0f - 1.0f;
            const float dy = (y + 0.5f) / shadowSize * 2.0f - 1.0f;
            const float radius = std::sqrt(dx * dx + dy * dy);
            const float alpha = radius >= 1.0f ? 0.0f : std::pow(1.0f - radius, 1.7f) * 0.55f;
            const size_t index = (static_cast<size_t>(y) * shadowSize + x) * 4;
            shadow[index + 0] = 0;
            shadow[index + 1] = 0;
            shadow[index + 2] = 0;
            shadow[index + 3] = static_cast<unsigned char>(alpha * 255.0f);
        }
    }
    glGenTextures(1, &shadowTexture_);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, shadowSize, shadowSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, shadow.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    return true;
}

void Preview3D::releaseTargets()
{
    if (framebuffer_ != 0) glDeleteFramebuffers(1, &framebuffer_);
    if (colorTexture_ != 0) glDeleteTextures(1, &colorTexture_);
    if (depthBuffer_ != 0) glDeleteRenderbuffers(1, &depthBuffer_);
    framebuffer_ = 0;
    colorTexture_ = 0;
    depthBuffer_ = 0;
    width_ = 0;
    height_ = 0;
}

void Preview3D::shutdown()
{
    releaseTargets();
    if (modelVbo_ != 0) glDeleteBuffers(1, &modelVbo_);
    if (modelVao_ != 0) glDeleteVertexArrays(1, &modelVao_);
    if (vbo_ != 0) glDeleteBuffers(1, &vbo_);
    if (vao_ != 0) glDeleteVertexArrays(1, &vao_);
    if (program_ != 0) glDeleteProgram(program_);
    if (shadowTexture_ != 0) glDeleteTextures(1, &shadowTexture_);
    vbo_ = 0;
    vao_ = 0;
    program_ = 0;
    shadowTexture_ = 0;
}

void Preview3D::ensureTarget(int width, int height)
{
    if (width <= 0 || height <= 0) return;
    if (width == width_ && height == height_ && framebuffer_ != 0) return;
    releaseTargets();

    glGenTextures(1, &colorTexture_);
    glBindTexture(GL_TEXTURE_2D, colorTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenRenderbuffers(1, &depthBuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    width_ = width;
    height_ = height;
}

void Preview3D::ensureModel(const std::string& path)
{
    if (path == modelPathLoaded_) return;
    if (modelVbo_ != 0) { glDeleteBuffers(1, &modelVbo_); modelVbo_ = 0; }
    if (modelVao_ != 0) { glDeleteVertexArrays(1, &modelVao_); modelVao_ = 0; }
    modelVertexCount_ = 0;
    modelPathLoaded_ = path;
    if (path.empty()) return;
    std::vector<Vertex> verts = loadObjModel(path);
    if (verts.empty()) return;
    glGenVertexArrays(1, &modelVao_);
    glBindVertexArray(modelVao_);
    glGenBuffers(1, &modelVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, modelVbo_);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vertex), verts.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<void*>(sizeof(float) * 3));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    modelVertexCount_ = verts.size();
}

void Preview3D::render(int width, int height, const PreviewCamera& camera,
                       const BillboardDraw& billboard, bool showGrid, bool showShadow,
                       bool checkerBackground, bool showKartBox, const KartDraw* kart)
{
    if (program_ == 0) return;
    ensureTarget(width, height);
    if (framebuffer_ == 0) return;

    const float aspect = static_cast<float>(width) / static_cast<float>(height > 0 ? height : 1);
    const float elevation = std::max(-80.0f, std::min(80.0f, camera.elevationDegrees));
    const float azimuth = deg2rad(camera.azimuthDegrees);
    const float elevationRad = deg2rad(elevation);

    const Vec3 target{0.0f, billboard.height * 0.5f, 0.0f};
    const Vec3 offset{std::sin(azimuth) * std::cos(elevationRad),
                      std::sin(elevationRad),
                      std::cos(azimuth) * std::cos(elevationRad)};
    const Vec3 eye = target + offset * (camera.distance > 0.4f ? camera.distance : 0.4f);

    const Mat4 view = lookAt(eye, target, Vec3{0.0f, 1.0f, 0.0f});
    const Mat4 projection = perspective(deg2rad(42.0f), aspect, 0.05f, 100.0f);
    const Mat4 mvp = multiply(projection, view);

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.105f, 0.114f, 0.129f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glUseProgram(program_);
    glUniformMatrix4fv(uniformMvp_, 1, GL_FALSE, mvp.m);
    glUniform1i(uniformSampler_, 0);
    glUniform1i(uniformChecker_, 0);
    glUniform1i(uniformUseTexture_, 0);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);

    // Checkerboard backdrop as a full-screen triangle.
    if (checkerBackground) {
        const float full[6] = {-1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f};
        (void)full;
        glDisable(GL_DEPTH_TEST);
        const Mat4 identity;
        glUniformMatrix4fv(uniformMvp_, 1, GL_FALSE, identity.m);
        glUniform1i(uniformChecker_, 1);
        const Vertex tri[3] = {{-1.0f, -1.0f, 0.0f, 0, 0},
                               {3.0f, -1.0f, 0.0f, 0, 0},
                               {-1.0f, 3.0f, 0.0f, 0, 0}};
        glBufferData(GL_ARRAY_BUFFER, sizeof(tri), tri, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glUniform1i(uniformChecker_, 0);
        glUniformMatrix4fv(uniformMvp_, 1, GL_FALSE, mvp.m);
        glEnable(GL_DEPTH_TEST);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Camera basis: needed by the axes, the shadow and the billboard.
    const Vec3 forward = normalize(target - eye);
    Vec3 right = normalize(cross(forward, Vec3{0.0f, 1.0f, 0.0f}));
    if (dot(right, right) < 1e-6f) right = Vec3{1.0f, 0.0f, 0.0f};

    // ------------------------------------------------------------- ground grid
    if (showGrid) {
        std::vector<Vertex> lines;
        const float extent = 4.0f;
        const float step = 0.5f;
        for (float i = -extent; i <= extent + 0.001f; i += step) {
            addLine(lines, Vec3{i, 0.0f, -extent}, Vec3{i, 0.0f, extent}, 0, 0);
            addLine(lines, Vec3{-extent, 0.0f, i}, Vec3{extent, 0.0f, i}, 0, 0);
        }
        glUniform4f(uniformTint_, 0.28f, 0.31f, 0.36f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(Vertex), lines.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size()));

        // World axes: X red, Y green, Z blue. One upload, three draw ranges -
        // re-uploading from an offset previously read past the buffer and drew
        // stray lines across the viewport.
        const float axisLift = 0.0008f;
        // The vertical axis would otherwise lie exactly in the billboard plane
        // and z-fight through the sprite while orbiting.
        const Vec3 axisBack = forward * 0.006f;
        std::vector<Vertex> axes;
        addLine(axes, Vec3{0, axisLift, 0} - axisBack, Vec3{0.9f, axisLift, 0} - axisBack, 0, 0);
        addLine(axes, Vec3{0, 0, 0} - axisBack, Vec3{0, 0.9f, 0} - axisBack, 0, 0);
        addLine(axes, Vec3{0, axisLift, 0} - axisBack, Vec3{0, axisLift, 0.9f} - axisBack, 0, 0);
        glBufferData(GL_ARRAY_BUFFER, 6 * sizeof(Vertex), axes.data(), GL_STREAM_DRAW);
        glUniform4f(uniformTint_, 0.90f, 0.36f, 0.36f, 1.0f);
        glDrawArrays(GL_LINES, 0, 2);
        glUniform4f(uniformTint_, 0.42f, 0.85f, 0.45f, 1.0f);
        glDrawArrays(GL_LINES, 2, 2);
        glUniform4f(uniformTint_, 0.42f, 0.6f, 0.95f, 1.0f);
        glDrawArrays(GL_LINES, 4, 2);
    }

    // Pivot indicator at the world origin.
    {
        std::vector<Vertex> pivot;
        addLine(pivot, Vec3{-0.08f, 0.0018f, 0}, Vec3{0.08f, 0.0018f, 0}, 0, 0);
        addLine(pivot, Vec3{0, 0.0018f, -0.08f}, Vec3{0, 0.0018f, 0.08f}, 0, 0);
        glUniform4f(uniformTint_, 1.0f, 0.82f, 0.28f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, pivot.size() * sizeof(Vertex), pivot.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(pivot.size()));
    }

    // ------------------------------------------------------ editable kart proxy
    if (kart && kart->enabled) {
        ensureModel(kart->modelPath);
        const bool hasModel = (modelVao_ != 0 && modelVertexCount_ > 0);
        if (hasModel) {
            glUniform4f(uniformTint_, 1.0f, 1.0f, 1.0f, 1.0f);
            glBindVertexArray(modelVao_);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(modelVertexCount_));
            glBindVertexArray(vao_);
        }
        const float hx = kart->halfExtents[0] > 0.05f ? kart->halfExtents[0] : 0.05f;
        const float hy = kart->halfExtents[1] > 0.05f ? kart->halfExtents[1] : 0.05f;
        const float hz = kart->halfExtents[2] > 0.05f ? kart->halfExtents[2] : 0.05f;
        // The collision box is larger than the visual body. Draw a narrower
        // solid body so the wheels and the seat point stay readable.
        const float bodyHx = hx * 0.72f;
        const float bodyHy = hy * 0.95f;
        const float bodyHz = hz * 0.92f;
        const Vec3 bodyCenter{0.0f, bodyHy, 0.0f};

        if (!hasModel) {
        std::vector<Vertex> body;
        addBoxFaces(body, bodyCenter, bodyHx, bodyHy, bodyHz);
        glUniform4f(uniformTint_, 0.85f, 0.25f, 0.2f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, body.size() * sizeof(Vertex), body.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(body.size()));

        // Full collision box, so the editable extents are visible too.
        std::vector<Vertex> edges;
        addBoxEdges(edges, Vec3{0.0f, hy, 0.0f}, hx, hy, hz);
        glUniform4f(uniformTint_, 0.2f, 0.2f, 0.22f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, edges.size() * sizeof(Vertex), edges.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(edges.size()));

        std::vector<Vertex> wheelVertices;
        if (kart->wheels.empty()) {
            const std::array<std::array<float, 3>, 4> defaults = {{
                {-0.72f, 0.30f, 0.78f}, {0.72f, 0.30f, 0.78f},
                {-0.78f, 0.32f, -0.72f}, {0.78f, 0.32f, -0.72f}}};
            for (const auto& wheel : defaults) {
                addWheel(wheelVertices, Vec3{wheel[0], wheel[1], wheel[2]}, 0.28f, 0.13f, 14);
            }
        } else {
            for (const auto& wheel : kart->wheels) {
                addWheel(wheelVertices, Vec3{wheel[0], wheel[1], wheel[2]}, 0.28f, 0.13f, 14);
            }
        }
        glUniform4f(uniformTint_, 0.09f, 0.09f, 0.11f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, wheelVertices.size() * sizeof(Vertex), wheelVertices.data(),
                     GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(wheelVertices.size()));
        }

        // Seat point: a green cross on top of the kart where the character sits.
        const Vec3 mount{kart->characterMount[0], kart->characterMount[1], kart->characterMount[2]};
        std::vector<Vertex> seat;
        addLine(seat, mount + Vec3{-0.18f, 0.0f, 0.0f}, mount + Vec3{0.18f, 0.0f, 0.0f}, 0, 0);
        addLine(seat, mount + Vec3{0.0f, 0.0f, -0.18f}, mount + Vec3{0.0f, 0.0f, 0.18f}, 0, 0);
        addLine(seat, mount, mount + Vec3{0.0f, 0.28f, 0.0f}, 0, 0);
        glUniform4f(uniformTint_, 0.35f, 0.95f, 0.55f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, seat.size() * sizeof(Vertex), seat.data(), GL_STREAM_DRAW);
        // The mount sits inside the body volume, so draw it on top.
        glDisable(GL_DEPTH_TEST);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(seat.size()));
        glEnable(GL_DEPTH_TEST);

        if (!hasModel) {
        // Front arrow: the kart model faces +Z.
        std::vector<Vertex> arrow;
        addLine(arrow, Vec3{0.0f, 0.03f, hz}, Vec3{0.0f, 0.03f, hz + 0.5f}, 0, 0);
        addLine(arrow, Vec3{0.0f, 0.03f, hz + 0.5f}, Vec3{-0.14f, 0.03f, hz + 0.32f}, 0, 0);
        addLine(arrow, Vec3{0.0f, 0.03f, hz + 0.5f}, Vec3{0.14f, 0.03f, hz + 0.32f}, 0, 0);
        glUniform4f(uniformTint_, 0.95f, 0.82f, 0.35f, 1.0f);
        glBufferData(GL_ARRAY_BUFFER, arrow.size() * sizeof(Vertex), arrow.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(arrow.size()));
        }
    }

    // ------------------------------------------------------------- kart proxy
    // The engine's kart body is roughly 1.6 x 2.5 m and 1.0 m tall (KartDef's
    // collision box), so drawing it makes the character's exported height
    // readable at a glance.
    if (showKartBox) {
        const float halfX = 0.8f;
        const float halfZ = 1.25f;
        const float topY = 1.0f;
        auto corner = [&](float sx, float y, float sz) { return Vec3{sx * halfX, y, sz * halfZ}; };
        std::vector<Vertex> box;
        addLine(box, corner(-1, 0, -1), corner(1, 0, -1), 0, 0);
        addLine(box, corner(1, 0, -1), corner(1, 0, 1), 0, 0);
        addLine(box, corner(1, 0, 1), corner(-1, 0, 1), 0, 0);
        addLine(box, corner(-1, 0, 1), corner(-1, 0, -1), 0, 0);
        addLine(box, corner(-1, topY, -1), corner(1, topY, -1), 0, 0);
        addLine(box, corner(1, topY, -1), corner(1, topY, 1), 0, 0);
        addLine(box, corner(1, topY, 1), corner(-1, topY, 1), 0, 0);
        addLine(box, corner(-1, topY, 1), corner(-1, topY, -1), 0, 0);
        addLine(box, corner(-1, 0, -1), corner(-1, topY, -1), 0, 0);
        addLine(box, corner(1, 0, -1), corner(1, topY, -1), 0, 0);
        addLine(box, corner(1, 0, 1), corner(1, topY, 1), 0, 0);
        addLine(box, corner(-1, 0, 1), corner(-1, topY, 1), 0, 0);
        glUniform4f(uniformTint_, 0.95f, 0.72f, 0.30f, 0.9f);
        glBufferData(GL_ARRAY_BUFFER, box.size() * sizeof(Vertex), box.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(box.size()));
    }

    const float heightWorld = billboard.height > 0.05f ? billboard.height : 0.05f;
    const float widthWorld = heightWorld * (billboard.aspect > 0.01f ? billboard.aspect : 0.01f);
    const Vec3 up{0.0f, 1.0f, 0.0f};

    const float left = -billboard.pivotU * widthWorld;
    const float rightEdge = (1.0f - billboard.pivotU) * widthWorld;
    const float bottom = -(1.0f - billboard.pivotV) * heightWorld;
    const float top = billboard.pivotV * heightWorld;

    // --------------------------------------------------------------- shadow
    if (showShadow) {
        // The shadow needs two perpendicular ground directions; using the
        // billboard's right vector for both collapsed the quad into a line.
        const Vec3 center{billboard.position[0], 0.0012f, billboard.position[2]};
        const Vec3 halfRight = right * (widthWorld * 0.52f);
        const Vec3 halfForward = forward * (widthWorld * 0.34f);
        auto groundPoint = [&](float signRight, float signForward, float u, float v) {
            const Vec3 point = center + halfRight * signRight + halfForward * signForward;
            return Vertex{point.x, point.y, point.z, u, v};
        };
        const Vertex quad[6] = {
            groundPoint(-1.0f, -1.0f, 0.0f, 0.0f),
            groundPoint(1.0f, -1.0f, 1.0f, 0.0f),
            groundPoint(1.0f, 1.0f, 1.0f, 1.0f),
            groundPoint(-1.0f, -1.0f, 0.0f, 0.0f),
            groundPoint(1.0f, 1.0f, 1.0f, 1.0f),
            groundPoint(-1.0f, 1.0f, 0.0f, 1.0f),
        };
        glUniform1i(uniformUseTexture_, 1);
        glUniform4f(uniformTint_, 1.0f, 1.0f, 1.0f, 1.0f);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, shadowTexture_);
        glDepthMask(GL_FALSE);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDepthMask(GL_TRUE);
        glUniform1i(uniformUseTexture_, 0);
    }

    // ------------------------------------------------------------- billboard
    const Vec3 center{billboard.position[0], billboard.position[1], billboard.position[2]};
    if (billboard.overlay) glDisable(GL_DEPTH_TEST);
    auto corner = [&](float localX, float localY, float u, float v) {
        const Vec3 point = center + right * localX + up * localY;
        return Vertex{point.x, point.y, point.z, u, v};
    };
    const Vertex billboardQuad[6] = {
        corner(left, bottom, 0.0f, 1.0f),
        corner(rightEdge, bottom, 1.0f, 1.0f),
        corner(rightEdge, top, 1.0f, 0.0f),
        corner(left, bottom, 0.0f, 1.0f),
        corner(rightEdge, top, 1.0f, 0.0f),
        corner(left, top, 0.0f, 0.0f),
    };

    if (billboard.texture != 0) {
        glUniform1i(uniformUseTexture_, 1);
        glUniform4f(uniformTint_, 1.0f, 1.0f, 1.0f, 1.0f);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, billboard.texture);
        glBufferData(GL_ARRAY_BUFFER, sizeof(billboardQuad), billboardQuad, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glUniform1i(uniformUseTexture_, 0);
    } else {
        // Deliberately obvious placeholder: never substitute another direction.
        glUniform4f(uniformTint_, 0.95f, 0.55f, 0.25f, 0.14f);
        glDepthMask(GL_FALSE);
        glBufferData(GL_ARRAY_BUFFER, sizeof(billboardQuad), billboardQuad, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glDepthMask(GL_TRUE);

        std::vector<Vertex> outline;
        addLine(outline, Vec3{center + right * left + up * bottom}, Vec3{center + right * rightEdge + up * bottom}, 0, 0);
        addLine(outline, Vec3{center + right * rightEdge + up * bottom}, Vec3{center + right * rightEdge + up * top}, 0, 0);
        addLine(outline, Vec3{center + right * rightEdge + up * top}, Vec3{center + right * left + up * top}, 0, 0);
        addLine(outline, Vec3{center + right * left + up * top}, Vec3{center + right * left + up * bottom}, 0, 0);
        addLine(outline, Vec3{center + right * left + up * bottom}, Vec3{center + right * rightEdge + up * top}, 0, 0);
        addLine(outline, Vec3{center + right * rightEdge + up * bottom}, Vec3{center + right * left + up * top}, 0, 0);
        glUniform4f(uniformTint_, 0.95f, 0.55f, 0.25f, 0.9f);
        glBufferData(GL_ARRAY_BUFFER, outline.size() * sizeof(Vertex), outline.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(outline.size()));
    }
    if (billboard.overlay) glEnable(GL_DEPTH_TEST);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

} // namespace sdk
