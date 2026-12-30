// SPDX-License-Identifier: CC0-1.0
// Render pipelines: the program (linked on a compile thread, or loaded as the
// driver's own binary) and OpenGL's words for the fixed state.
#include "gl_device.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace mscharged::gles {
namespace {

GLenum Compare(WGPUCompareFunction function) noexcept {
    switch (function) {
    case WGPUCompareFunction_Never: return GL_NEVER;
    case WGPUCompareFunction_Less: return GL_LESS;
    case WGPUCompareFunction_Equal: return GL_EQUAL;
    case WGPUCompareFunction_LessEqual: return GL_LEQUAL;
    case WGPUCompareFunction_Greater: return GL_GREATER;
    case WGPUCompareFunction_NotEqual: return GL_NOTEQUAL;
    case WGPUCompareFunction_GreaterEqual: return GL_GEQUAL;
    default: return GL_ALWAYS;
    }
}

GLenum Stencil(WGPUStencilOperation operation) noexcept {
    switch (operation) {
    case WGPUStencilOperation_Zero: return GL_ZERO;
    case WGPUStencilOperation_Replace: return GL_REPLACE;
    case WGPUStencilOperation_Invert: return GL_INVERT;
    case WGPUStencilOperation_IncrementClamp: return GL_INCR;
    case WGPUStencilOperation_DecrementClamp: return GL_DECR;
    case WGPUStencilOperation_IncrementWrap: return GL_INCR_WRAP;
    case WGPUStencilOperation_DecrementWrap: return GL_DECR_WRAP;
    default: return GL_KEEP;
    }
}

GLenum Equation(WGPUBlendOperation operation) noexcept {
    switch (operation) {
    case WGPUBlendOperation_Subtract: return GL_FUNC_SUBTRACT;
    case WGPUBlendOperation_ReverseSubtract: return GL_FUNC_REVERSE_SUBTRACT;
    case WGPUBlendOperation_Min: return GL_MIN;
    case WGPUBlendOperation_Max: return GL_MAX;
    default: return GL_FUNC_ADD;
    }
}

// `alpha`: of the alpha component, where WebGPU's Constant is the constant's alpha.
GLenum Factor(WGPUBlendFactor factor, GLenum fallback, bool alpha) noexcept {
    switch (factor) {
    case WGPUBlendFactor_Zero: return GL_ZERO;
    case WGPUBlendFactor_One: return GL_ONE;
    case WGPUBlendFactor_Src: return GL_SRC_COLOR;
    case WGPUBlendFactor_OneMinusSrc: return GL_ONE_MINUS_SRC_COLOR;
    case WGPUBlendFactor_SrcAlpha: return GL_SRC_ALPHA;
    case WGPUBlendFactor_OneMinusSrcAlpha: return GL_ONE_MINUS_SRC_ALPHA;
    case WGPUBlendFactor_Dst: return GL_DST_COLOR;
    case WGPUBlendFactor_OneMinusDst: return GL_ONE_MINUS_DST_COLOR;
    case WGPUBlendFactor_DstAlpha: return GL_DST_ALPHA;
    case WGPUBlendFactor_OneMinusDstAlpha: return GL_ONE_MINUS_DST_ALPHA;
    case WGPUBlendFactor_SrcAlphaSaturated: return GL_SRC_ALPHA_SATURATE;
    case WGPUBlendFactor_Constant: return alpha ? GL_CONSTANT_ALPHA : GL_CONSTANT_COLOR;
    case WGPUBlendFactor_OneMinusConstant: return alpha ? GL_ONE_MINUS_CONSTANT_ALPHA : GL_ONE_MINUS_CONSTANT_COLOR;
    default: return fallback;
    }
}

bool VertexFormat(WGPUVertexFormat format, RenderPipeline::Attribute& out) noexcept {
    const auto set = [&](GLint components, GLenum type, bool normalized, bool integer) {
        out.components = components;
        out.type = type;
        out.normalized = normalized;
        out.integer = integer;
        return true;
    };
    switch (format) {
    case WGPUVertexFormat_Float32: return set(1, GL_FLOAT, false, false);
    case WGPUVertexFormat_Float32x2: return set(2, GL_FLOAT, false, false);
    case WGPUVertexFormat_Float32x3: return set(3, GL_FLOAT, false, false);
    case WGPUVertexFormat_Float32x4: return set(4, GL_FLOAT, false, false);
    case WGPUVertexFormat_Unorm8x4: return set(4, GL_UNSIGNED_BYTE, true, false);
    case WGPUVertexFormat_Uint8x4: return set(4, GL_UNSIGNED_BYTE, false, true);
    case WGPUVertexFormat_Uint32: return set(1, GL_UNSIGNED_INT, false, true);
    case WGPUVertexFormat_Uint32x2: return set(2, GL_UNSIGNED_INT, false, true);
    case WGPUVertexFormat_Uint32x4: return set(4, GL_UNSIGNED_INT, false, true);
    default: return false;
    }
}

GLuint CompileStage(GLenum type, const std::string& source, std::string& error) {
    const GLuint shader = gl.CreateShader(type);
    const char* text = source.c_str();
    gl.ShaderSource(shader, 1, &text, nullptr);
    gl.CompileShader(shader);
    GLint ok = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char log[2048]{};
    gl.GetShaderInfoLog(shader, sizeof log, nullptr, log);
    error = std::string(type == GL_VERTEX_SHADER ? "vertex" : "fragment") + " shader: " + log + "\n" + source;
    gl.DeleteShader(shader);
    return 0;
}

bool Linked(GLuint program, std::string* error) {
    GLint ok = 0;
    gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok && error) {
        char log[2048]{};
        gl.GetProgramInfoLog(program, sizeof log, nullptr, log);
        *error = std::string("link: ") + log;
    }
    return ok != 0;
}

