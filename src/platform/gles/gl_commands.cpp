// SPDX-License-Identifier: CC0-1.0
// The recorded commands, run on the GL thread.
#include "gl_device.hpp"

#include <SDL2/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mscharged::gles {
namespace {

constexpr uint32_t kUnits = 32;
constexpr uint32_t kUboSlots = 24;

// What the context has bound; a call is made only for a change.
struct State {
    GLuint program = 0;
    uint32_t activeUnit = 0;
    std::array<GLuint, kUnits> textures{};
    std::array<GLenum, kUnits> targets{};
    std::array<GLuint, kUnits> samplers{};
    struct Ubo {
        GLuint name = 0;
        GLintptr offset = 0;
        GLsizeiptr size = 0;
    };
    std::array<Ubo, kUboSlots> ubos{};
    GLuint arrayBuffer = 0, elementBuffer = 0;
    int cull = -1, front = -1, depthTest = -1, depthWrite = -1, blend = -1, stencil = -1, offset = -1;
    GLenum depthFunc = 0;
    float bias = 0, slope = 0;
    GLenum equations[2]{};
    GLenum factors[4]{};
    int colorMask = -1;
    uint32_t attributes = 0;
};
State s;
GLuint g_vao = 0;
GLuint g_copyRead = 0, g_copyDraw = 0;

struct Framebuffer {
    GLuint name = 0;
    std::array<GLuint, 5> textures{}; // colours, then depth
};
std::unordered_map<uint64_t, Framebuffer> g_framebuffers;

struct Statistics {
    bool on = false;
    uint32_t draws = 0, passes = 0, copies = 0, frames = 0;
    uint64_t uploaded = 0;
    std::chrono::nanoseconds busy{}, swap{};
    std::chrono::steady_clock::time_point start;
    std::chrono::seconds period{10};
} g_stats;

// Over the whole run.
struct Totals {
    std::atomic<uint32_t> programs{0};
    std::atomic<int64_t> loading{0}; // ns, on all threads
    std::chrono::nanoseconds waited{}; // the GL thread's part
    int64_t textures = 0, textureBytes = 0;
} g_totals;

// Kilobytes from a file of /proc, whose lines read "Name:   123 kB"; 0 without.
long ProcKilobytes(const char* path, const char* name) {
    std::FILE* file = std::fopen(path, "r");
    if (!file) return 0;
    char line[160];
    long value = 0;
    const size_t length = std::strlen(name);
    while (std::fgets(line, sizeof line, file)) {
        if (std::strncmp(line, name, length) == 0 && line[length] == ':') {
            value = std::strtol(line + length + 1, nullptr, 10);
            break;
        }
    }
    std::fclose(file);
    return value;
}

void Toggle(int& state, GLenum capability, bool on) {
    if (state == static_cast<int>(on)) return;
    state = on;
    on ? gl.Enable(capability) : gl.Disable(capability);
}

void ActiveUnit(uint32_t unit) {
    if (s.activeUnit == unit) return;
    s.activeUnit = unit;
    gl.ActiveTexture(GL_TEXTURE0 + unit);
}

void BindTexture(uint32_t unit, GLenum target, GLuint name) {
    if (s.textures[unit] == name && s.targets[unit] == target) return;
    ActiveUnit(unit);
    if (s.textures[unit] && s.targets[unit] != target) gl.BindTexture(s.targets[unit], 0);
    gl.BindTexture(target, name);
    s.textures[unit] = name;
    s.targets[unit] = target;
}

void BindSampler(uint32_t unit, GLuint name) {
    if (s.samplers[unit] == name) return;
    s.samplers[unit] = name;
    gl.BindSampler(unit, name);
}

void ColorMask(uint8_t mask) {
    if (s.colorMask == mask) return;
    s.colorMask = mask;
    gl.ColorMask((mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0);
}

void DepthWrite(bool on) {
    if (s.depthWrite == static_cast<int>(on)) return;
    s.depthWrite = on;
    gl.DepthMask(on);
}

GLuint GetFramebuffer(const RenderPass& pass) {
    if (!pass.colors.empty() && pass.colors[0].view && pass.colors[0].view->texture->window) return 0;
    std::array<uint32_t, 12> key{};
    std::array<GLuint, 5> textures{};
    size_t n = 0;
    const size_t colors = std::min<size_t>(pass.colors.size(), 4);
    for (size_t i = 0; i < colors; ++i) {
        if (const auto* view = pass.colors[i].view.get()) {
            textures[i] = view->texture->name;
            key[n] = view->texture->name;
            key[n + 1] = view->baseMip | view->baseLayer << 8;
        }
        n += 2;
    }
    if (pass.depth) {
        textures[4] = pass.depth->texture->name;
        key[8] = pass.depth->texture->name;
        key[9] = pass.depth->baseMip | pass.depth->baseLayer << 8;
    }
    key[10] = static_cast<uint32_t>(colors);
    auto& framebuffer = g_framebuffers[HashBytes(key.data(), sizeof key)];
    if (framebuffer.name) return framebuffer.name;
    framebuffer.textures = textures;
    gl.GenFramebuffers(1, &framebuffer.name);
    gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer.name);
    const auto attach = [](GLenum point, const TextureView& view) {
        const auto& texture = *view.texture.get();
        if (texture.target == GL_TEXTURE_2D) {
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_2D, texture.name,
                                    static_cast<GLint>(view.baseMip));
        } else {
            gl.FramebufferTextureLayer(GL_FRAMEBUFFER, point, texture.name, static_cast<GLint>(view.baseMip),
                                       static_cast<GLint>(view.baseLayer));
        }
    };
    std::array<GLenum, 4> buffers{GL_NONE, GL_NONE, GL_NONE, GL_NONE};
    for (size_t i = 0; i < colors; ++i) {
        if (!pass.colors[i].view) continue;
        buffers[i] = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i);
        attach(buffers[i], *pass.colors[i].view.get());
    }
    if (pass.depth) {
        const bool stencil = pass.depth->texture->info->kind == FormatInfo::Kind::DepthStencil;
        attach(stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, *pass.depth.get());
    }
    gl.DrawBuffers(static_cast<GLsizei>(std::max<size_t>(colors, 1)), buffers.data());
    if (const GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER); status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "[gles] framebuffer is incomplete (0x%04x)\n", status);
    }
    return framebuffer.name;
}

