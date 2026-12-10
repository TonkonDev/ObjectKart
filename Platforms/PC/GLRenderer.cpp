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
precision highp sampler2D;
precision highp sampler2DShadow;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec2 aUV2;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vWorldPos;
out vec4 vColor;
out vec2 vUV;
out vec2 vUV2;
void main()
{
    vec4 world = uModel * vec4(aPos, 1.0);
    vNormal = mat3(uModel) * aNormal;
    vWorldPos = world.xyz;
    vColor = aColor;
    vUV = aUV;
    vUV2 = aUV2;
    gl_Position = uViewProj * world;
}
)";

const char* kMeshFragmentShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler2DShadow;
in vec3 vNormal;
in vec3 vWorldPos;
in vec4 vColor;
in vec2 vUV;
in vec2 vUV2;
uniform sampler2D uTexture;
uniform sampler2D uLightmap;
uniform sampler2DShadow uShadowMap;
uniform int uUseTexture;
uniform int uUseLightmap;
uniform int uUnlit;
uniform vec4 uTint;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
uniform mat4 uLightViewProj;
uniform vec2 uShadowTexel;
uniform int uUseShadow;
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
        float shadow = 1.0;
        if (uUseShadow == 1 && ndl > 0.0) {
            vec3 sc = (uLightViewProj * vec4(vWorldPos, 1.0)).xyz * 0.5 + 0.5;
            if (sc.x > 0.0 && sc.x < 1.0 && sc.y > 0.0 && sc.y < 1.0 && sc.z < 1.0) {
                // Low-resolution hardware PCF: every tap is bilinearly
                // filtered by the shadow sampler, then a wide 3x3 spread
                // softens the edge into the blurry look of early-2000s games.
                float bias = max(0.0025 * (1.0 - ndl), 0.0006);
                float sum = 0.0;
                for (int y = -1; y <= 1; ++y) {
                    for (int x = -1; x <= 1; ++x) {
                        vec2 offset = vec2(float(x), float(y)) * uShadowTexel * 1.8;
                        sum += texture(uShadowMap, vec3(sc.xy + offset, sc.z - bias));
                    }
                }
                shadow = sum / 9.0;
            }
        }
        light += uSunColor * ndl * shadow;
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
precision highp sampler2D;
precision highp sampler2DShadow;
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
precision highp sampler2D;
precision highp sampler2DShadow;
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

const char* kShadowVertexShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler2DShadow;
layout(location = 0) in vec3 aPos;
uniform mat4 uLightViewProj;
uniform mat4 uModel;
void main()
{
    gl_Position = uLightViewProj * uModel * vec4(aPos, 1.0);
}
)";

const char* kShadowFragmentShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler2DShadow;
out vec4 FragColor;
void main()
{
    FragColor = vec4(1.0);
}
)";

const char* kMode7VertexShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler2DShadow;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main()
{
    vUV = aUV;
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
}
)";

const char* kMode7FragmentShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler2DShadow;
in vec2 vUV;
uniform sampler2D uTrackMap;
uniform vec3 uTrackMin;
uniform float uTrackSize;
uniform vec3 uCamPos;
uniform float uCamYaw;
uniform float uFocal;
uniform float uAspect;
uniform float uHorizon;
uniform vec3 uSkyTop;
uniform vec3 uSkyBottom;
uniform vec3 uFogColor;
uniform float uFogDistance;
uniform int uScanlines;
out vec4 FragColor;
void main()
{
    // vUV.y is 0 at the bottom of the full-screen quad and 1 at the top.
    float screenY = vUV.y;
    vec3 color;
    if (screenY >= uHorizon) {
        float t = clamp((screenY - uHorizon) / max(1.0 - uHorizon, 0.001), 0.0, 1.0);
        color = mix(uSkyBottom, uSkyTop, t);
    } else {
        float below = max(uHorizon - screenY, 0.0001);
        // Match the level perspective camera used for the billboards: NDC y is
        // [0.5 - screenY] * 2, so the ground distance is half of camY*focal.
        float distance = (0.5 * uCamPos.y * uFocal) / below;
        // The camera looks along +Z, which puts its right-hand axis at -X.
        // Sampling the road with the opposite lateral sign mirrored the floor
        // against the karts and characters drawn on top of it.
        float lateral = (0.5 - vUV.x) * 2.0 * distance * uAspect / uFocal;
        float s = sin(uCamYaw);
        float c = cos(uCamYaw);
        vec2 world = uCamPos.xz + vec2(s, c) * distance + vec2(c, -s) * lateral;
        vec2 uv = vec2((world.x - uTrackMin.x) / uTrackSize,
                       1.0 - (world.y - uTrackMin.z) / uTrackSize);
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
            color = vec3(0.24, 0.38, 0.20);
        } else {
            color = texture(uTrackMap, uv).rgb;
            float fog = clamp(distance / uFogDistance, 0.0, 1.0);
            color = mix(color, uFogColor, fog * fog);
        }
        float edge = smoothstep(0.0, 0.02, uHorizon - screenY);
        color = mix(uSkyBottom, color, edge);
    }
    if (uScanlines == 1 && mod(gl_FragCoord.y, 2.0) < 1.0) color *= 0.88;
    FragColor = vec4(color, 1.0);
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
out vec3 vWorldPos;
out vec4 vColor;
out vec2 vUV;
out vec2 vUV2;
void main()
{
    vec4 world = uModel * vec4(aPos, 1.0);
    vNormal = mat3(uModel) * aNormal;
    vWorldPos = world.xyz;
    vColor = aColor;
    vUV = aUV;
    vUV2 = aUV2;
    gl_Position = uViewProj * world;
}
)";

