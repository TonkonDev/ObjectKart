#include "GLRenderer.h"

#include "GLApi.h"

#include "Core/Log.h"

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace ok {

GLApi glapi;

namespace {

#ifdef __EMSCRIPTEN__
// Browsers only accept GLSL ES 3.00, so the web build carries ES variants of
// the same programs (precision qualifiers, `in`/`out` varyings, ES entry points)
// instead of the desktop GLSL 3.30 sources.
const char* kMeshVertexShader = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec2 aUV2;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
out vec4 vColor;
out vec2 vUV;
out vec2 vUV2;
void main()
{
    vec4 world = uModel * vec4(aPos, 1.0);
    vNormal = mat3(uModel) * aNormal;
    vColor = aColor;
    vUV = aUV;
    vUV2 = aUV2;
    gl_Position = uViewProj * world;
}
)";

const char* kMeshFragmentShader = R"(#version 300 es
precision highp float;
in vec3 vNormal;
in vec4 vColor;
in vec2 vUV;
in vec2 vUV2;
uniform sampler2D uTexture;
uniform sampler2D uLightmap;
uniform int uUseTexture;
uniform int uUseLightmap;
uniform int uUnlit;
uniform vec4 uTint;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
out vec4 FragColor;
void main()
{
    vec4 color = vColor * uTint;
    if (uUseTexture == 1) {
        color *= texture(uTexture, vUV);
    }
    vec3 light = uAmbient;
    if (uUnlit == 0) {
        float ndl = max(dot(normalize(vNormal), uSunDir), 0.0);
        light += uSunColor * ndl;
    }
    color.rgb *= light;
    if (uUseLightmap == 1) {
        color.rgb *= texture(uLightmap, vUV2).rgb * 1.8;
    }
    if (color.a < 0.01) discard;
    FragColor = color;
}
)";

const char* kQuadVertexShader = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform mat4 uMVP;
out vec2 vUV;
out vec4 vColor;
void main()
{
    vUV = aUV;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kQuadFragmentShader = R"(#version 300 es
precision highp float;
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTexture;
uniform int uUseTexture;
out vec4 FragColor;
void main()
{
    vec4 color = vColor;
    if (uUseTexture == 1) {
        color *= texture(uTexture, vUV);
    }
    if (color.a < 0.01) discard;
    FragColor = color;
}
)";
#else // !__EMSCRIPTEN__
const char* kMeshVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec2 aUV2;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
out vec4 vColor;
out vec2 vUV;
out vec2 vUV2;
void main()
{
    vec4 world = uModel * vec4(aPos, 1.0);
    vNormal = mat3(uModel) * aNormal;
    vColor = aColor;
    vUV = aUV;
    vUV2 = aUV2;
    gl_Position = uViewProj * world;
}
)";

const char* kMeshFragmentShader = R"(#version 330 core
in vec3 vNormal;
in vec4 vColor;
in vec2 vUV;
in vec2 vUV2;
uniform sampler2D uTexture;
uniform sampler2D uLightmap;
uniform int uUseTexture;
uniform int uUseLightmap;
uniform int uUnlit;
uniform vec4 uTint;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
out vec4 FragColor;
void main()
{
    vec4 color = vColor * uTint;
    if (uUseTexture == 1) {
        color *= texture(uTexture, vUV);
    }
    vec3 light = uAmbient;
    if (uUnlit == 0) {
        float ndl = max(dot(normalize(vNormal), uSunDir), 0.0);
        light += uSunColor * ndl;
    }
    color.rgb *= light;
    if (uUseLightmap == 1) {
        color.rgb *= texture(uLightmap, vUV2).rgb * 1.8;
    }
    if (color.a < 0.01) discard;
    FragColor = color;
}
)";

const char* kQuadVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform mat4 uMVP;
out vec2 vUV;
out vec4 vColor;
void main()
{
    vUV = aUV;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* kQuadFragmentShader = R"(#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTexture;
uniform int uUseTexture;
out vec4 FragColor;
void main()
{
    vec4 color = vColor;
    if (uUseTexture == 1) {
        color *= texture(uTexture, vUV);
    }
    if (color.a < 0.01) discard;
    FragColor = color;
}
)";
#endif // !__EMSCRIPTEN__

