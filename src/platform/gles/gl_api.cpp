// SPDX-License-Identifier: CC0-1.0
#include "gl_api.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mscharged::gles {

Api gl;
Caps caps;

const char* Api::Load(void* (*getProc)(const char*)) {
#define GLES_LOAD(ret, name, args) \
    name = reinterpret_cast<decltype(name)>(getProc("gl" #name)); \
    if (name == nullptr) return "gl" #name;
    GLES_FUNCTIONS(GLES_LOAD)
#undef GLES_LOAD
    return nullptr;
}

void ReadCaps(void* (*getProc)(const char*)) {
    const auto copy = [](char* out, size_t size, GLenum name) {
        const auto* text = reinterpret_cast<const char*>(gl.GetString(name));
        std::snprintf(out, size, "%s", text ? text : "unknown");
    };
    caps = {};
    copy(caps.vendor, sizeof caps.vendor, GL_VENDOR);
    copy(caps.renderer, sizeof caps.renderer, GL_RENDERER);
    copy(caps.version, sizeof caps.version, GL_VERSION);
    gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &caps.maxTextureSize);
    gl.GetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &caps.uniformOffsetAlignment);
    gl.GetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &caps.programBinaryFormats);
    GLint count = 0;
    gl.GetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const auto* name = reinterpret_cast<const char*>(gl.GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (!name) continue;
        if (!std::strcmp(name, "GL_EXT_texture_compression_s3tc")) caps.s3tc = true;
        if (!std::strcmp(name, "GL_EXT_texture_filter_anisotropic")) caps.anisotropic = true;
        if (!std::strcmp(name, "GL_EXT_clip_control")) caps.clipControl = true;
    }
    if (caps.anisotropic) {
        GLint most = 1;
        gl.GetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &most);
        caps.maxAnisotropy = static_cast<float>(std::max(1, most));
    }
    if (caps.clipControl) {
        gl.ClipControl = reinterpret_cast<decltype(gl.ClipControl)>(getProc("glClipControlEXT"));
        caps.clipControl = gl.ClipControl != nullptr;
    }
}

} // namespace mscharged::gles