const char* kMeshFragmentShader = R"(#version 330 core
in vec3 vNormal;
in vec3 vWorldPos;
in vec4 vColor;
in vec2 vUV;
in vec2 vUV2;
uniform sampler2D uTexture;
uniform sampler2D uLightmap;
uniform sampler2DShadow uShadowMap;
uniform int uUseTexture;
uniform int uUseLightmap;
uniform int uUnlit;
uniform vec4 uTint;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
uniform mat4 uLightViewProj;
uniform vec2 uShadowTexel;
uniform int uUseShadow;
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
        float shadow = 1.0;
        if (uUseShadow == 1 && ndl > 0.0) {
            vec3 sc = (uLightViewProj * vec4(vWorldPos, 1.0)).xyz * 0.5 + 0.5;
            if (sc.x > 0.0 && sc.x < 1.0 && sc.y > 0.0 && sc.y < 1.0 && sc.z < 1.0) {
                // Low-resolution hardware PCF: every tap is bilinearly
                // filtered by the shadow sampler, then a wide 3x3 spread
                // softens the edge into the blurry look of early-2000s games.
                float bias = max(0.0025 * (1.0 - ndl), 0.0006);
                float sum = 0.0;
                for (int y = -1; y <= 1; ++y) {
                    for (int x = -1; x <= 1; ++x) {
                        vec2 offset = vec2(float(x), float(y)) * uShadowTexel * 1.8;
                        sum += texture(uShadowMap, vec3(sc.xy + offset, sc.z - bias));
                    }
                }
                shadow = sum / 9.0;
            }
        }
        light += uSunColor * ndl * shadow;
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

const char* kShadowVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uLightViewProj;
uniform mat4 uModel;
void main()
{
    gl_Position = uLightViewProj * uModel * vec4(aPos, 1.0);
}
)";

const char* kShadowFragmentShader = R"(#version 330 core
out vec4 FragColor;
void main()
{
    FragColor = vec4(1.0);
}
)";

const char* kMode7VertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main()
{
    vUV = aUV;
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
}
)";

const char* kMode7FragmentShader = R"(#version 330 core
in vec2 vUV;
uniform sampler2D uTrackMap;
uniform vec3 uTrackMin;
uniform float uTrackSize;
uniform vec3 uCamPos;
uniform float uCamYaw;
uniform float uFocal;
uniform float uAspect;
uniform float uHorizon;
uniform vec3 uSkyTop;
uniform vec3 uSkyBottom;
uniform vec3 uFogColor;
uniform float uFogDistance;
uniform int uScanlines;
out vec4 FragColor;
void main()
{
    // vUV.y is 0 at the bottom of the full-screen quad and 1 at the top.
    float screenY = vUV.y;
    vec3 color;
    if (screenY >= uHorizon) {
        float t = clamp((screenY - uHorizon) / max(1.0 - uHorizon, 0.001), 0.0, 1.0);
        color = mix(uSkyBottom, uSkyTop, t);
    } else {
        float below = max(uHorizon - screenY, 0.0001);
        // Match the level perspective camera used for the billboards: NDC y is
        // [0.5 - screenY] * 2, so the ground distance is half of camY*focal.
        float distance = (0.5 * uCamPos.y * uFocal) / below;
        // The camera looks along +Z, which puts its right-hand axis at -X.
        // Sampling the road with the opposite lateral sign mirrored the floor
        // against the karts and characters drawn on top of it.
        float lateral = (0.5 - vUV.x) * 2.0 * distance * uAspect / uFocal;
        float s = sin(uCamYaw);
        float c = cos(uCamYaw);
        vec2 world = uCamPos.xz + vec2(s, c) * distance + vec2(c, -s) * lateral;
        vec2 uv = vec2((world.x - uTrackMin.x) / uTrackSize,
                       1.0 - (world.y - uTrackMin.z) / uTrackSize);
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
            color = vec3(0.24, 0.38, 0.20);
        } else {
            color = texture(uTrackMap, uv).rgb;
            float fog = clamp(distance / uFogDistance, 0.0, 1.0);
            color = mix(color, uFogColor, fog * fog);
        }
        float edge = smoothstep(0.0, 0.02, uHorizon - screenY);
        color = mix(uSkyBottom, color, edge);
    }
    if (uScanlines == 1 && mod(gl_FragCoord.y, 2.0) < 1.0) color *= 0.88;
    FragColor = vec4(color, 1.0);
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
    loaded &= (OK_LOAD_PROC(GenFramebuffers, glGenFramebuffers), true);
    loaded &= (OK_LOAD_PROC(BindFramebuffer, glBindFramebuffer), true);
    loaded &= (OK_LOAD_PROC(DeleteFramebuffers, glDeleteFramebuffers), true);
    loaded &= (OK_LOAD_PROC(FramebufferTexture2D, glFramebufferTexture2D), true);
    loaded &= (OK_LOAD_PROC(CheckFramebufferStatus, glCheckFramebufferStatus), true);
    loaded &= (OK_LOAD_PROC(DrawBuffers, glDrawBuffers), true);
    loaded &= (OK_LOAD_PROC(ReadBuffer, glReadBuffer), true);
    loaded &= (OK_LOAD_PROC(Uniform2f, glUniform2f), true);
    loaded &= (OK_LOAD_PROC(CompressedTexImage2D, glCompressedTexImage2D), true);