template <typename T>
bool loadProc(T& target, const char* name)
{
    target = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
    if (!target) {
        log::error(std::string("missing OpenGL entry point: ") + name);
        return false;
    }
    return true;
}

} // namespace

bool GLRenderer::init(void* nativeWindow, int width, int height)
{
    width_ = width;
    height_ = height;
    SDL_Window* window = static_cast<SDL_Window*>(nativeWindow);
    if (!window) {
        log::error("GLRenderer: no window");
        return false;
    }
    SDL_GL_MakeCurrent(window, SDL_GL_GetCurrentContext());

    bool loaded = true;
    // Desktop GL needs a runtime lookup; WebGL2 exposes the same entry points
    // directly through the linked ES 3.0 library.
#ifdef __EMSCRIPTEN__
#define OK_LOAD_PROC(field, glname) glapi.field = glname
#else
#define OK_LOAD_PROC(field, glname) loaded &= loadProc(glapi.field, #glname)
#endif
    loaded &= (OK_LOAD_PROC(GenVertexArrays, glGenVertexArrays), true);
    loaded &= (OK_LOAD_PROC(BindVertexArray, glBindVertexArray), true);
    loaded &= (OK_LOAD_PROC(DeleteVertexArrays, glDeleteVertexArrays), true);
    loaded &= (OK_LOAD_PROC(GenBuffers, glGenBuffers), true);
    loaded &= (OK_LOAD_PROC(BindBuffer, glBindBuffer), true);
    loaded &= (OK_LOAD_PROC(BufferData, glBufferData), true);
    loaded &= (OK_LOAD_PROC(DeleteBuffers, glDeleteBuffers), true);
    loaded &= (OK_LOAD_PROC(EnableVertexAttribArray, glEnableVertexAttribArray), true);
    loaded &= (OK_LOAD_PROC(VertexAttribPointer, glVertexAttribPointer), true);
    loaded &= (OK_LOAD_PROC(CreateShader, glCreateShader), true);
    loaded &= (OK_LOAD_PROC(ShaderSource, glShaderSource), true);
    loaded &= (OK_LOAD_PROC(CompileShader, glCompileShader), true);
    loaded &= (OK_LOAD_PROC(GetShaderiv, glGetShaderiv), true);
    loaded &= (OK_LOAD_PROC(GetShaderInfoLog, glGetShaderInfoLog), true);
    loaded &= (OK_LOAD_PROC(DeleteShader, glDeleteShader), true);
    loaded &= (OK_LOAD_PROC(CreateProgram, glCreateProgram), true);
    loaded &= (OK_LOAD_PROC(AttachShader, glAttachShader), true);
    loaded &= (OK_LOAD_PROC(LinkProgram, glLinkProgram), true);
    loaded &= (OK_LOAD_PROC(GetProgramiv, glGetProgramiv), true);
    loaded &= (OK_LOAD_PROC(GetProgramInfoLog, glGetProgramInfoLog), true);
    loaded &= (OK_LOAD_PROC(UseProgram, glUseProgram), true);
    loaded &= (OK_LOAD_PROC(DeleteProgram, glDeleteProgram), true);
    loaded &= (OK_LOAD_PROC(GetUniformLocation, glGetUniformLocation), true);
    loaded &= (OK_LOAD_PROC(Uniform1i, glUniform1i), true);
    loaded &= (OK_LOAD_PROC(Uniform1f, glUniform1f), true);
    loaded &= (OK_LOAD_PROC(Uniform3fv, glUniform3fv), true);
    loaded &= (OK_LOAD_PROC(Uniform4fv, glUniform4fv), true);
    loaded &= (OK_LOAD_PROC(UniformMatrix4fv, glUniformMatrix4fv), true);
    loaded &= (OK_LOAD_PROC(ActiveTexture, glActiveTexture), true);
    loaded &= (OK_LOAD_PROC(GenerateMipmap, glGenerateMipmap), true);
#undef OK_LOAD_PROC
    if (!loaded) {
        log::error("GLRenderer: OpenGL 3.3 functions unavailable");
        return false;
    }
    glapi.loaded = true;

    const GLubyte* version = glGetString(GL_VERSION);
    log::info(std::string("OpenGL: ") + reinterpret_cast<const char*>(version ? version : (const GLubyte*)"unknown"));

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);

    std::string error;
    if (!createPrograms(error)) {
        log::error(error);
        return false;
    }
    if (!createDynamicBuffers(error)) {
        log::error(error);
        return false;
    }

    ready_ = true;
    return true;
}

