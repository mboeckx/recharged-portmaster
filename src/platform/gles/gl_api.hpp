// SPDX-License-Identifier: CC0-1.0
// OpenGL ES 3.1 entry points of the GLES WebGPU backend, loaded through SDL so
// that the program links neither EGL nor GLES.
#pragma once

#include <GLES3/gl31.h>
#include <GLES2/gl2ext.h>

namespace mscharged::gles {

// clang-format off
#define GLES_FUNCTIONS(X) \
    X(void, ActiveTexture, (GLenum)) \
    X(void, AttachShader, (GLuint, GLuint)) \
    X(void, BindBuffer, (GLenum, GLuint)) \
    X(void, BindBufferRange, (GLenum, GLuint, GLuint, GLintptr, GLsizeiptr)) \
    X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, BindSampler, (GLuint, GLuint)) \
    X(void, BindTexture, (GLenum, GLuint)) \
    X(void, BindVertexArray, (GLuint)) \
    X(void, BlendColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, BlendEquationSeparate, (GLenum, GLenum)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*)) \
    X(GLenum, CheckFramebufferStatus, (GLenum)) \
    X(void, ClearBufferfi, (GLenum, GLint, GLfloat, GLint)) \
    X(void, ClearBufferfv, (GLenum, GLint, const GLfloat*)) \
    X(void, ClearBufferiv, (GLenum, GLint, const GLint*)) \
    X(void, ClearBufferuiv, (GLenum, GLint, const GLuint*)) \
    X(GLenum, ClientWaitSync, (GLsync, GLbitfield, GLuint64)) \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, CompileShader, (GLuint)) \
    X(void, CompressedTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const void*)) \
    X(GLuint, CreateProgram, (void)) \
    X(GLuint, CreateShader, (GLenum)) \
    X(void, CullFace, (GLenum)) \
    X(void, DeleteBuffers, (GLsizei, const GLuint*)) \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint*)) \
    X(void, DeleteProgram, (GLuint)) \
    X(void, DeleteSamplers, (GLsizei, const GLuint*)) \
    X(void, DeleteShader, (GLuint)) \
    X(void, DetachShader, (GLuint, GLuint)) \
    X(void, DeleteSync, (GLsync)) \
    X(void, DeleteTextures, (GLsizei, const GLuint*)) \
    X(void, DepthFunc, (GLenum)) \
    X(void, DepthMask, (GLboolean)) \
    X(void, DepthRangef, (GLfloat, GLfloat)) \
    X(void, Disable, (GLenum)) \
    X(void, DisableVertexAttribArray, (GLuint)) \
    X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei)) \
    X(void, DrawBuffers, (GLsizei, const GLenum*)) \
    X(void, DrawElements, (GLenum, GLsizei, GLenum, const void*)) \
    X(void, DrawElementsInstanced, (GLenum, GLsizei, GLenum, const void*, GLsizei)) \
    X(void, Enable, (GLenum)) \
    X(void, EnableVertexAttribArray, (GLuint)) \
    X(GLsync, FenceSync, (GLenum, GLbitfield)) \
    X(void, Finish, (void)) \
    X(void, Flush, (void)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void, FramebufferTextureLayer, (GLenum, GLenum, GLuint, GLint, GLint)) \
    X(void, FrontFace, (GLenum)) \
    X(void, GenBuffers, (GLsizei, GLuint*)) \
    X(void, GenFramebuffers, (GLsizei, GLuint*)) \
    X(void, GenSamplers, (GLsizei, GLuint*)) \
    X(void, GenTextures, (GLsizei, GLuint*)) \
    X(void, GenVertexArrays, (GLsizei, GLuint*)) \
    X(GLenum, GetError, (void)) \
    X(void, GetIntegerv, (GLenum, GLint*)) \
    X(void, GetProgramBinary, (GLuint, GLsizei, GLsizei*, GLenum*, void*)) \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, GetShaderiv, (GLuint, GLenum, GLint*)) \
    X(const GLubyte*, GetString, (GLenum)) \
    X(const GLubyte*, GetStringi, (GLenum, GLuint)) \
    X(GLint, GetUniformLocation, (GLuint, const GLchar*)) \
    X(void, InvalidateFramebuffer, (GLenum, GLsizei, const GLenum*)) \
    X(void, LinkProgram, (GLuint)) \
    X(void, PixelStorei, (GLenum, GLint)) \
    X(void, PolygonOffset, (GLfloat, GLfloat)) \
    X(void, ProgramBinary, (GLuint, GLenum, const void*, GLsizei)) \
    X(void, ProgramParameteri, (GLuint, GLenum, GLint)) \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
    X(void, SamplerParameterf, (GLuint, GLenum, GLfloat)) \
    X(void, SamplerParameteri, (GLuint, GLenum, GLint)) \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, StencilFuncSeparate, (GLenum, GLenum, GLint, GLuint)) \
    X(void, StencilMask, (GLuint)) \
    X(void, StencilOpSeparate, (GLenum, GLenum, GLenum, GLenum)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, TexStorage2D, (GLenum, GLsizei, GLenum, GLsizei, GLsizei)) \
    X(void, TexStorage3D, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei)) \
    X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
    X(void, TexSubImage3D, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
    X(void, Uniform1uiv, (GLint, GLsizei, const GLuint*)) \
    X(void, Uniform4uiv, (GLint, GLsizei, const GLuint*)) \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, UseProgram, (GLuint)) \
    X(void, VertexAttribDivisor, (GLuint, GLuint)) \
    X(void, VertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void*)) \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))
// clang-format on

struct Api {
#define GLES_DECLARE(ret, name, args) ret(GL_APIENTRY* name) args = nullptr;
    GLES_FUNCTIONS(GLES_DECLARE)
#undef GLES_DECLARE
    // GL_EXT_clip_control, where the driver has it: depth stays 0 to 1.
    void(GL_APIENTRY* ClipControl)(GLenum, GLenum) = nullptr;

    // Fills every pointer; the name of the first one missing, or null.
    const char* Load(void* (*getProc)(const char*));
};

extern Api gl;

struct Caps {
    bool s3tc = false;
    bool anisotropic = false;
    bool clipControl = false;
    int programBinaryFormats = 0;
    int maxTextureSize = 4096;
    int uniformOffsetAlignment = 256;
    float maxAnisotropy = 1.0f;
    char vendor[64]{};
    char renderer[128]{};
    char version[128]{};
};

extern Caps caps;

// With a current context: reads the driver's name, limits and extensions.
void ReadCaps(void* (*getProc)(const char*));

} // namespace mscharged::gles