#undef OK_LOAD_PROC
    if (!loaded) {
        log::error("GLRenderer: OpenGL 3.3 functions unavailable");
        return false;
    }
    glapi.loaded = true;

    const GLubyte* version = glGetString(GL_VERSION);
    log::info(std::string("OpenGL: ") + reinterpret_cast<const char*>(version ? version : (const GLubyte*)"unknown"));

    // Capability detection for compressed texture formats.
    const char* exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    std::string extStr = exts ? exts : "";
    const GLubyte* ver2 = glGetString(GL_VERSION);
    int major = 0, minor = 0;
    if (ver2) sscanf(reinterpret_cast<const char*>(ver2), "%d.%d", &major, &minor);
    supportsS3TC_ = extStr.find("GL_EXT_texture_compression_s3tc") != std::string::npos;
    supportsBC_ = supportsS3TC_ || extStr.find("GL_ARB_texture_compression") != std::string::npos;
    supportsETC2_ = (major > 4 || (major == 4 && minor >= 3)) ||
                    extStr.find("GL_ARB_ES3_compatibility") != std::string::npos ||
                    extStr.find("GL_OES_compressed_ETC2") != std::string::npos;
    supportsASTC_ = extStr.find("GL_KHR_texture_compression_astc") != std::string::npos;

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
    if (!createShadowMap(error)) {
        // Shadows are an optional extra: keep the game running with direct
        // sunlight when a driver cannot provide a depth framebuffer.
        log::error(error);
    }
    if (!createDynamicBuffers(error)) {
        log::error(error);
        return false;
    }
    if (!createPseudo3DResources(error)) {
        // Pseudo-3D is optional; the normal renderer still runs without it.
        log::error(error);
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
    if (shadowTexture_) glDeleteTextures(1, &shadowTexture_);
    if (shadowFbo_) glapi.DeleteFramebuffers(1, &shadowFbo_);
    shadowTexture_ = shadowFbo_ = 0;
    shadowValid_ = false;
    if (pseudoColor_) glDeleteTextures(1, &pseudoColor_);
    if (pseudoDepth_) glDeleteTextures(1, &pseudoDepth_);
    if (pseudoFbo_) glapi.DeleteFramebuffers(1, &pseudoFbo_);
    pseudoColor_ = pseudoDepth_ = pseudoFbo_ = 0;
    if (trackTexture_) glDeleteTextures(1, &trackTexture_);
    if (trackDepth_) glDeleteTextures(1, &trackDepth_);
    if (trackFbo_) glapi.DeleteFramebuffers(1, &trackFbo_);
    trackTexture_ = trackDepth_ = trackFbo_ = 0;
    if (spriteColor_) glDeleteTextures(1, &spriteColor_);
    if (spriteDepth_) glDeleteTextures(1, &spriteDepth_);
    if (spriteFbo_) glapi.DeleteFramebuffers(1, &spriteFbo_);
    spriteColor_ = spriteDepth_ = spriteFbo_ = 0;
    if (fullscreenVao_) glapi.DeleteVertexArrays(1, &fullscreenVao_);
    if (fullscreenVbo_) glapi.DeleteBuffers(1, &fullscreenVbo_);
    if (fullscreenEbo_) glapi.DeleteBuffers(1, &fullscreenEbo_);
    fullscreenVao_ = fullscreenVbo_ = fullscreenEbo_ = 0;
    if (mode7Program_) glapi.DeleteProgram(mode7Program_);
    if (shadowProgram_) glapi.DeleteProgram(shadowProgram_);
    if (meshProgram_) glapi.DeleteProgram(meshProgram_);
    if (quadProgram_) glapi.DeleteProgram(quadProgram_);
    mode7Program_ = shadowProgram_ = meshProgram_ = quadProgram_ = 0;
    ready_ = false;
}