void ApplyPipeline(const RenderPipeline& p, bool flip, uint32_t stencilReference) {
    if (s.program != p.program->name) {
        s.program = p.program->name;
        gl.UseProgram(s.program);
    }
    // Clip-space Y is turned for textures, which turns the winding too.
    const float side = flip ? -1.0f : 1.0f;
    if (p.program->flip != side && p.program->clipFix >= 0) {
        p.program->flip = side;
        if (caps.clipControl) gl.Uniform4f(p.program->clipFix, side, 1.0f, 0.0f, 0.0f);
        else gl.Uniform4f(p.program->clipFix, side, 2.0f, -1.0f, 0.0f);
    }
    const int front = p.frontCw != flip ? GL_CW : GL_CCW;
    if (s.front != front) {
        s.front = front;
        gl.FrontFace(static_cast<GLenum>(front));
    }
    if (s.cull != static_cast<int>(p.cull)) {
        if (p.cull == GL_NONE) gl.Disable(GL_CULL_FACE);
        else {
            if (s.cull == GL_NONE || s.cull < 0) gl.Enable(GL_CULL_FACE);
            gl.CullFace(p.cull);
        }
        s.cull = static_cast<int>(p.cull);
    }
    Toggle(s.depthTest, GL_DEPTH_TEST, p.depthTest);
    if (p.depthTest) {
        if (s.depthFunc != p.depthFunc) gl.DepthFunc(s.depthFunc = p.depthFunc);
        DepthWrite(p.depthWrite);
    }
    const bool offset = p.depthBias != 0 || p.depthBiasSlope != 0;
    Toggle(s.offset, GL_POLYGON_OFFSET_FILL, offset);
    if (offset && (s.bias != p.depthBias || s.slope != p.depthBiasSlope)) {
        gl.PolygonOffset(s.slope = p.depthBiasSlope, s.bias = p.depthBias);
    }
    Toggle(s.stencil, GL_STENCIL_TEST, p.stencil);
    if (p.stencil) {
        const GLenum sides[2]{GL_FRONT, GL_BACK};
        for (int i = 0; i < 2; ++i) {
            const auto& face = p.faces[i];
            gl.StencilFuncSeparate(sides[i], face.func, static_cast<GLint>(stencilReference), p.stencilRead);
            gl.StencilOpSeparate(sides[i], face.fail, face.depthFail, face.pass);
        }
        gl.StencilMask(p.stencilWrite);
    }
    ColorMask(p.colorMask);
    Toggle(s.blend, GL_BLEND, p.blend);
    if (p.blend) {
        if (s.equations[0] != p.colorEquation || s.equations[1] != p.alphaEquation) {
            gl.BlendEquationSeparate(s.equations[0] = p.colorEquation, s.equations[1] = p.alphaEquation);
        }
        if (s.factors[0] != p.colorSrc || s.factors[1] != p.colorDst || s.factors[2] != p.alphaSrc ||
            s.factors[3] != p.alphaDst) {
            gl.BlendFuncSeparate(s.factors[0] = p.colorSrc, s.factors[1] = p.colorDst, s.factors[2] = p.alphaSrc,
                                 s.factors[3] = p.alphaDst);
        }
    }
}

void ApplyView(uint32_t unit, const TextureView& view) {
    auto& texture = *view.texture.get();
    BindTexture(unit, texture.target, texture.name);
    // Mip range and swizzle belong to the texture in ES; views of one texture
    // that differ take turns.
    const auto baseMip = static_cast<GLint>(view.baseMip);
    const auto maxMip = static_cast<GLint>(view.baseMip + view.mips - 1);
    if (texture.baseMip != baseMip) {
        ActiveUnit(unit);
        gl.TexParameteri(texture.target, GL_TEXTURE_BASE_LEVEL, texture.baseMip = baseMip);
    }
    if (texture.maxMip != maxMip) {
        ActiveUnit(unit);
        gl.TexParameteri(texture.target, GL_TEXTURE_MAX_LEVEL, texture.maxMip = maxMip);
    }
    if (texture.swizzle != view.swizzle) {
        ActiveUnit(unit);
        constexpr GLenum names[4]{GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B,
                                  GL_TEXTURE_SWIZZLE_A};
        for (size_t i = 0; i < 4; ++i) {
            if (texture.swizzle[i] != view.swizzle[i]) gl.TexParameteri(texture.target, names[i], view.swizzle[i]);
        }
        texture.swizzle = view.swizzle;
    }
}