bool Binaries() {
    static const bool binaries = caps.programBinaryFormats > 0 && std::getenv("RECHARGED_GLES_NO_BINARIES") == nullptr;
    return binaries;
}

std::string BinaryKey(uint64_t hash) {
    // A binary belongs to this driver alone.
    static const uint64_t driver = [] {
        uint64_t h = HashBytes(caps.renderer, sizeof caps.renderer);
        return HashBytes(caps.version, sizeof caps.version, h);
    }();
    char key[64];
    std::snprintf(key, sizeof key, "glbin1:%016llx:%016llx", static_cast<unsigned long long>(driver),
                  static_cast<unsigned long long>(hash));
    return key;
}

GLuint LoadProgramBinary(const std::string& key) {
    std::vector<uint8_t> blob;
    if (!g_cache.Load(key, blob) || blob.size() <= sizeof(GLenum)) return 0;
    GLenum format = 0;
    std::copy_n(blob.data(), sizeof format, reinterpret_cast<uint8_t*>(&format));
    const GLuint program = gl.CreateProgram();
    gl.ProgramBinary(program, format, blob.data() + sizeof format, static_cast<GLsizei>(blob.size() - sizeof format));
    if (Linked(program, nullptr)) return program;
    while (gl.GetError() != GL_NO_ERROR) {
    }
    gl.DeleteProgram(program);
    return 0;
}

GLuint CompileProgram(const StageSource& vertex, const StageSource& fragment, const std::string& key,
                      std::string& error) {
    const GLuint vs = CompileStage(GL_VERTEX_SHADER, vertex.glsl, error);
    const GLuint fs = vs ? CompileStage(GL_FRAGMENT_SHADER, fragment.glsl, error) : 0;
    GLuint program = 0;
    if (vs && fs) {
        program = gl.CreateProgram();
        if (Binaries()) gl.ProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
        gl.AttachShader(program, vs);
        gl.AttachShader(program, fs);
        gl.LinkProgram(program);
        const bool ok = Linked(program, &error);
        // An attached shader lives as long as its program.
        gl.DetachShader(program, vs);
        gl.DetachShader(program, fs);
        if (!ok) {
            gl.DeleteProgram(program);
            program = 0;
        }
    }
    if (vs) gl.DeleteShader(vs);
    if (fs) gl.DeleteShader(fs);
    if (program && Binaries()) {
        GLint length = 0;
        gl.GetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
        if (length > 0) {
            std::vector<uint8_t> blob(sizeof(GLenum) + static_cast<size_t>(length));
            GLenum format = 0;
            GLsizei written = 0;
            gl.GetProgramBinary(program, length, &written, &format, blob.data() + sizeof format);
            std::copy_n(reinterpret_cast<const uint8_t*>(&format), sizeof format, blob.data());
            if (written > 0) g_cache.Store(key, blob.data(), sizeof format + static_cast<size_t>(written));
        }
    }
    return program;
}

void UseName(Program& program, GLuint name) {
    program.name = name;
    program.clipFix = gl.GetUniformLocation(name, "clip_fix");
    program.immediates[0] = gl.GetUniformLocation(name, "imm_vs.words[0]");
    program.immediates[1] = gl.GetUniformLocation(name, "imm_fs.words[0]");
    for (int stage = 0; stage < 2; ++stage) {
        const std::string first = std::string(kConstantNames[stage]) + "[0]";
        program.constants[stage].location = gl.GetUniformLocation(name, first.c_str());
    }
}