bool GLRenderer::createShadowMap(std::string& error)
{
#ifdef __EMSCRIPTEN__
    // The low resolution is intentional: it softens the edge and matches the
    // chunky shadow look of early-2000s console games while remaining cheap on
    // mobile GPUs.
    shadowSize_ = 256;
#else
    shadowSize_ = 512;
#endif

    glGenTextures(1, &shadowTexture_);
    if (!shadowTexture_) {
        error = "could not create the shadow texture";
        return false;
    }
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    // LINEAR is valid here because the texture is sampled as sampler2DShadow:
    // the comparison mode turns those filtered taps into hardware PCF. That is
    // what removes the nearest-neighbour blocks while keeping the low-res look.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize_, shadowSize_, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    glapi.GenFramebuffers(1, &shadowFbo_);
    if (!shadowFbo_) {
        glDeleteTextures(1, &shadowTexture_);
        shadowTexture_ = 0;
        error = "could not create the shadow framebuffer";
        return false;
    }
    glapi.BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glapi.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                               shadowTexture_, 0);
    const GLenum noColor = GL_NONE;
    glapi.DrawBuffers(1, &noColor);
    glapi.ReadBuffer(GL_NONE);
    const GLenum status = glapi.CheckFramebufferStatus(GL_FRAMEBUFFER);
    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        glapi.DeleteFramebuffers(1, &shadowFbo_);
        glDeleteTextures(1, &shadowTexture_);
        shadowFbo_ = shadowTexture_ = 0;
        error = "shadow framebuffer is incomplete";
        return false;
    }
    return true;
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
    meshShadowMapLoc_ = glapi.GetUniformLocation(meshProgram_, "uShadowMap");
    meshUseShadowLoc_ = glapi.GetUniformLocation(meshProgram_, "uUseShadow");
    meshLightViewProjLoc_ = glapi.GetUniformLocation(meshProgram_, "uLightViewProj");
    meshShadowTexelLoc_ = glapi.GetUniformLocation(meshProgram_, "uShadowTexel");

    const unsigned int shadowVs = compileShader(GL_VERTEX_SHADER, kShadowVertexShader, error);
    if (!shadowVs) return false;
    const unsigned int shadowFs = compileShader(GL_FRAGMENT_SHADER, kShadowFragmentShader, error);
    if (!shadowFs) return false;
    shadowProgram_ = glapi.CreateProgram();
    glapi.AttachShader(shadowProgram_, shadowVs);
    glapi.AttachShader(shadowProgram_, shadowFs);
    glapi.LinkProgram(shadowProgram_);
    glapi.DeleteShader(shadowVs);
    glapi.DeleteShader(shadowFs);
    glapi.GetProgramiv(shadowProgram_, GL_LINK_STATUS, &status);
    if (!status) {
        GLint length = 0;
        glapi.GetProgramiv(shadowProgram_, GL_INFO_LOG_LENGTH, &length);
        std::string info(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glapi.GetProgramInfoLog(shadowProgram_, length, nullptr, &info[0]);
        error = "shadow program link failed: " + info;
        return false;
    }
    shadowViewProjLoc_ = glapi.GetUniformLocation(shadowProgram_, "uLightViewProj");
    shadowModelLoc_ = glapi.GetUniformLocation(shadowProgram_, "uModel");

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

    const unsigned int mode7Vs = compileShader(GL_VERTEX_SHADER, kMode7VertexShader, error);
    if (!mode7Vs) return false;
    const unsigned int mode7Fs = compileShader(GL_FRAGMENT_SHADER, kMode7FragmentShader, error);
    if (!mode7Fs) return false;
    mode7Program_ = glapi.CreateProgram();
    glapi.AttachShader(mode7Program_, mode7Vs);
    glapi.AttachShader(mode7Program_, mode7Fs);
    glapi.LinkProgram(mode7Program_);
    glapi.DeleteShader(mode7Vs);
    glapi.DeleteShader(mode7Fs);

    glapi.GetProgramiv(mode7Program_, GL_LINK_STATUS, &status);
    if (!status) {
        GLint length = 0;
        glapi.GetProgramiv(mode7Program_, GL_INFO_LOG_LENGTH, &length);
        std::string info(static_cast<size_t>(length > 1 ? length : 1), '\0');
        glapi.GetProgramInfoLog(mode7Program_, length, nullptr, &info[0]);
        error = "mode7 program link failed: " + info;
        return false;
    }
    mode7TrackLoc_ = glapi.GetUniformLocation(mode7Program_, "uTrackMap");
    mode7MinLoc_ = glapi.GetUniformLocation(mode7Program_, "uTrackMin");
    mode7SizeLoc_ = glapi.GetUniformLocation(mode7Program_, "uTrackSize");
    mode7CamLoc_ = glapi.GetUniformLocation(mode7Program_, "uCamPos");
    mode7YawLoc_ = glapi.GetUniformLocation(mode7Program_, "uCamYaw");
    mode7FocalLoc_ = glapi.GetUniformLocation(mode7Program_, "uFocal");
    mode7AspectLoc_ = glapi.GetUniformLocation(mode7Program_, "uAspect");
    mode7HorizonLoc_ = glapi.GetUniformLocation(mode7Program_, "uHorizon");
    mode7SkyTopLoc_ = glapi.GetUniformLocation(mode7Program_, "uSkyTop");
    mode7SkyBottomLoc_ = glapi.GetUniformLocation(mode7Program_, "uSkyBottom");
    mode7FogLoc_ = glapi.GetUniformLocation(mode7Program_, "uFogColor");
    mode7FogDistanceLoc_ = glapi.GetUniformLocation(mode7Program_, "uFogDistance");
    mode7ScanlinesLoc_ = glapi.GetUniformLocation(mode7Program_, "uScanlines");

    glapi.UseProgram(meshProgram_);
    glapi.Uniform1i(meshTextureLoc_, 0);
    glapi.Uniform1i(meshLightmapLoc_, 1);
    glapi.Uniform1i(meshShadowMapLoc_, 2);
    glapi.UseProgram(quadProgram_);
    glapi.Uniform1i(quadTextureLoc_, 0);
    glapi.UseProgram(0);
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

    // Static NDC quad for the Mode 7 floor and the low-res blit.
    glapi.GenVertexArrays(1, &fullscreenVao_);
    glapi.BindVertexArray(fullscreenVao_);
    glapi.GenBuffers(1, &fullscreenVbo_);
    glapi.BindBuffer(GL_ARRAY_BUFFER, fullscreenVbo_);
    const BatchVertex verts[4] = {
        {Vec3(-1.0f, -1.0f, 0.0f), Vec2(0.0f, 0.0f), Color(1, 1, 1, 1)},
        {Vec3(1.0f, -1.0f, 0.0f), Vec2(1.0f, 0.0f), Color(1, 1, 1, 1)},
        {Vec3(1.0f, 1.0f, 0.0f), Vec2(1.0f, 1.0f), Color(1, 1, 1, 1)},
        {Vec3(-1.0f, 1.0f, 0.0f), Vec2(0.0f, 1.0f), Color(1, 1, 1, 1)},
    };
    const u32 indices[6] = {0, 1, 2, 0, 2, 3};
    glapi.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(verts)), verts, GL_STATIC_DRAW);
    glapi.EnableVertexAttribArray(0);
    glapi.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                             reinterpret_cast<const void*>(0));
    glapi.EnableVertexAttribArray(1);
    glapi.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 3));
    glapi.EnableVertexAttribArray(2);
    glapi.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(BatchVertex),
                             reinterpret_cast<const void*>(sizeof(f32) * 5));
    glapi.GenBuffers(1, &fullscreenEbo_);
    glapi.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, fullscreenEbo_);
    glapi.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(indices)), indices,
                     GL_STATIC_DRAW);
    glapi.BindVertexArray(0);
    if (!fullscreenVao_) {
        error = "failed to create the fullscreen quad";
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

bool GLRenderer::supportsTextureFormat(TextureFormat format) const
{
    switch (format) {
    case TextureFormat::RGBA8:
    case TextureFormat::RGB565:
    case TextureFormat::RGBA4444:
    case TextureFormat::RGBA5551:
        return true;
    case TextureFormat::BC1:
    case TextureFormat::BC3:
    case TextureFormat::BC5:
        return supportsBC_ || supportsS3TC_;
    case TextureFormat::ETC2_RGB8:
    case TextureFormat::ETC2_RGBA8:
        return supportsETC2_;
    case TextureFormat::ETC1:
    case TextureFormat::ETC1A4:
        return false; // ETC1 not natively on desktop GL core; use ETC2
    case TextureFormat::ASTC_4x4:
        return supportsASTC_;
    default:
        return false;
    }
}

TextureHandle GLRenderer::createTexture(const TextureDesc& desc)
{
    if (desc.width <= 0 || desc.height <= 0 || !ready_) return kInvalidTexture;

    // Uncompressed 16-bit / RGBA8 paths.
    if (!isCompressedTextureFormat(desc.format)) {
        if (desc.format == TextureFormat::RGBA8) {
            if (desc.data) return createTexture(desc.data, desc.width, desc.height, desc.filter);
            return kInvalidTexture;
        }
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        const GLint glFilter = desc.filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, glFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, glFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        GLenum internalFormat = GL_RGBA8;
        GLenum type = GL_UNSIGNED_BYTE;
        GLenum format = GL_RGBA;
        if (desc.format == TextureFormat::RGB565) {
            internalFormat = GL_RGB; type = GL_UNSIGNED_SHORT_5_6_5; format = GL_RGB;
        } else if (desc.format == TextureFormat::RGBA4444) {
            internalFormat = GL_RGBA; type = GL_UNSIGNED_SHORT_4_4_4_4; format = GL_RGBA;
        } else if (desc.format == TextureFormat::RGBA5551) {
            internalFormat = GL_RGBA; type = GL_UNSIGNED_SHORT_5_5_5_1; format = GL_RGBA;
        }
        glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, desc.width, desc.height, 0, format, type,
                     desc.data);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (texture == 0) return kInvalidTexture;
        textures_.push_back(texture);
        return static_cast<TextureHandle>(textures_.size());
    }

    // Compressed path.
    if (!desc.data || desc.dataSize == 0) return kInvalidTexture;
    if (!supportsTextureFormat(desc.format)) return kInvalidTexture;

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    const GLint glFilter = desc.filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, glFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, glFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    GLenum internalFormat = 0;
    switch (desc.format) {
    case TextureFormat::BC1: internalFormat = 0x83F0; break; // GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
    case TextureFormat::BC3: internalFormat = 0x83F3; break; // GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
    case TextureFormat::BC5: internalFormat = 0x8DBB; break; // GL_COMPRESSED_RG_RGTC2
    case TextureFormat::ETC2_RGB8: internalFormat = 0x9274; break; // GL_COMPRESSED_RGB8_ETC2
    case TextureFormat::ETC2_RGBA8: internalFormat = 0x9278; break; // GL_COMPRESSED_RGBA8_ETC2_EAC
    case TextureFormat::ASTC_4x4: internalFormat = 0x93B0; break; // GL_COMPRESSED_RGBA_ASTC_4x4_KHR
    default: break;
    }
    if (internalFormat == 0) { glDeleteTextures(1, &texture); return kInvalidTexture; }

    glapi.CompressedTexImage2D(GL_TEXTURE_2D, 0, internalFormat, desc.width, desc.height, 0,
                               static_cast<GLsizei>(desc.dataSize), desc.data);
    GLenum err = glGetError();
    glBindTexture(GL_TEXTURE_2D, 0);
    if (err != GL_NO_ERROR) {
        glDeleteTextures(1, &texture);
        return kInvalidTexture;
    }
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
    shadowPass_ = false;
    shadowValid_ = false;
    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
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

void GLRenderer::setSunEnabled(bool enabled)
{
    if (sunEnabled_ == enabled) return;
    sunEnabled_ = enabled;
    lightingUploaded_ = false;
    shadowValid_ = false;
}

bool GLRenderer::beginShadowPass(const Vec3& focus, f32 radius)
{
    if (!ready_ || !sunEnabled_ || !shadowProgram_ || !shadowFbo_ || !shadowTexture_) return false;

    // One tight cascade around the player instead of a whole-world map: the
    // karts are the only moving casters, and the 256/512 px target keeps the
    // shadows soft and inexpensive without a geometry-heavy second pass.
    const f32 extent = clampf(radius, 8.0f, 45.0f);
    const Vec3 sun = normalize(Vec3(-0.42f, 0.80f, 0.43f));
    const Mat4 lightView = lookAt(focus + sun * 60.0f, focus, Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 lightProjection =
        ortho(-extent, extent, -extent, extent, 0.1f, 140.0f);
    lightViewProj_ = lightView * lightProjection;

    glapi.BindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, shadowSize_, shadowSize_);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    shadowPass_ = true;
    return true;
}

void GLRenderer::endShadowPass()
{
    if (!shadowPass_) return;
    shadowPass_ = false;
    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    shadowValid_ = true;

    glapi.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    glapi.ActiveTexture(GL_TEXTURE0);
}

void GLRenderer::drawMesh(MeshHandle mesh, const Mat4& model, const Material& material)
{
    if (!ready_ || mesh == kInvalidMesh || mesh > meshes_.size()) return;
    GpuMesh& gpu = meshes_[mesh - 1];
    if (!gpu.alive) return;

    if (shadowPass_) {
        glapi.UseProgram(shadowProgram_);
        glapi.UniformMatrix4fv(shadowViewProjLoc_, 1, GL_FALSE, lightViewProj_.m);
        glapi.UniformMatrix4fv(shadowModelLoc_, 1, GL_FALSE, model.m);
        glapi.BindVertexArray(gpu.vao);
        glDrawElements(GL_TRIANGLES, gpu.indexCount, GL_UNSIGNED_INT, nullptr);
        glapi.BindVertexArray(0);
        return;
    }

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
    // Lighting is constant for the whole frame; upload once. Turning the sun
    // off raises ambient slightly so the scene is still readable at night.
    if (!lightingUploaded_) {
        const f32 sunDir[3] = {-0.42f, 0.80f, 0.43f};
        const f32 sunColor[3] = {0.62f, 0.60f, 0.55f};
        const f32 noSunColor[3] = {0.0f, 0.0f, 0.0f};
        const f32 ambient[3] = {0.55f, 0.56f, 0.60f};
        const f32 noSunAmbient[3] = {0.76f, 0.77f, 0.80f};
        glapi.Uniform3fv(meshSunDirLoc_, 1, sunDir);
        glapi.Uniform3fv(meshSunColorLoc_, 1, sunEnabled_ ? sunColor : noSunColor);
        glapi.Uniform3fv(meshAmbientLoc_, 1, sunEnabled_ ? ambient : noSunAmbient);
        lightingUploaded_ = true;
    }

    const bool useShadow = sunEnabled_ && shadowValid_;
    glapi.Uniform1i(meshUseShadowLoc_, useShadow ? 1 : 0);
    if (useShadow) {
        glapi.UniformMatrix4fv(meshLightViewProjLoc_, 1, GL_FALSE, lightViewProj_.m);
        const f32 texel = 1.0f / static_cast<f32>(shadowSize_);
        glapi.Uniform2f(meshShadowTexelLoc_, texel, texel);
        glapi.ActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, shadowTexture_);
        glapi.ActiveTexture(GL_TEXTURE0);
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

bool GLRenderer::createFramebufferTexture(unsigned int& fbo, unsigned int& color,
                                          unsigned int& depth, int width, int height,
                                          std::string& error)
{
    if (width <= 0 || height <= 0) {
        error = "invalid framebuffer size";
        return false;
    }
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);

    glGenTextures(1, &depth);
    glBindTexture(GL_TEXTURE_2D, depth);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    glapi.GenFramebuffers(1, &fbo);
    glapi.BindFramebuffer(GL_FRAMEBUFFER, fbo);
    glapi.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glapi.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    const GLenum drawBuffer = GL_COLOR_ATTACHMENT0;
    glapi.DrawBuffers(1, &drawBuffer);
    const GLenum status = glapi.CheckFramebufferStatus(GL_FRAMEBUFFER);
    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        glapi.DeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &color);
        glDeleteTextures(1, &depth);
        fbo = color = depth = 0;
        error = "pseudo-3D framebuffer is incomplete";
        return false;
    }
    return true;
}