struct Groups {
    std::array<const BindGroup*, 4> group{};
    std::array<std::array<uint32_t, 4>, 4> offsets{};
};

// The constants a program reads from its uniform buffers as plain uniforms.
void ApplyConstants(Program& program, const Groups& groups, uint32_t dirty) {
    for (auto& constants : program.constants) {
        if (constants.location < 0) continue;
        bool changed = !constants.set;
        for (const auto& range : constants.ranges) {
            if ((dirty >> range.group & 1) == 0 || !groups.group[range.group & 3]) continue;
            const auto* entry = groups.group[range.group & 3]->Find(range.binding);
            if (!entry || !entry->buffer) continue;
            const auto& bytes = entry->buffer->uniforms;
            const uint64_t offset =
                entry->offset + (entry->dynamicIndex >= 0 ? groups.offsets[range.group & 3][entry->dynamicIndex & 3] : 0);
            for (uint32_t i = range.first; i < range.first + range.count; ++i) {
                const uint64_t at = offset + uint64_t{constants.indices[i]} * 16;
                std::array<uint32_t, 4> value{};
                if (at < bytes.size()) std::memcpy(value.data(), bytes.data() + at, std::min<uint64_t>(16, bytes.size() - at));
                uint32_t* have = constants.values.data() + size_t{i} * 4;
                if (std::memcmp(have, value.data(), 16) != 0) {
                    std::memcpy(have, value.data(), 16);
                    changed = true;
                }
            }
        }
        if (!changed) continue;
        gl.Uniform4uiv(constants.location, static_cast<GLsizei>(constants.indices.size()), constants.values.data());
        constants.set = true;
    }
}

// `dirty`: the groups set since the last draw, all of them with a new program.
void ApplyGroups(const Program& program, const Groups& groups, uint32_t dirty) {
    for (const auto& ubo : program.ubos) {
        if ((dirty >> ubo.group & 1) == 0 || !groups.group[ubo.group]) continue;
        const auto* entry = groups.group[ubo.group]->Find(ubo.binding);
        if (!entry || !entry->buffer || !entry->buffer->name) continue;
        const auto& buffer = *entry->buffer.get();
        const uint64_t offset =
            entry->offset + (entry->dynamicIndex >= 0 ? groups.offsets[ubo.group][entry->dynamicIndex & 3] : 0);
        if (offset >= buffer.allocated) continue;
        const uint64_t left = buffer.allocated - offset;
        const State::Ubo want{buffer.name, static_cast<GLintptr>(offset),
                              static_cast<GLsizeiptr>(std::min(entry->size, left))};
        auto& have = s.ubos[ubo.slot];
        if (have.name == want.name && have.offset == want.offset && have.size == want.size) continue;
        have = want;
        gl.BindBufferRange(GL_UNIFORM_BUFFER, ubo.slot, want.name, want.offset, want.size);
    }
    for (const auto& texture : program.textures) {
        if (dirty >> texture.texGroup & 1 && groups.group[texture.texGroup]) {
            const auto* entry = groups.group[texture.texGroup]->Find(texture.texBinding);
            if (entry && entry->buffer) {
                const auto& rows = entry->buffer->storage[entry->buffer->storageIndex];
                BindTexture(texture.unit, GL_TEXTURE_2D, rows.name);
            } else if (entry && entry->view) {
                ApplyView(texture.unit, *entry->view.get());
            }
        }
        if (texture.noSampler) {
            BindSampler(texture.unit, 0);
        } else if (dirty >> texture.sampGroup & 1 && groups.group[texture.sampGroup]) {
            const auto* entry = groups.group[texture.sampGroup]->Find(texture.sampBinding);
            if (entry && entry->sampler) BindSampler(texture.unit, entry->sampler->name);
        }
    }
}

struct VertexBuffer {
    GLuint name = 0;
    uint64_t offset = 0;
};

void ApplyAttributes(const RenderPipeline& p, const std::array<VertexBuffer, 8>& buffers) {
    uint32_t used = 0;
    for (const auto& a : p.attributes) {
        const auto& buffer = buffers[a.buffer & 7];
        used |= 1u << a.location;
        if (s.arrayBuffer != buffer.name) gl.BindBuffer(GL_ARRAY_BUFFER, s.arrayBuffer = buffer.name);
        const auto* pointer = reinterpret_cast<const void*>(static_cast<uintptr_t>(buffer.offset + a.offset));
        if (a.integer) {
            gl.VertexAttribIPointer(a.location, a.components, a.type, static_cast<GLsizei>(a.stride), pointer);
        } else {
            gl.VertexAttribPointer(a.location, a.components, a.type, a.normalized, static_cast<GLsizei>(a.stride),
                                   pointer);
        }
        gl.VertexAttribDivisor(a.location, a.divisor);
    }
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t bit = 1u << i;
        if ((used & bit) && !(s.attributes & bit)) gl.EnableVertexAttribArray(i);
        if (!(used & bit) && (s.attributes & bit)) gl.DisableVertexAttribArray(i);
    }
    s.attributes = used;
}