void GLRenderer::shutdown()
{
    for (GpuMesh& mesh : meshes_) {
        if (!mesh.alive) continue;
        glapi.DeleteBuffers(1, &mesh.vbo);
        glapi.DeleteBuffers(1, &mesh.ebo);
        glapi.DeleteVertexArrays(1, &mesh.vao);
        mesh.alive = false;
    }
    meshes_.clear();
    for (unsigned int texture : textures_) {
        if (texture != 0) glDeleteTextures(1, &texture);
    }
    textures_.clear();
    if (dynamicVao_) {
        glapi.DeleteVertexArrays(1, &dynamicVao_);
        glapi.DeleteBuffers(1, &dynamicVbo_);
        glapi.DeleteBuffers(1, &dynamicEbo_);
        dynamicVao_ = dynamicVbo_ = dynamicEbo_ = 0;
    }
    if (uiVao_) {
        glapi.DeleteVertexArrays(1, &uiVao_);
        glapi.DeleteBuffers(1, &uiVbo_);
        glapi.DeleteBuffers(1, &uiEbo_);
        uiVao_ = uiVbo_ = uiEbo_ = 0;
    }
    if (meshProgram_) glapi.DeleteProgram(meshProgram_);
    if (quadProgram_) glapi.DeleteProgram(quadProgram_);
    meshProgram_ = quadProgram_ = 0;
    ready_ = false;
}

unsigned int GLRenderer::compileShader(unsigned int type, const char* source, std::string& error)
{
    const unsigned int shader = glapi.CreateShader(type);
    glapi.ShaderSource(shader, 1, &source, nullptr);
    glapi.CompileShader(shader);
    GLint status = 0;
    glapi.GetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
        GLint length = 0;
        glapi.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string info(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glapi.GetShaderInfoLog(shader, length, nullptr, &info[0]);
        error = "shader compile failed: " + info;
        glapi.DeleteShader(shader);
        return 0;
    }
    return shader;
}