bool GLRenderer::createPseudo3DResources(std::string& error)
{
    if (pseudoFbo_) return true;
    const bool ok = createFramebufferTexture(pseudoFbo_, pseudoColor_, pseudoDepth_, pseudoWidth_,
                                             pseudoHeight_, error);
    return ok;
}

void GLRenderer::drawFullscreenQuad(unsigned int program)
{
    if (!fullscreenVao_ || !program) return;
    glapi.UseProgram(program);
    glapi.BindVertexArray(fullscreenVao_);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    glapi.BindVertexArray(0);
}

bool GLRenderer::beginPseudo3D()
{
    if (!ready_ || !pseudoFbo_ || !mode7Program_ || !trackMapReady_) return false;
    pseudoSavedView_ = view_;
    pseudoSavedProjection_ = projection_;
    pseudoSavedEye_ = cameraEye_;
    pseudoActive_ = true;

    glapi.BindFramebuffer(GL_FRAMEBUFFER, pseudoFbo_);
    glViewport(0, 0, pseudoWidth_, pseudoHeight_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    // glClear respects the depth mask, so enable writes for the clear or the
    // sprite pass inherits an undefined depth buffer and rejects every kart.
    glDepthMask(GL_TRUE);
    glClearColor(0.45f, 0.68f, 0.92f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDepthMask(GL_FALSE);
    return true;
}

void GLRenderer::drawPseudo3DFloor(const Pseudo3DView& view)
{
    if (!pseudoActive_ || !mode7Program_) return;

    // Build a level camera from the Mode 7 parameters so billboards drawn later
    // line up with the floor instead of using the pitched 3D chase camera.
    const f32 focal = maxf(view.focal, 0.1f);
    const f32 fov = 2.0f * std::atan(1.0f / focal);
    const Vec3 forward(std::sin(view.cameraYaw), 0.0f, std::cos(view.cameraYaw));
    const Mat4 pseudoView = lookAt(view.cameraPos, view.cameraPos + forward, Vec3(0, 1, 0));
    const Mat4 pseudoProjection = perspective(fov, maxf(view.aspect, 0.1f), 0.2f, 700.0f);
    setCamera(pseudoView, pseudoProjection, view.cameraPos);

    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    const f32 fog[3] = {view.fogColor.r, view.fogColor.g, view.fogColor.b};
    const f32 skyTop[3] = {view.skyTop.r, view.skyTop.g, view.skyTop.b};
    const f32 skyBottom[3] = {view.skyBottom.r, view.skyBottom.g, view.skyBottom.b};
    const f32 cam[3] = {view.cameraPos.x, view.cameraPos.y, view.cameraPos.z};
    const f32 trackMin[3] = {trackMin_.x, trackMin_.y, trackMin_.z};

    glapi.UseProgram(mode7Program_);
    glapi.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, trackTexture_);
    glapi.Uniform1i(mode7TrackLoc_, 0);
    glapi.Uniform3fv(mode7MinLoc_, 1, trackMin);
    glapi.Uniform1f(mode7SizeLoc_, trackSize_);
    glapi.Uniform3fv(mode7CamLoc_, 1, cam);
    glapi.Uniform1f(mode7YawLoc_, view.cameraYaw);
    glapi.Uniform1f(mode7FocalLoc_, focal);
    glapi.Uniform1f(mode7AspectLoc_, maxf(view.aspect, 0.1f));
    glapi.Uniform1f(mode7HorizonLoc_, clampf(view.horizon, 0.05f, 0.95f));
    glapi.Uniform3fv(mode7SkyTopLoc_, 1, skyTop);
    glapi.Uniform3fv(mode7SkyBottomLoc_, 1, skyBottom);
    glapi.Uniform3fv(mode7FogLoc_, 1, fog);
    glapi.Uniform1f(mode7FogDistanceLoc_, maxf(view.fogDistance, 1.0f));
    glapi.Uniform1i(mode7ScanlinesLoc_, view.scanlines ? 1 : 0);
    drawFullscreenQuad(mode7Program_);

    // Sprites are alpha cutouts drawn back-to-front by the game.
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    stats_.drawCalls += 1;
}

void GLRenderer::endPseudo3D()
{
    if (!pseudoActive_) return;
    pseudoActive_ = false;
    flushBatch();

    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const f32 windowAspect = height_ > 0 ? static_cast<f32>(width_) / static_cast<f32>(height_) : 1.0f;
    const f32 gameAspect = static_cast<f32>(pseudoWidth_) / static_cast<f32>(pseudoHeight_);
    f32 sx = 1.0f;
    f32 sy = 1.0f;
    if (windowAspect > gameAspect) {
        sx = gameAspect / windowAspect;
    } else {
        sy = windowAspect / gameAspect;
    }
    const Mat4 scale = Mat4::scale(Vec3(sx, sy, 1.0f));

    glapi.UseProgram(quadProgram_);
    glapi.UniformMatrix4fv(quadMvpLoc_, 1, GL_FALSE, scale.m);
    glapi.Uniform1i(quadUseTextureLoc_, 1);
    glapi.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, pseudoColor_);
    glapi.Uniform1i(quadTextureLoc_, 0);
    drawFullscreenQuad(quadProgram_);

    setCamera(pseudoSavedView_, pseudoSavedProjection_, pseudoSavedEye_);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

bool GLRenderer::bakeTrackMap(MeshHandle trackMesh, const Vec3& boundsMin,
                              const Vec3& boundsSize, int resolution)
{
    if (!ready_ || trackMesh == kInvalidMesh) return false;
    if (resolution <= 0) resolution = 1024;
    if (resolution > static_cast<int>(2048)) resolution = 2048;

    if (trackFbo_ && trackResolution_ != resolution) {
        glDeleteTextures(1, &trackTexture_);
        glDeleteTextures(1, &trackDepth_);
        glapi.DeleteFramebuffers(1, &trackFbo_);
        trackTexture_ = trackDepth_ = trackFbo_ = 0;
        trackMapReady_ = false;
    }
    if (!trackFbo_) {
        std::string error;
        if (!createFramebufferTexture(trackFbo_, trackTexture_, trackDepth_, resolution, resolution,
                                      error)) {
            log::error(error);
            return false;
        }
        trackResolution_ = resolution;
    }

    const f32 halfExtent = maxf(maxf(boundsSize.x, boundsSize.z) * 0.5f, 1.0f);
    const Vec3 center(boundsMin.x + boundsSize.x * 0.5f, 0.0f,
                      boundsMin.z + boundsSize.z * 0.5f);
    trackMin_ = Vec3(center.x - halfExtent, 0.0f, center.z - halfExtent);
    trackSize_ = halfExtent * 2.0f;

    const Mat4 savedView = view_;
    const Mat4 savedProjection = projection_;
    const Vec3 savedEye = cameraEye_;

    glapi.BindFramebuffer(GL_FRAMEBUFFER, trackFbo_);
    glViewport(0, 0, trackResolution_, trackResolution_);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(0.24f, 0.38f, 0.20f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const Vec3 eye(center.x, 300.0f, center.z);
    const Mat4 bakeView = lookAt(eye, center, Vec3(0.0f, 0.0f, -1.0f));
    const Mat4 bakeProjection = ortho(-halfExtent, halfExtent, -halfExtent, halfExtent, 0.1f, 600.0f);
    setCamera(bakeView, bakeProjection, eye);

    Material flat;
    flat.unlit = true;
    flat.tint = Color(1, 1, 1, 1);
    drawMesh(trackMesh, Mat4::identity(), flat);

    log::info("pseudo-3D track map baked: size=" + std::to_string(resolution) +
              " extent=" + std::to_string(static_cast<double>(halfExtent) * 2.0));

    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    setCamera(savedView, savedProjection, savedEye);
    trackMapReady_ = true;
    return true;
}

bool GLRenderer::beginSpriteBake(int cells, int cellSize)
{
    if (!ready_ || cells <= 0 || cellSize <= 0) return false;
    if (spriteBaking_) endSpriteBake();

    const int width = cells * cellSize;
    std::string error;
    if (!createFramebufferTexture(spriteFbo_, spriteColor_, spriteDepth_, width, cellSize,
                                  error)) {
        log::error(error);
        return false;
    }
    spriteCells_ = cells;
    spriteCellSize_ = cellSize;
    spriteBaking_ = true;

    glapi.BindFramebuffer(GL_FRAMEBUFFER, spriteFbo_);
    glViewport(0, 0, width, cellSize);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return true;
}

void GLRenderer::setSpriteBakeCell(int index, const Mat4& projection)
{
    if (!spriteBaking_ || index < 0 || index >= spriteCells_) return;
    glViewport(index * spriteCellSize_, 0, spriteCellSize_, spriteCellSize_);
    viewProj_ = projection;
}

TextureHandle GLRenderer::endSpriteBake()
{
    if (!spriteBaking_) return kInvalidTexture;
    spriteBaking_ = false;
    glapi.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    viewProj_ = view_ * projection_;

    const unsigned int color = spriteColor_;
    spriteColor_ = 0;
    glapi.DeleteFramebuffers(1, &spriteFbo_);
    spriteFbo_ = 0;
    if (spriteDepth_) glDeleteTextures(1, &spriteDepth_);
    spriteDepth_ = 0;

    if (!color) return kInvalidTexture;
    textures_.push_back(color);
    return static_cast<TextureHandle>(textures_.size());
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