void RunPass(const RenderPass& pass) {
    ++g_stats.passes;
    const GLuint framebuffer = GetFramebuffer(pass);
    gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    const bool flip = framebuffer != 0;
    uint32_t width = 1, height = 1;
    const TextureView* size = nullptr;
    for (const auto& color : pass.colors) {
        if (color.view) size = color.view.get();
    }
    if (!size) size = pass.depth.get();
    if (size) {
        width = std::max(1u, size->texture->width >> size->baseMip);
        height = std::max(1u, size->texture->height >> size->baseMip);
    }

    // Clears and discards tell a tiled GPU not to load the old contents.
    gl.Disable(GL_SCISSOR_TEST);
    std::array<GLenum, 6> discard{};
    GLsizei discards = 0;
    for (size_t i = 0; i < pass.colors.size(); ++i) {
        const auto& color = pass.colors[i];
        if (!color.view) continue;
        if (color.store == WGPUStoreOp_Discard) {
            discard[discards++] = framebuffer ? GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i) : GL_COLOR;
        }
        if (color.load != WGPULoadOp_Clear) continue;
        ColorMask(0xf);
        const auto index = static_cast<GLint>(i);
        const double values[4]{color.clear.r, color.clear.g, color.clear.b, color.clear.a};
        if (color.view->texture->info->kind == FormatInfo::Kind::Uint) {
            GLuint clear[4];
            for (int c = 0; c < 4; ++c) clear[c] = static_cast<GLuint>(values[c]);
            gl.ClearBufferuiv(GL_COLOR, index, clear);
        } else if (color.view->texture->info->kind == FormatInfo::Kind::Sint) {
            GLint clear[4];
            for (int c = 0; c < 4; ++c) clear[c] = static_cast<GLint>(values[c]);
            gl.ClearBufferiv(GL_COLOR, index, clear);
        } else {
            GLfloat clear[4];
            for (int c = 0; c < 4; ++c) clear[c] = static_cast<GLfloat>(values[c]);
            gl.ClearBufferfv(GL_COLOR, index, clear);
        }
    }
    if (pass.depth) {
        const bool stencil = pass.depth->texture->info->kind == FormatInfo::Kind::DepthStencil;
        if (pass.depthStore == WGPUStoreOp_Discard) {
            discard[discards++] = stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
        }
        if (pass.depthLoad == WGPULoadOp_Clear) {
            DepthWrite(true);
            if (stencil && pass.stencilLoad == WGPULoadOp_Clear) {
                gl.StencilMask(0xff);
                gl.ClearBufferfi(GL_DEPTH_STENCIL, 0, pass.depthClear, static_cast<GLint>(pass.stencilClear));
            } else {
                gl.ClearBufferfv(GL_DEPTH, 0, &pass.depthClear);
            }
        }
    }
    gl.Enable(GL_SCISSOR_TEST);

    const auto scissor = [&](uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        const uint32_t bottom = flip ? y : height - std::min(height, y + h);
        gl.Scissor(static_cast<GLint>(x), static_cast<GLint>(bottom), static_cast<GLsizei>(w),
                   static_cast<GLsizei>(h));
    };
    scissor(0, 0, width, height);
    gl.Viewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    gl.DepthRangef(0.0f, 1.0f);

    const RenderPipeline* pipeline = nullptr;
    const RenderPipeline* applied = nullptr;
    Groups groups;
    std::array<VertexBuffer, 8> vertexBuffers{};
    bool attributesDirty = true;
    GLenum indexType = GL_UNSIGNED_SHORT;
    uint32_t indexSize = 2;
    uint64_t indexOffset = 0;
    uint32_t dirty = 0;
    uint32_t stencilReference = 0;
    std::array<uint32_t, 32> immediates{};
    uint32_t immediateWords = 0;

    const auto prepare = [&] {
        if (!pipeline) return false;
        auto& program = *pipeline->program;
        if (!program.ready.load(std::memory_order_acquire)) {
            const auto begun = std::chrono::steady_clock::now();
            const bool ok = EnsureProgram(program);
            g_totals.waited += std::chrono::steady_clock::now() - begun;
            if (!ok) return false;
        }
        if (applied != pipeline) {
            if (!applied || applied->program != pipeline->program) dirty = 0xf;
            if (!applied || !applied->attributes.empty() || !pipeline->attributes.empty()) attributesDirty = true;
            ApplyPipeline(*pipeline, flip, stencilReference);
            applied = pipeline;
        }
        if (dirty) {
            ApplyGroups(program, groups, dirty);
            ApplyConstants(program, groups, dirty);
            dirty = 0;
        }
        if (attributesDirty) {
            ApplyAttributes(*pipeline, vertexBuffers);
            attributesDirty = false;
        }
        if (immediateWords && (!program.immediatesSet || std::memcmp(program.immediateState.data(), immediates.data(),
                                                                    immediateWords * 4) != 0)) {
            for (int stage = 0; stage < 2; ++stage) {
                const uint32_t words = std::min(program.immediateWords[stage], immediateWords);
                if (program.immediates[stage] < 0 || !words) continue;
                gl.Uniform1uiv(program.immediates[stage], static_cast<GLsizei>(words), immediates.data());
            }
            program.immediateState = immediates;
            program.immediatesSet = true;
        }
        ++g_stats.draws;
        return true;
    };

    for (const auto& command : pass.commands) {
        switch (command.kind) {
        case PassCommand::Kind::Pipeline:
            pipeline = static_cast<const RenderPipeline*>(command.object);
            break;
        case PassCommand::Kind::Group: {
            const uint32_t index = command.index & 3;
            groups.group[index] = static_cast<const BindGroup*>(command.object);
            for (uint32_t i = 0; i < 4; ++i) groups.offsets[index][i] = i < command.count ? command.u[i] : 0;
            dirty |= 1u << index;
            break;
        }
        case PassCommand::Kind::VertexBuffer: {
            const auto* buffer = static_cast<const Buffer*>(command.object);
            vertexBuffers[command.index & 7] = {buffer ? buffer->name : 0, command.q[0]};
            attributesDirty = true;
            break;
        }
        case PassCommand::Kind::IndexBuffer: {
            const auto* buffer = static_cast<const Buffer*>(command.object);
            const GLuint name = buffer ? buffer->name : 0;
            if (s.elementBuffer != name) gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s.elementBuffer = name);
            indexType = command.index ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
            indexSize = command.index ? 4 : 2;
            indexOffset = command.q[0];
            break;
        }
        case PassCommand::Kind::Viewport: {
            const float bottom = flip ? command.f[1] : static_cast<float>(height) - command.f[1] - command.f[3];
            // ES takes whole pixels here. The edges are rounded, not the size.
            const auto x0 = static_cast<GLint>(std::lround(command.f[0]));
            const auto y0 = static_cast<GLint>(std::lround(bottom));
            const auto x1 = static_cast<GLint>(std::lround(command.f[0] + command.f[2]));
            const auto y1 = static_cast<GLint>(std::lround(bottom + command.f[3]));
            gl.Viewport(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
            gl.DepthRangef(command.f[4], command.f[5]);
            break;
        }
        case PassCommand::Kind::Scissor:
            scissor(command.u[0], command.u[1], command.u[2], command.u[3]);
            break;
        case PassCommand::Kind::BlendConstant:
            gl.BlendColor(command.f[0], command.f[1], command.f[2], command.f[3]);
            break;
        case PassCommand::Kind::StencilReference:
            stencilReference = command.u[0];
            applied = applied && applied->stencil ? nullptr : applied;
            break;
        case PassCommand::Kind::Immediates: {
            // u[0]: first word; u[1]: where the words are in pass.immediates
            const uint32_t first = std::min(command.u[0], 32u);
            const uint32_t words = std::min<uint32_t>(command.count, 32u - first);
            std::copy_n(pass.immediates.data() + command.u[1], words, immediates.data() + first);
            immediateWords = std::max(immediateWords, first + words);
            break;
        }
        case PassCommand::Kind::Draw:
            if (command.u[0] == 0 || command.u[1] == 0 || !prepare()) break;
            if (command.u[1] == 1) {
                gl.DrawArrays(pipeline->topology, static_cast<GLint>(command.u[2]), static_cast<GLsizei>(command.u[0]));
            } else {
                gl.DrawArraysInstanced(pipeline->topology, static_cast<GLint>(command.u[2]),
                                       static_cast<GLsizei>(command.u[0]), static_cast<GLsizei>(command.u[1]));
            }
            break;
        case PassCommand::Kind::DrawIndexed: {
            if (command.u[0] == 0 || command.u[1] == 0 || !prepare()) break;
            const auto* first =
                reinterpret_cast<const void*>(static_cast<uintptr_t>(indexOffset + uint64_t{command.u[2]} * indexSize));
            if (command.u[1] == 1) {
                gl.DrawElements(pipeline->topology, static_cast<GLsizei>(command.u[0]), indexType, first);
            } else {
                gl.DrawElementsInstanced(pipeline->topology, static_cast<GLsizei>(command.u[0]), indexType, first,
                                         static_cast<GLsizei>(command.u[1]));
            }
            break;
        }
        }
    }
    if (discards && framebuffer) gl.InvalidateFramebuffer(GL_FRAMEBUFFER, discards, discard.data());
}