bool GLRenderer::createPrograms(std::string& error)
{
    const unsigned int meshVs = compileShader(GL_VERTEX_SHADER, kMeshVertexShader, error);
    if (!meshVs) return false;
    const unsigned int meshFs = compileShader(GL_FRAGMENT_SHADER, kMeshFragmentShader, error);
    if (!meshFs) return false;
    meshProgram_ = glapi.CreateProgram();
    glapi.AttachShader(meshProgram_, meshVs);
    glapi.AttachShader(meshProgram_, meshFs);
    glapi.LinkProgram(meshProgram_);
    glapi.DeleteShader(meshVs);
    glapi.DeleteShader(meshFs);

    GLint status = 0;
    glapi.GetProgramiv(meshProgram_, GL_LINK_STATUS, &status);
    if (!status) {
        GLint length = 0;
        glapi.GetProgramiv(meshProgram_, GL_INFO_LOG_LENGTH, &length);
        std::string info(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glapi.GetProgramInfoLog(meshProgram_, length, nullptr, &info[0]);
        error = "mesh program link failed: " + info;
        return false;
    }

    meshViewProjLoc_ = glapi.GetUniformLocation(meshProgram_, "uViewProj");
    meshModelLoc_ = glapi.GetUniformLocation(meshProgram_, "uModel");
    meshTextureLoc_ = glapi.GetUniformLocation(meshProgram_, "uTexture");
    meshUseTextureLoc_ = glapi.GetUniformLocation(meshProgram_, "uUseTexture");
    meshLightmapLoc_ = glapi.GetUniformLocation(meshProgram_, "uLightmap");
    meshUseLightmapLoc_ = glapi.GetUniformLocation(meshProgram_, "uUseLightmap");
    meshTintLoc_ = glapi.GetUniformLocation(meshProgram_, "uTint");
    meshUnlitLoc_ = glapi.GetUniformLocation(meshProgram_, "uUnlit");
    meshSunDirLoc_ = glapi.GetUniformLocation(meshProgram_, "uSunDir");
    meshSunColorLoc_ = glapi.GetUniformLocation(meshProgram_, "uSunColor");
    meshAmbientLoc_ = glapi.GetUniformLocation(meshProgram_, "uAmbient");

    const unsigned int quadVs = compileShader(GL_VERTEX_SHADER, kQuadVertexShader, error);
    if (!quadVs) return false;
    const unsigned int quadFs = compileShader(GL_FRAGMENT_SHADER, kQuadFragmentShader, error);
    if (!quadFs) return false;
    quadProgram_ = glapi.CreateProgram();
    glapi.AttachShader(quadProgram_, quadVs);
    glapi.AttachShader(quadProgram_, quadFs);
    glapi.LinkProgram(quadProgram_);
    glapi.DeleteShader(quadVs);
    glapi.DeleteShader(quadFs);

    glapi.GetProgramiv(quadProgram_, GL_LINK_STATUS, &status);
    if (!status) {
        GLint length = 0;
        glapi.GetProgramiv(quadProgram_, GL_INFO_LOG_LENGTH, &length);
        std::string info(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glapi.GetProgramInfoLog(quadProgram_, length, nullptr, &info[0]);
        error = "quad program link failed: " + info;
        return false;
    }

    quadMvpLoc_ = glapi.GetUniformLocation(quadProgram_, "uMVP");
    quadTextureLoc_ = glapi.GetUniformLocation(quadProgram_, "uTexture");
    quadUseTextureLoc_ = glapi.GetUniformLocation(quadProgram_, "uUseTexture");
    return true;
}

bool GLRenderer::createDynamicBuffers(std::string& error)
{
    auto setupQuadVao = [&](unsigned int& vao, unsigned int& vbo, unsigned int& ebo) {
        glapi.GenVertexArrays(1, &vao);
        glapi.BindVertexArray(vao);
        glapi.GenBuffers(1, &vbo);
        glapi.BindBuffer(GL_ARRAY_BUFFER, vbo);
        glapi.EnableVertexAttribArray(0);
        glapi.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                                 reinterpret_cast<const void*>(0));
        glapi.EnableVertexAttribArray(1);
        glapi.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                                 reinterpret_cast<const void*>(sizeof(f32) * 3));
        glapi.EnableVertexAttribArray(2);
        glapi.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                                 reinterpret_cast<const void*>(sizeof(f32) * 5));
        glapi.GenBuffers(1, &ebo);
        glapi.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glapi.BindVertexArray(0);
    };

    setupQuadVao(dynamicVao_, dynamicVbo_, dynamicEbo_);
    setupQuadVao(uiVao_, uiVbo_, uiEbo_);
    if (!dynamicVao_ || !uiVao_) {
        error = "failed to create dynamic vertex buffers";
        return false;
    }
    return true;
}

MeshHandle GLRenderer::createMesh(const std::vector<Vertex>& vertices,
                                  const std::vector<u32>& indices)
{
    if (vertices.empty() || indices.empty() || !ready_) return kInvalidMesh;

    GpuMesh mesh;
    mesh.indexCount = static_cast<int>(indices.size());
    mesh.alive = true;

    glapi.GenVertexArrays(1, &mesh.vao);
    glapi.BindVertexArray(mesh.vao);
    glapi.GenBuffers(1, &mesh.vbo);
    glapi.BindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glapi.BufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(),
                     GL_STATIC_DRAW);

    glapi.EnableVertexAttribArray(0);
    glapi.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                             reinterpret_cast<const void*>(0));
    glapi.EnableVertexAttribArray(1);
    glapi.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 3));
    glapi.EnableVertexAttribArray(2);
    glapi.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 6));
    glapi.EnableVertexAttribArray(3);
    glapi.VertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 10));
    glapi.EnableVertexAttribArray(4);
    glapi.VertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 12));

    glapi.GenBuffers(1, &mesh.ebo);
    glapi.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glapi.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(indices.size() * sizeof(u32)), indices.data(),
                     GL_STATIC_DRAW);
    glapi.BindVertexArray(0);

    meshes_.push_back(mesh);
    return static_cast<MeshHandle>(meshes_.size());
}

