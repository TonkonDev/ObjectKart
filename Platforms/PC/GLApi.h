#pragma once

#ifdef __EMSCRIPTEN__
// Web build: WebGL2 is exposed through Emscripten's OpenGL ES 3.0 headers,
// which already declare every entry point this renderer uses.
#include <GLES3/gl3.h>
#include <cstddef>
#ifndef APIENTRY
#define APIENTRY
#endif
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <GL/gl.h>
#include <cstddef>

#ifndef GL_VERSION_2_0
typedef char GLchar;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::ptrdiff_t GLintptr;
#endif

// Constants introduced after OpenGL 1.1 (MinGW's gl.h stops there).
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_TEXTURE1
#define GL_TEXTURE1 0x84C1
#endif
#ifndef GL_TEXTURE2
#define GL_TEXTURE2 0x84C2
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_UNSIGNED_SHORT_5_6_5
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#endif
#ifndef GL_UNSIGNED_SHORT_4_4_4_4
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#endif
#ifndef GL_UNSIGNED_SHORT_5_5_5_1
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#endif
#ifndef GL_LEQUAL
#define GL_LEQUAL 0x0203
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_TEXTURE_COMPARE_MODE
#define GL_TEXTURE_COMPARE_MODE 0x884C
#endif
#ifndef GL_TEXTURE_COMPARE_FUNC
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#endif
#ifndef GL_COMPARE_REF_TO_TEXTURE
#define GL_COMPARE_REF_TO_TEXTURE 0x884E
#endif
#ifndef GL_NONE
#define GL_NONE 0
#endif

#endif // !__EMSCRIPTEN__

namespace ok {

using PGL_GetString = const GLubyte* (APIENTRY*)(GLenum);
using PGL_GenVertexArrays = void (APIENTRY*)(GLsizei, GLuint*);
using PGL_BindVertexArray = void (APIENTRY*)(GLuint);
using PGL_DeleteVertexArrays = void (APIENTRY*)(GLsizei, const GLuint*);
using PGL_GenBuffers = void (APIENTRY*)(GLsizei, GLuint*);
using PGL_BindBuffer = void (APIENTRY*)(GLenum, GLuint);
using PGL_BufferData = void (APIENTRY*)(GLenum, GLsizeiptr, const void*, GLenum);
using PGL_DeleteBuffers = void (APIENTRY*)(GLsizei, const GLuint*);
using PGL_EnableVertexAttribArray = void (APIENTRY*)(GLuint);
using PGL_VertexAttribPointer = void (APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
using PGL_CreateShader = GLuint (APIENTRY*)(GLenum);
using PGL_ShaderSource = void (APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PGL_CompileShader = void (APIENTRY*)(GLuint);
using PGL_GetShaderiv = void (APIENTRY*)(GLuint, GLenum, GLint*);
using PGL_GetShaderInfoLog = void (APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PGL_DeleteShader = void (APIENTRY*)(GLuint);
using PGL_CreateProgram = GLuint (APIENTRY*)();
using PGL_AttachShader = void (APIENTRY*)(GLuint, GLuint);
using PGL_LinkProgram = void (APIENTRY*)(GLuint);
using PGL_GetProgramiv = void (APIENTRY*)(GLuint, GLenum, GLint*);
using PGL_GetProgramInfoLog = void (APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PGL_UseProgram = void (APIENTRY*)(GLuint);
using PGL_DeleteProgram = void (APIENTRY*)(GLuint);
using PGL_GetUniformLocation = GLint (APIENTRY*)(GLuint, const GLchar*);
using PGL_Uniform1i = void (APIENTRY*)(GLint, GLint);
using PGL_Uniform1f = void (APIENTRY*)(GLint, GLfloat);
using PGL_Uniform3fv = void (APIENTRY*)(GLint, GLsizei, const GLfloat*);
using PGL_Uniform4fv = void (APIENTRY*)(GLint, GLsizei, const GLfloat*);
using PGL_UniformMatrix4fv = void (APIENTRY*)(GLint, GLsizei, GLboolean, const GLfloat*);
using PGL_ActiveTexture = void (APIENTRY*)(GLenum);
using PGL_GenerateMipmap = void (APIENTRY*)(GLenum);
using PGL_GenFramebuffers = void (APIENTRY*)(GLsizei, GLuint*);
using PGL_BindFramebuffer = void (APIENTRY*)(GLenum, GLuint);
using PGL_DeleteFramebuffers = void (APIENTRY*)(GLsizei, const GLuint*);
using PGL_FramebufferTexture2D = void (APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using PGL_CheckFramebufferStatus = GLenum (APIENTRY*)(GLenum);
using PGL_DrawBuffers = void (APIENTRY*)(GLsizei, const GLenum*);
using PGL_ReadBuffer = void (APIENTRY*)(GLenum);
using PGL_Uniform2f = void (APIENTRY*)(GLint, GLfloat, GLfloat);
using PGL_CompressedTexImage2D = void (APIENTRY*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void*);

struct GLApi {
    PGL_GenVertexArrays GenVertexArrays = nullptr;
    PGL_BindVertexArray BindVertexArray = nullptr;
    PGL_DeleteVertexArrays DeleteVertexArrays = nullptr;
    PGL_GenBuffers GenBuffers = nullptr;
    PGL_BindBuffer BindBuffer = nullptr;
    PGL_BufferData BufferData = nullptr;
    PGL_DeleteBuffers DeleteBuffers = nullptr;
    PGL_EnableVertexAttribArray EnableVertexAttribArray = nullptr;
    PGL_VertexAttribPointer VertexAttribPointer = nullptr;
    PGL_CreateShader CreateShader = nullptr;
    PGL_ShaderSource ShaderSource = nullptr;
    PGL_CompileShader CompileShader = nullptr;
    PGL_GetShaderiv GetShaderiv = nullptr;
    PGL_GetShaderInfoLog GetShaderInfoLog = nullptr;
    PGL_DeleteShader DeleteShader = nullptr;
    PGL_CreateProgram CreateProgram = nullptr;
    PGL_AttachShader AttachShader = nullptr;
    PGL_LinkProgram LinkProgram = nullptr;
    PGL_GetProgramiv GetProgramiv = nullptr;
    PGL_GetProgramInfoLog GetProgramInfoLog = nullptr;
    PGL_UseProgram UseProgram = nullptr;
    PGL_DeleteProgram DeleteProgram = nullptr;
    PGL_GetUniformLocation GetUniformLocation = nullptr;
    PGL_Uniform1i Uniform1i = nullptr;
    PGL_Uniform1f Uniform1f = nullptr;
    PGL_Uniform3fv Uniform3fv = nullptr;
    PGL_Uniform4fv Uniform4fv = nullptr;
    PGL_UniformMatrix4fv UniformMatrix4fv = nullptr;
    PGL_ActiveTexture ActiveTexture = nullptr;
    PGL_GenerateMipmap GenerateMipmap = nullptr;
    PGL_GenFramebuffers GenFramebuffers = nullptr;
    PGL_BindFramebuffer BindFramebuffer = nullptr;
    PGL_DeleteFramebuffers DeleteFramebuffers = nullptr;
    PGL_FramebufferTexture2D FramebufferTexture2D = nullptr;
    PGL_CheckFramebufferStatus CheckFramebufferStatus = nullptr;
    PGL_DrawBuffers DrawBuffers = nullptr;
    PGL_ReadBuffer ReadBuffer = nullptr;
    PGL_Uniform2f Uniform2f = nullptr;
    PGL_CompressedTexImage2D CompressedTexImage2D = nullptr;

    bool loaded = false;
};

extern GLApi glapi;

} // namespace ok