void AttachForCopy(GLenum point, GLuint& framebuffer, const Texture& texture, uint32_t mip, uint32_t layer) {
    gl.BindFramebuffer(point, framebuffer);
    const auto kind = texture.info->kind;
    const GLenum attachment = kind == FormatInfo::Kind::Depth          ? GL_DEPTH_ATTACHMENT
                              : kind == FormatInfo::Kind::DepthStencil ? GL_DEPTH_STENCIL_ATTACHMENT
                                                                       : GL_COLOR_ATTACHMENT0;
    // One framebuffer serves every copy: the other kind of attachment goes.
    for (const GLenum other : {GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT}) {
        if (other != attachment && !(other == GL_DEPTH_STENCIL_ATTACHMENT && attachment == GL_DEPTH_ATTACHMENT)) {
            gl.FramebufferTexture2D(point, other, GL_TEXTURE_2D, 0, 0);
        }
    }
    if (texture.target == GL_TEXTURE_2D) {
        gl.FramebufferTexture2D(point, attachment, GL_TEXTURE_2D, texture.name, static_cast<GLint>(mip));
    } else {
        gl.FramebufferTextureLayer(point, attachment, texture.name, static_cast<GLint>(mip),
                                   static_cast<GLint>(layer));
    }
}

void CopyTexture(const Copy& copy) {
    const auto& src = *copy.srcTexture.get();
    const auto& dst = *copy.dstTexture.get();
    AttachForCopy(GL_READ_FRAMEBUFFER, g_copyRead, src, copy.srcMip, copy.srcOrigin.z);
    AttachForCopy(GL_DRAW_FRAMEBUFFER, g_copyDraw, dst, copy.dstMip, copy.dstOrigin.z);
    ColorMask(0xf);
    DepthWrite(true);
    gl.Disable(GL_SCISSOR_TEST);
    const auto w = static_cast<GLint>(copy.size.width), h = static_cast<GLint>(copy.size.height);
    const auto sx = static_cast<GLint>(copy.srcOrigin.x), sy = static_cast<GLint>(copy.srcOrigin.y);
    const auto dx = static_cast<GLint>(copy.dstOrigin.x), dy = static_cast<GLint>(copy.dstOrigin.y);
    const auto kind = src.info->kind;
    const GLbitfield mask = kind == FormatInfo::Kind::Depth || kind == FormatInfo::Kind::DepthStencil
                                ? GL_DEPTH_BUFFER_BIT
                                : GL_COLOR_BUFFER_BIT;
    gl.BlitFramebuffer(sx, sy, sx + w, sy + h, dx, dy, dx + w, dy + h, mask, GL_NEAREST);
}