void GLRenderer::destroyMesh(MeshHandle mesh)
{
    if (mesh == kInvalidMesh || mesh > meshes_.size()) return;
    GpuMesh& gpu = meshes_[mesh - 1];
    if (!gpu.alive) return;
    glapi.DeleteBuffers(1, &gpu.vbo);
    glapi.DeleteBuffers(1, &gpu.ebo);
    glapi.DeleteVertexArrays(1, &gpu.vao);
    gpu.alive = false;
    gpu.indexCount = 0;
}

TextureHandle GLRenderer::createTexture(const u8* rgba, int width, int height,
                                        TextureFilter filter)
{
    if (!rgba || width <= 0 || height <= 0 || !ready_) return kInvalidTexture;
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    const GLint glFilter = filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, glFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, glFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (texture == 0) return kInvalidTexture;
    textures_.push_back(texture);
    return static_cast<TextureHandle>(textures_.size());
}

void GLRenderer::destroyTexture(TextureHandle texture)
{
    if (texture == kInvalidTexture || texture > textures_.size()) return;
    GLuint& glTexture = textures_[texture - 1];
    if (glTexture != 0) {
        glDeleteTextures(1, &glTexture);
        glTexture = 0;
    }
}

void GLRenderer::beginFrame(const Color& clearColor)
{
    if (!ready_) return;
    lightingUploaded_ = false;
    stats_ = RenderStats();
    glViewport(0, 0, width_, height_);
    glClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
}

void GLRenderer::setCamera(const Mat4& view, const Mat4& projection, const Vec3& eye)
{
    view_ = view;
    projection_ = projection;
    viewProj_ = view * projection;
    cameraEye_ = eye;
    // Row-vector view matrix: basis vectors are columns, not rows.
    cameraRight_ = normalize(Vec3(view.m[0], view.m[4], view.m[8]));
    cameraUp_ = normalize(Vec3(view.m[1], view.m[5], view.m[9]));
    cameraForward_ = normalize(Vec3(-view.m[2], -view.m[6], -view.m[10]));
}

void GLRenderer::drawMesh(MeshHandle mesh, const Mat4& model, const Material& material)
{
    if (!ready_ || mesh == kInvalidMesh || mesh > meshes_.size()) return;
    GpuMesh& gpu = meshes_[mesh - 1];
    if (!gpu.alive) return;

    flushBatch();

    glapi.UseProgram(meshProgram_);
    // Cached in setCamera; no per-draw recompute.
    glapi.UniformMatrix4fv(meshViewProjLoc_, 1, GL_FALSE, viewProj_.m);
    glapi.UniformMatrix4fv(meshModelLoc_, 1, GL_FALSE, model.m);

    const bool useTexture = material.texture != kInvalidTexture;
    glapi.Uniform1i(meshUseTextureLoc_, useTexture ? 1 : 0);
    if (useTexture) {
        glapi.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures_[material.texture - 1]);
        glapi.Uniform1i(meshTextureLoc_, 0);
    }
    const bool useLightmap = material.lightmap != kInvalidTexture;
    glapi.Uniform1i(meshUseLightmapLoc_, useLightmap ? 1 : 0);
    if (useLightmap) {
        glapi.ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, textures_[material.lightmap - 1]);
        glapi.Uniform1i(meshLightmapLoc_, 1);
        glapi.ActiveTexture(GL_TEXTURE0);
    }
    glapi.Uniform4fv(meshTintLoc_, 1, &material.tint.r);
    glapi.Uniform1i(meshUnlitLoc_, material.unlit ? 1 : 0);
    // Lighting is constant for the whole frame; upload once.
    if (!lightingUploaded_) {
        const f32 sunDir[3] = {-0.42f, 0.80f, 0.43f};
        const f32 sunColor[3] = {0.62f, 0.60f, 0.55f};
        const f32 ambient[3] = {0.55f, 0.56f, 0.60f};
        glapi.Uniform3fv(meshSunDirLoc_, 1, sunDir);
        glapi.Uniform3fv(meshSunColorLoc_, 1, sunColor);
        glapi.Uniform3fv(meshAmbientLoc_, 1, ambient);
        lightingUploaded_ = true;
    }

    glapi.BindVertexArray(gpu.vao);
    glDrawElements(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_INT, nullptr);
    glapi.BindVertexArray(0);
    stats_.drawCalls += 1;
    stats_.triangles += gpu.indexCount / 3;
    stats_.visibleObjects += 1;
}

