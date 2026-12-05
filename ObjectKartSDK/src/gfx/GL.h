#pragma once

#include <GL/gl.h>
#include <cstddef>

#ifndef APIENTRY
#define APIENTRY __stdcall
#endif

typedef char GLchar;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

// MinGW ships only GL 1.1 headers, so the OpenGL 3.3 entry points the preview
// needs are resolved through SDL_GL_GetProcAddress at start-up.
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif

#define SDK_GL_FUNCTIONS(X)                                                              \
    X(void, glGenVertexArrays, (GLsizei, GLuint*))                                       \
    X(void, glBindVertexArray, (GLuint))                                                 \
    X(void, glDeleteVertexArrays, (GLsizei, const GLuint*))                              \
    X(void, glGenBuffers, (GLsizei, GLuint*))                                            \
    X(void, glBindBuffer, (GLenum, GLuint))                                              \
    X(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum))                     \
    X(void, glDeleteBuffers, (GLsizei, const GLuint*))                                   \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, glEnableVertexAttribArray, (GLuint))                                         \
    X(GLuint, glCreateShader, (GLenum))                                                  \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*))       \
    X(void, glCompileShader, (GLuint))                                                   \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*))                                     \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                    \
    X(GLuint, glCreateProgram, (void))                                                   \
    X(void, glAttachShader, (GLuint, GLuint))                                            \
    X(void, glLinkProgram, (GLuint))                                                     \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint*))                                    \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                   \
    X(void, glDeleteShader, (GLuint))                                                    \
    X(void, glDeleteProgram, (GLuint))                                                   \
    X(void, glUseProgram, (GLuint))                                                      \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar*))                              \
    X(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*))             \
    X(void, glUniform1i, (GLint, GLint))                                                 \
    X(void, glUniform1f, (GLint, GLfloat))                                               \
    X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))                    \
    X(void, glActiveTexture, (GLenum))                                                   \
    X(void, glGenerateMipmap, (GLenum))                                                  \
    X(void, glGenFramebuffers, (GLsizei, GLuint*))                                       \
    X(void, glBindFramebuffer, (GLenum, GLuint))                                         \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))             \
    X(GLenum, glCheckFramebufferStatus, (GLenum))                                        \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint*))                              \
    X(void, glGenRenderbuffers, (GLsizei, GLuint*))                                      \
    X(void, glBindRenderbuffer, (GLenum, GLuint))                                        \
    X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei))                   \
    X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))                 \
    X(void, glDeleteRenderbuffers, (GLsizei, const GLuint*))

#define SDK_DECLARE_GL(ret, name, args)                                                  \
    typedef ret(APIENTRY* PFN_##name) args;                                              \
    extern PFN_##name name;
SDK_GL_FUNCTIONS(SDK_DECLARE_GL)
#undef SDK_DECLARE_GL

namespace sdkgl {
// `getProcAddress` is normally SDL_GL_GetProcAddress.
bool load(void* (*getProcAddress)(const char* name));
} // namespace sdkgl