void ReadTexture(const Copy& copy) {
    const auto& src = *copy.srcTexture.get();
    auto& dst = *copy.dstBuffer.get();
    if (!dst.memory || src.info->blockBytes != 4 || src.info->kind != FormatInfo::Kind::Float) {
        std::fprintf(stderr, "[gles] this texture cannot be read back\n");
        return;
    }
    const uint32_t row = copy.size.width * 4;
    const uint32_t stride = copy.bytesPerRow ? copy.bytesPerRow : row;
    if (copy.dstOffset + uint64_t{stride} * (copy.size.height - 1) + row > dst.size) return;
    if (src.window) gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    else AttachForCopy(GL_READ_FRAMEBUFFER, g_copyRead, src, copy.srcMip, copy.srcOrigin.z);
    gl.PixelStorei(GL_PACK_ALIGNMENT, 1);
    for (uint32_t y = 0; y < copy.size.height; ++y) {
        const uint32_t line = copy.srcOrigin.y + y;
        gl.ReadPixels(static_cast<GLint>(copy.srcOrigin.x),
                      static_cast<GLint>(src.window ? src.height - 1 - line : line),
                      static_cast<GLsizei>(copy.size.width), 1, GL_RGBA, GL_UNSIGNED_BYTE,
                      dst.memory + copy.dstOffset + uint64_t{stride} * y);
    }
}

void RunCopy(const Copy& copy) {
    ++g_stats.copies;
    switch (copy.kind) {
    case Copy::Kind::BufferToBuffer: {
        const auto& src = *copy.srcBuffer.get();
        auto& dst = *copy.dstBuffer.get();
        if (!src.memory || copy.srcOffset + copy.bytes > src.size || copy.dstOffset + copy.bytes > dst.size) {
            std::fprintf(stderr, "[gles] a buffer copy needs a mapped source and room: %d %llu+%llu/%llu to %llu/%llu\n",
                         src.memory != nullptr, (unsigned long long)copy.srcOffset, (unsigned long long)copy.bytes,
                         (unsigned long long)src.size, (unsigned long long)copy.dstOffset, (unsigned long long)dst.size);
            return;
        }
        dst.Write(copy.dstOffset, src.memory + copy.srcOffset, copy.bytes);
        break;
    }
    case Copy::Kind::BufferToTexture: {
        const auto& src = *copy.srcBuffer.get();
        if (!src.memory || copy.srcOffset >= src.size) return;
        UploadTexture(*copy.dstTexture.get(), copy.dstMip, copy.dstOrigin, copy.size, src.memory + copy.srcOffset,
                      copy.bytesPerRow, copy.rowsPerImage);
        break;
    }
    case Copy::Kind::TextureToBuffer: ReadTexture(copy); break;
    case Copy::Kind::TextureToTexture: CopyTexture(copy); break;
    }
}

} // namespace

void InitializeState() {
    s = {};
    g_framebuffers.clear();
    gl.GenVertexArrays(1, &g_vao);
    gl.BindVertexArray(g_vao);
    gl.GenFramebuffers(1, &g_copyRead);
    gl.GenFramebuffers(1, &g_copyDraw);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (caps.clipControl) gl.ClipControl(GL_LOWER_LEFT_EXT, GL_ZERO_TO_ONE_EXT);
    const char* statistics = std::getenv("RECHARGED_GLES_STATS");
    g_stats = {};
    // Its value: every how many seconds.
    g_stats.period = std::chrono::seconds{statistics ? std::atoi(statistics) : 0};
    g_stats.on = g_stats.period.count() > 0;
    g_stats.start = std::chrono::steady_clock::now();
}

void BindTextureForEdit(GLenum target, GLuint name) {
    // A unit no shader stage uses, so that no draw's binding is lost.
    BindTexture(kUnits - 1, target, name);
    ActiveUnit(kUnits - 1);
}

void ForgetTexture(GLuint name) {
    for (uint32_t i = 0; i < kUnits; ++i) {
        if (s.textures[i] == name) s.textures[i] = 0;
    }
    for (auto it = g_framebuffers.begin(); it != g_framebuffers.end();) {
        const auto& textures = it->second.textures;
        if (std::find(textures.begin(), textures.end(), name) != textures.end()) {
            gl.DeleteFramebuffers(1, &it->second.name);
            it = g_framebuffers.erase(it);
        } else {
            ++it;
        }
    }
}
void ForgetProgram(GLuint name) {
    if (s.program == name) s.program = 0;
}
void ForgetSampler(GLuint name) {
    for (auto& sampler : s.samplers) {
        if (sampler == name) sampler = 0;
    }
}
void ForgetBuffer(GLuint name) {
    if (s.arrayBuffer == name) s.arrayBuffer = 0;
    if (s.elementBuffer == name) s.elementBuffer = 0;
    for (auto& ubo : s.ubos) {
        if (ubo.name == name) ubo = {};
    }
}