void GLRenderer::appendQuad(std::vector<BatchVertex>& vertices, std::vector<u32>& indices,
                            const Vec3& tl, const Vec3& tr, const Vec3& br, const Vec3& bl,
                            const Rect& uv, const Color& tint)
{
    const u32 base = static_cast<u32>(vertices.size());
    vertices.push_back({tl, Vec2(uv.x, uv.y), tint});
    vertices.push_back({tr, Vec2(uv.x + uv.w, uv.y), tint});
    vertices.push_back({br, Vec2(uv.x + uv.w, uv.y + uv.h), tint});
    vertices.push_back({bl, Vec2(uv.x, uv.y + uv.h), tint});
    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

void GLRenderer::drawBillboard(TextureHandle texture, const Vec3& position, f32 width, f32 height,
                               const Vec2& pivot, const Rect& uv, const Color& tint,
                               f32 rotationRadians, bool additive)
{
    if (!ready_ || texture == kInvalidTexture) return;

    if (!batchActive_) {
        batchActive_ = true;
        batchTexture_ = texture;
        batchAdditive_ = additive;
        batchVertices_.clear();
        batchIndices_.clear();
        batchMvp_ = view_ * projection_;
    } else if (texture != batchTexture_ || additive != batchAdditive_) {
        flushBatch();
        batchActive_ = true;
        batchTexture_ = texture;
        batchAdditive_ = additive;
        batchVertices_.clear();
        batchIndices_.clear();
        batchMvp_ = view_ * projection_;
    }

    // Upright billboard: horizontal axis stays level with the ground.
    Vec3 right(cameraRight_.x, 0.0f, cameraRight_.z);
    if (lengthSq(right) < 1e-5f) right = Vec3(1, 0, 0);
    right = normalize(right);
    const Vec3 up(0, 1, 0);

    f32 rotation = rotationRadians;
    if (std::fabs(rotation) < 0.0001f) rotation = 0.0f;
    const f32 cr = std::cos(rotation);
    const f32 sr = std::sin(rotation);

    auto corner = [&](f32 x, f32 y) {
        const f32 rx = x * cr - y * sr;
        const f32 ry = x * sr + y * cr;
        return position + right * rx + up * ry;
    };

    const f32 left = -pivot.x * width;
    const f32 rightEdge = (1.0f - pivot.x) * width;
    const f32 top = pivot.y * height;
    const f32 bottom = -(1.0f - pivot.y) * height;

    const Vec3 tl = corner(left, top);
    const Vec3 tr = corner(rightEdge, top);
    const Vec3 br = corner(rightEdge, bottom);
    const Vec3 bl = corner(left, bottom);
    appendQuad(batchVertices_, batchIndices_, tl, tr, br, bl, uv, tint);
}

void GLRenderer::drawWorldQuad(TextureHandle texture, const Vec3& a, const Vec3& b, const Vec3& c,
                               const Vec3& d, const Color& tint, bool additive)
{
    if (!ready_ || texture == kInvalidTexture) return;

    if (!batchActive_ || texture != batchTexture_ || additive != batchAdditive_) {
        flushBatch();
        batchActive_ = true;
        batchTexture_ = texture;
        batchAdditive_ = additive;
        batchVertices_.clear();
        batchIndices_.clear();
        batchMvp_ = view_ * projection_;
    }

    const Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    appendQuad(batchVertices_, batchIndices_, a, b, c, d, uv, tint);
}

void GLRenderer::flushBatch()
{
    if (!batchActive_ || batchVertices_.empty() || !dynamicVao_) {
        batchActive_ = false;
        batchVertices_.clear();
        batchIndices_.clear();
        return;
    }

    glapi.UseProgram(quadProgram_);
    glapi.UniformMatrix4fv(quadMvpLoc_, 1, GL_FALSE, batchMvp_.m);
    glapi.Uniform1i(quadUseTextureLoc_, 1);
    glapi.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures_[batchTexture_ - 1]);
    glapi.Uniform1i(quadTextureLoc_, 0);

    glEnable(GL_DEPTH_TEST);
    // Billboards are alpha-tested (alpha < 0.01 discarded) and therefore
    // behave like cutouts: writing depth keeps a sprite from being overdrawn
    // by sprites or particles that are logically behind it, while still letting
    // opaque geometry drawn earlier occlude it.
    glDepthMask(GL_TRUE);
    if (batchAdditive_) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glapi.BindVertexArray(dynamicVao_);
    glapi.BindBuffer(GL_ARRAY_BUFFER, dynamicVbo_);
    glapi.BufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(batchVertices_.size() * sizeof(BatchVertex)),
                     batchVertices_.data(), GL_DYNAMIC_DRAW);
    glapi.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, dynamicEbo_);
    glapi.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(batchIndices_.size() * sizeof(u32)),
                     batchIndices_.data(), GL_DYNAMIC_DRAW);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(batchIndices_.size()), GL_UNSIGNED_INT,
                   nullptr);
    glapi.BindVertexArray(0);

    stats_.drawCalls += 1;
    stats_.triangles += static_cast<int>(batchIndices_.size() / 3);

    glDepthMask(GL_TRUE);
    batchVertices_.clear();
    batchIndices_.clear();
    batchActive_ = false;
}