std::mutex g_programsMutex;
std::unordered_map<uint64_t, std::weak_ptr<Program>> g_programs;

std::shared_ptr<Program> GetProgram(const StageSource& vertex, const StageSource& fragment, std::string& error) {
    const uint64_t hash = HashBytes(fragment.glsl.data(), fragment.glsl.size(),
                                    HashBytes(vertex.glsl.data(), vertex.glsl.size()));
    {
        std::lock_guard lock{g_programsMutex};
        if (const auto it = g_programs.find(hash); it != g_programs.end()) {
            if (auto program = it->second.lock()) return program;
        }
    }
    auto program = std::make_shared<Program>();
    program->binaryKey = BinaryKey(hash);
    program->vertexKey = vertex.cacheKey;
    program->fragmentKey = fragment.cacheKey;
    program->ubos = fragment.ubos;
    program->ubos.insert(program->ubos.end(), vertex.ubos.begin(), vertex.ubos.end());
    program->textures = fragment.textures;
    program->textures.insert(program->textures.end(), vertex.textures.begin(), vertex.textures.end());
    program->immediateWords[0] = std::min(vertex.immediateWords, 32u);
    program->immediateWords[1] = std::min(fragment.immediateWords, 32u);
    for (int stage = 0; stage < 2; ++stage) {
        const auto& source = stage == 0 ? vertex : fragment;
        auto& constants = program->constants[stage];
        constants.ranges = source.constants;
        constants.indices = source.constantIndices;
        constants.values.resize(source.constantIndices.size() * 4);
    }
    if (!Binaries() || !g_cache.Has(program->binaryKey)) {
        const GLuint name = CompileProgram(vertex, fragment, program->binaryKey, error);
        if (!name) return nullptr;
        if (Binaries() && g_cache.Has(program->binaryKey)) {
            gl.DeleteProgram(name); // a draw makes it again, from the binary
            gl.Flush();
        } else {
            UseName(*program, name);
            gl.Flush(); // the GL thread may use it from here on
            program->requested = true;
            program->ready = true;
        }
    }
    std::lock_guard lock{g_programsMutex};
    g_programs[hash] = program;
    return program;
}

// WebGPU allows a pipeline without a fragment stage (depth only); ES does not.
const StageSource kNoFragment{"#version 310 es\nprecision highp float;\nvoid main()\n{\n}\n", {}, {}, {}, {}, 0, {}};

} // namespace

bool EnsureProgram(Program& program) {
    std::lock_guard lock{program.loading};
    if (program.ready.load(std::memory_order_relaxed)) return true;
    if (program.failed) return false;
    const auto begun = std::chrono::steady_clock::now();
    GLuint name = LoadProgramBinary(program.binaryKey);
    std::string error;
    if (!name) {
        // An updated driver may refuse its predecessor's binary.
        StageSource vertex, fragment = kNoFragment;
        if (LoadStage(g_cache, program.vertexKey, vertex) &&
            (program.fragmentKey.empty() || LoadStage(g_cache, program.fragmentKey, fragment))) {
            name = CompileProgram(vertex, fragment, program.binaryKey, error);
        } else {
            error = "its cache entry is gone";
        }
    }
    if (!name) {
        std::fprintf(stderr, "[gles] a program cannot be loaded: %s\n", error.c_str());
        program.failed = true;
        return false;
    }
    UseName(program, name);
    gl.Flush(); // for the GL thread, where a shader thread loaded it
    program.ready.store(true, std::memory_order_release);
    CountProgram(std::chrono::steady_clock::now() - begun);
    return true;
}

void RequestProgram(const std::shared_ptr<Program>& program) {
    if (program->requested.exchange(true, std::memory_order_relaxed)) return;
    g_context.PostCompile([program] { EnsureProgram(*program); }, true);
}

Program::~Program() {
    if (name) {
        g_context.Post([name = name] {
            gl.DeleteProgram(name);
            ForgetProgram(name);
        });
    }
}