void Buffer::Write(uint64_t offset, const void* data, uint64_t bytes) {
    if (bytes == 0) return;
    g_stats.uploaded += bytes;
    if (memory && mappable) {
        std::memcpy(memory + offset, data, bytes);
        return;
    }
    if (IsStorage()) {
        if (offset == 0) storageIndex = (storageIndex + 1) % kStorageRing;
        auto& rows = storage[storageIndex];
        const auto needed = static_cast<uint32_t>((offset + bytes + kStorageRowBytes - 1) / kStorageRowBytes);
        if (rows.rows < needed) {
            // Room for a while; all of it once a frame's data comes in parts.
            const auto most = static_cast<uint32_t>((size + kStorageRowBytes - 1) / kStorageRowBytes);
            const uint32_t height = offset == 0 ? std::min(most, std::max(needed + needed / 2, 32u)) : most;
            GLuint grown = 0;
            gl.GenTextures(1, &grown);
            BindTextureForEdit(GL_TEXTURE_2D, grown);
            gl.TexStorage2D(GL_TEXTURE_2D, 1, GL_R32UI, kStorageWidth, static_cast<GLsizei>(height));
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            if (rows.name) {
                if (offset != 0) {
                    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, g_copyRead);
                    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
                    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rows.name, 0);
                    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, g_copyDraw);
                    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
                    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, grown, 0);
                    ColorMask(0xf);
                    gl.Disable(GL_SCISSOR_TEST);
                    gl.BlitFramebuffer(0, 0, kStorageWidth, static_cast<GLint>(rows.rows), 0, 0, kStorageWidth,
                                       static_cast<GLint>(rows.rows), GL_COLOR_BUFFER_BIT, GL_NEAREST);
                }
                gl.DeleteTextures(1, &rows.name);
                ForgetTexture(rows.name);
            }
            rows = {grown, height};
        } else {
            BindTextureForEdit(GL_TEXTURE_2D, rows.name);
        }
        // Whole rows in one call, a part of a row on either side in its own.
        const auto* words = static_cast<const uint8_t*>(data);
        uint64_t at = offset / 4, left = (bytes + 3) / 4;
        while (left > 0) {
            const auto x = static_cast<uint32_t>(at % kStorageWidth);
            const auto y = static_cast<uint32_t>(at / kStorageWidth);
            const uint64_t row = std::min<uint64_t>(kStorageWidth - x, left);
            const uint64_t height = x == 0 && row == kStorageWidth ? left / kStorageWidth : 1;
            gl.TexSubImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(x), static_cast<GLint>(y),
                             static_cast<GLsizei>(row), static_cast<GLsizei>(height), GL_RED_INTEGER,
                             GL_UNSIGNED_INT, words);
            const uint64_t written = row * height;
            words += written * 4;
            at += written;
            left -= written;
        }
        return;
    }
    if (usage & WGPUBufferUsage_Uniform) {
        if (offset == 0) uniforms.clear();
        if (uniforms.size() < offset + bytes) uniforms.resize(offset + bytes);
        std::memcpy(uniforms.data() + offset, data, bytes);
    }
    const GLenum target = GL_COPY_WRITE_BUFFER;
    if (!name) gl.GenBuffers(1, &name);
    gl.BindBuffer(target, name);
    // A shader's block may reach past the last bytes written.
    constexpr uint64_t kReach = 4096;
    if (offset == 0) {
        const uint64_t wanted = std::max<uint64_t>(std::min(bytes, size) + kReach, 256);
        // New storage each time: the old one may still be read by the GPU.
        gl.BufferData(target, static_cast<GLsizeiptr>(wanted), nullptr, GL_STREAM_DRAW);
        allocated = wanted;
    } else if (allocated < offset + bytes) {
        // Parts of one frame's data; the buffer keeps its size from here on.
        std::fprintf(stderr, "[gles] a buffer grew while in use\n");
        gl.BufferData(target, static_cast<GLsizeiptr>(size + kReach), nullptr, GL_STREAM_DRAW);
        allocated = size + kReach;
    }
    gl.BufferSubData(target, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(bytes), data);
}

void CountProgram(std::chrono::nanoseconds loading) {
    ++g_totals.programs;
    g_totals.loading += loading.count();
}

void CountTexture(uint64_t bytes, bool made) {
    g_totals.textures += made ? 1 : -1;
    g_totals.textureBytes += made ? static_cast<int64_t>(bytes) : -static_cast<int64_t>(bytes);
}