void GLRenderer::beginUI(int width, int height)
{
    (void)width;
    (void)height;
    flushBatch();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    uiVertices_.clear();
    uiIndices_.clear();
    uiTexture_ = kInvalidTexture;
}

void GLRenderer::drawUIQuad(TextureHandle texture, const Rect& dest, const Rect& uv,
                            const Color& tint)
{
    if (!ready_) return;
    if (texture != uiTexture_) {
        flushUI();
        uiTexture_ = texture;
    }

    const Vec3 tl(dest.x, dest.y, 0.0f);
    const Vec3 tr(dest.x + dest.w, dest.y, 0.0f);
    const Vec3 br(dest.x + dest.w, dest.y + dest.h, 0.0f);
    const Vec3 bl(dest.x, dest.y + dest.h, 0.0f);
    appendQuad(uiVertices_, uiIndices_, tl, tr, br, bl, uv, tint);
}

void GLRenderer::flushUI()
{
    if (!uiVao_ || uiVertices_.empty()) {
        uiVertices_.clear();
        uiIndices_.clear();
        return;
    }

    glapi.UseProgram(quadProgram_);
    const Mat4 mvp = ortho(0.0f, static_cast<f32>(width_), static_cast<f32>(height_), 0.0f, -1.0f,
                           1.0f);
    glapi.UniformMatrix4fv(quadMvpLoc_, 1, GL_FALSE, mvp.m);

    if (uiTexture_ == kInvalidTexture) {
        glapi.Uniform1i(quadUseTextureLoc_, 0);
    } else {
        glapi.Uniform1i(quadUseTextureLoc_, 1);
        glapi.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures_[uiTexture_ - 1]);
        glapi.Uniform1i(quadTextureLoc_, 0);
    }

    glapi.BindVertexArray(uiVao_);
    glapi.BindBuffer(GL_ARRAY_BUFFER, uiVbo_);
    glapi.BufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(uiVertices_.size() * sizeof(BatchVertex)),
                     uiVertices_.data(), GL_DYNAMIC_DRAW);
    glapi.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, uiEbo_);
    glapi.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(uiIndices_.size() * sizeof(u32)), uiIndices_.data(),
                     GL_DYNAMIC_DRAW);
    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(uiIndices_.size()), GL_UNSIGNED_INT, nullptr);
    glapi.BindVertexArray(0);

    stats_.drawCalls += 1;
    stats_.triangles += static_cast<int>(uiIndices_.size() / 3);

    uiVertices_.clear();
    uiIndices_.clear();
}

void GLRenderer::endUI()
{
    flushUI();
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void GLRenderer::endFrame()
{
    flushBatch();
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "OpenGL error 0x%04X", static_cast<unsigned>(error));
        log::error(buffer);
    }
}

} // namespace ok