Ref<RenderPipeline> BuildPipeline(const WGPURenderPipelineDescriptor& desc, std::string& error) {
    auto pipeline = Ref<RenderPipeline>::Adopt(new RenderPipeline());
    auto* out = pipeline.get();
    out->layout = Ref<PipelineLayout>(reinterpret_cast<PipelineLayout*>(desc.layout));

    const auto translate = [&](WGPUShaderModule handle, WGPUStringView entry, Stage stage, StageSource& source) {
        const auto* shader = reinterpret_cast<ShaderModule*>(handle);
        if (!shader) {
            error = "no shader module";
            return false;
        }
        const std::string name = entry.data ? ToString(entry) : stage == Stage::Vertex ? "vs_main" : "fs_main";
        return TranslateStage(shader->wgsl, shader->hash, name, stage, g_cache, source, error);
    };
    StageSource vertex, fragment = kNoFragment;
    if (!translate(desc.vertex.module, desc.vertex.entryPoint, Stage::Vertex, vertex)) return {};
    if (desc.fragment) {
        fragment = {};
        if (!translate(desc.fragment->module, desc.fragment->entryPoint, Stage::Fragment, fragment)) return {};
    }
    out->program = GetProgram(vertex, fragment, error);
    if (!out->program) return {};

    switch (desc.primitive.topology) {
    case WGPUPrimitiveTopology_PointList: out->topology = GL_POINTS; break;
    case WGPUPrimitiveTopology_LineList: out->topology = GL_LINES; break;
    case WGPUPrimitiveTopology_LineStrip: out->topology = GL_LINE_STRIP; break;
    case WGPUPrimitiveTopology_TriangleStrip: out->topology = GL_TRIANGLE_STRIP; break;
    default: out->topology = GL_TRIANGLES; break;
    }
    out->frontCw = desc.primitive.frontFace == WGPUFrontFace_CW;
    if (desc.primitive.cullMode == WGPUCullMode_Front) out->cull = GL_FRONT;
    if (desc.primitive.cullMode == WGPUCullMode_Back) out->cull = GL_BACK;

    if (const auto* depth = desc.depthStencil) {
        out->depthFunc = Compare(depth->depthCompare);
        out->depthWrite = depth->depthWriteEnabled == WGPUOptionalBool_True;
        out->depthTest = out->depthWrite || out->depthFunc != GL_ALWAYS;
        out->depthBias = static_cast<float>(depth->depthBias);
        out->depthBiasSlope = depth->depthBiasSlopeScale;
        out->stencilRead = depth->stencilReadMask;
        out->stencilWrite = depth->stencilWriteMask;
        const WGPUStencilFaceState* faces[2]{&depth->stencilFront, &depth->stencilBack};
        for (int i = 0; i < 2; ++i) {
            out->faces[i] = {Compare(faces[i]->compare), Stencil(faces[i]->failOp), Stencil(faces[i]->depthFailOp),
                             Stencil(faces[i]->passOp)};
            const auto& face = out->faces[i];
            out->stencil = out->stencil || face.func != GL_ALWAYS || face.fail != GL_KEEP ||
                           face.depthFail != GL_KEEP || face.pass != GL_KEEP;
        }
    }
    // ES 3.1 has one blend state for all targets; only the first is ever blended.
    if (desc.fragment && desc.fragment->targetCount > 0) {
        const auto& target = desc.fragment->targets[0];
        out->colorMask = static_cast<uint8_t>(target.writeMask & 0xf);
        if (const auto* blend = target.blend) {
            out->blend = true;
            out->colorEquation = Equation(blend->color.operation);
            out->alphaEquation = Equation(blend->alpha.operation);
            out->colorSrc = Factor(blend->color.srcFactor, GL_ONE, false);
            out->colorDst = Factor(blend->color.dstFactor, GL_ZERO, false);
            out->alphaSrc = Factor(blend->alpha.srcFactor, GL_ONE, true);
            out->alphaDst = Factor(blend->alpha.dstFactor, GL_ZERO, true);
        }
    } else {
        out->colorMask = 0;
    }
    for (size_t i = 0; i < desc.vertex.bufferCount; ++i) {
        const auto& buffer = desc.vertex.buffers[i];
        for (size_t j = 0; j < buffer.attributeCount; ++j) {
            RenderPipeline::Attribute attribute{};
            if (!VertexFormat(buffer.attributes[j].format, attribute)) {
                error = "unsupported vertex format";
                return {};
            }
            attribute.location = buffer.attributes[j].shaderLocation;
            attribute.buffer = static_cast<uint32_t>(i);
            attribute.offset = static_cast<uint32_t>(buffer.attributes[j].offset);
            attribute.stride = static_cast<uint32_t>(buffer.arrayStride);
            attribute.divisor = buffer.stepMode == WGPUVertexStepMode_Instance ? 1 : 0;
            out->attributes.push_back(attribute);
        }
    }
    return pipeline;
}

} // namespace mscharged::gles