void CreateTextureStorage(Texture& texture) {
    CountTexture(texture.Bytes(), true);
    gl.GenTextures(1, &texture.name);
    BindTextureForEdit(texture.target, texture.name);
    if (texture.target == GL_TEXTURE_2D) {
        gl.TexStorage2D(texture.target, static_cast<GLsizei>(texture.mips), texture.info->internal,
                        static_cast<GLsizei>(texture.width), static_cast<GLsizei>(texture.height));
    } else {
        gl.TexStorage3D(texture.target, static_cast<GLsizei>(texture.mips), texture.info->internal,
                        static_cast<GLsizei>(texture.width), static_cast<GLsizei>(texture.height),
                        static_cast<GLsizei>(texture.layers));
    }
    // For textureLoad, whose unit has no sampler object.
    gl.TexParameteri(texture.target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl.TexParameteri(texture.target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    if (const GLenum error = gl.GetError(); error != GL_NO_ERROR) {
        std::fprintf(stderr, "[gles] texture %ux%u, %u mips, format %d: 0x%04x\n", texture.width, texture.height,
                     texture.mips, static_cast<int>(texture.format), error);
    }
}

void UploadTexture(Texture& texture, uint32_t mip, const WGPUOrigin3D& origin, const WGPUExtent3D& size,
                   const uint8_t* data, uint32_t bytesPerRow, uint32_t rowsPerImage) {
    const auto& info = *texture.info;
    const uint32_t blocksWide = (size.width + info.blockSize - 1) / info.blockSize;
    const uint32_t blocksHigh = (size.height + info.blockSize - 1) / info.blockSize;
    const uint32_t row = blocksWide * info.blockBytes;
    const uint32_t stride = bytesPerRow ? bytesPerRow : row;
    const uint32_t imageRows = rowsPerImage ? rowsPerImage : blocksHigh;
    // Aurora copies compressed data by whole blocks; ES counts texels.
    const uint32_t mipWidth = std::max(1u, texture.width >> mip), mipHeight = std::max(1u, texture.height >> mip);
    const auto width = static_cast<GLsizei>(std::min(size.width, mipWidth - std::min(mipWidth, origin.x)));
    const auto height = static_cast<GLsizei>(std::min(size.height, mipHeight - std::min(mipHeight, origin.y)));
    if (width == 0 || height == 0) return;
    BindTextureForEdit(texture.target, texture.name);
    static std::vector<uint8_t> packed; // GL thread only
    for (uint32_t layer = 0; layer < std::max(1u, size.depthOrArrayLayers); ++layer) {
        const uint8_t* source = data + uint64_t{stride} * imageRows * layer;
        g_stats.uploaded += uint64_t{row} * blocksHigh;
        bool rowLength = false;
        if (stride != row) {
            if (!info.compressed && stride % info.blockBytes == 0) {
                gl.PixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride / info.blockBytes));
                rowLength = true;
            } else {
                packed.resize(uint64_t{row} * blocksHigh);
                for (uint32_t y = 0; y < blocksHigh; ++y) {
                    std::memcpy(packed.data() + uint64_t{row} * y, source + uint64_t{stride} * y, row);
                }
                source = packed.data();
            }
        }
        const auto level = static_cast<GLint>(mip), x = static_cast<GLint>(origin.x), y = static_cast<GLint>(origin.y);
        if (info.compressed) {
            gl.CompressedTexSubImage2D(GL_TEXTURE_2D, level, x, y, width, height, info.internal,
                                       static_cast<GLsizei>(row * blocksHigh), source);
        } else if (texture.target == GL_TEXTURE_2D) {
            gl.TexSubImage2D(GL_TEXTURE_2D, level, x, y, width, height, info.format, info.type, source);
        } else {
            gl.TexSubImage3D(texture.target, level, x, y, static_cast<GLint>(origin.z + layer), width, height, 1,
                             info.format, info.type, source);
        }
        if (rowLength) gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
}

void Execute(CommandBuffer& commands) {
    const auto start = std::chrono::steady_clock::now();
    for (auto& op : commands.ops) {
        if (op.pass) RunPass(*op.pass);
        else RunCopy(*op.copy);
    }
    if (g_stats.on) {
        while (const GLenum error = gl.GetError()) std::fprintf(stderr, "[gles] error 0x%04x\n", error);
        g_stats.busy += std::chrono::steady_clock::now() - start;
    }
}

void Present() {
    const auto start = std::chrono::steady_clock::now();
    SDL_GL_SwapWindow(g_context.Window());
    if (!g_stats.on) return;
    const auto now = std::chrono::steady_clock::now();
    g_stats.swap += now - start;
    const uint32_t frames = ++g_stats.frames;
    if (now - g_stats.start < g_stats.period) return;
    const auto ms = [&](std::chrono::nanoseconds time) { return static_cast<double>(time.count()) / 1e6 / frames; };
    std::fprintf(stderr,
                 "[gles] %.1f fps; per frame: %.1f ms commands, %.1f ms swap, %u draws, %u passes, %u copies, %.0f KB; "
                 "%u programs loaded in %.0f ms, %.0f ms waited for, %lld textures of %lld MB, %zu tasks waiting; "
                 "memory: %ld MB used, %ld MB swapped, %ld MB available\n",
                 1000.0 / ms(now - g_stats.start), ms(g_stats.busy), ms(g_stats.swap), g_stats.draws / frames,
                 g_stats.passes / frames, g_stats.copies / frames, static_cast<double>(g_stats.uploaded) / 1024 / frames,
                 g_totals.programs.load(), static_cast<double>(g_totals.loading.load()) / 1e6,
                 static_cast<double>(g_totals.waited.count()) / 1e6,
                 static_cast<long long>(g_totals.textures), static_cast<long long>(g_totals.textureBytes >> 20),
                 g_context.Waiting(), ProcKilobytes("/proc/self/status", "VmRSS") / 1024,
                 ProcKilobytes("/proc/self/status", "VmSwap") / 1024,
                 ProcKilobytes("/proc/meminfo", "MemAvailable") / 1024);
    const auto period = g_stats.period;
    g_stats = {};
    g_stats.on = true;
    g_stats.period = period;
    g_stats.start = now;
}

} // namespace mscharged::gles
