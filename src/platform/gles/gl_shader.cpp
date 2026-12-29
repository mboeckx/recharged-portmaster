// SPDX-License-Identifier: CC0-1.0
#include "gl_shader.hpp"

#include "spirv_glsl.hpp"
#include "src/tint/api/helpers/generate_bindings.h"
#include "src/tint/api/tint.h"
#include "src/tint/lang/spirv/writer/writer.h"
#include "src/tint/lang/wgsl/reader/reader.h"

#include <cstdio>
#include <cstring>
#include <exception>

namespace mscharged::gles {
namespace {

// Raise when the translation changes, so that no old text is used.
constexpr uint32_t kCacheRevision = 1;

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

template <typename T>
bool Read(const std::vector<uint8_t>& in, size_t& offset, T& value) {
    if (in.size() - offset < sizeof(T)) return false;
    std::memcpy(&value, in.data() + offset, sizeof(T));
    offset += sizeof(T);
    return true;
}

std::vector<uint8_t> Serialize(const StageSource& source) {
    std::vector<uint8_t> out;
    Append(out, kCacheRevision);
    Append(out, static_cast<uint32_t>(source.ubos.size()));
    Append(out, static_cast<uint32_t>(source.textures.size()));
    Append(out, source.immediateWords);
    Append(out, static_cast<uint32_t>(source.glsl.size()));
    for (const auto& ubo : source.ubos) Append(out, ubo);
    for (const auto& texture : source.textures) Append(out, texture);
    out.insert(out.end(), source.glsl.begin(), source.glsl.end());
    return out;
}

bool Deserialize(const std::vector<uint8_t>& in, StageSource& source) {
    size_t offset = 0;
    uint32_t revision = 0, ubos = 0, textures = 0, length = 0;
    if (!Read(in, offset, revision) || revision != kCacheRevision || !Read(in, offset, ubos) ||
        !Read(in, offset, textures) || !Read(in, offset, source.immediateWords) || !Read(in, offset, length) ||
        ubos > 32 || textures > 64) {
        return false;
    }
    source.ubos.resize(ubos);
    source.textures.resize(textures);
    for (auto& ubo : source.ubos) {
        if (!Read(in, offset, ubo)) return false;
    }
    for (auto& texture : source.textures) {
        if (!Read(in, offset, texture)) return false;
    }
    if (length == 0 || in.size() - offset != length) return false;
    source.glsl.assign(reinterpret_cast<const char*>(in.data()) + offset, length);
    return true;
}

bool Translate(const std::string& wgsl, const std::string& entryPoint, Stage stage, StageSource& out,
               std::string& error) {
    tint::wgsl::reader::Options readOptions;
    readOptions.allowed_features = tint::wgsl::AllowedFeatures::Everything();
    tint::Source::File file("shader.wgsl", wgsl);
    auto ir = tint::wgsl::reader::WgslToIR(&file, readOptions);
    if (ir != tint::Success) {
        error = "WGSL: " + ir.Failure().reason;
        return false;
    }
    tint::spirv::writer::Options writeOptions;
    writeOptions.entry_point_name = entryPoint;
    writeOptions.spirv_version = tint::spirv::writer::SpvVersion::kSpv13;
    // Uniform buffers as arrays of vec4<u32>, whose std140 layout is theirs.
    writeOptions.extensions.use_uniform_buffers = false;
    writeOptions.disable_robustness = true;
    writeOptions.bindings = tint::GenerateBindings(ir.Get(), entryPoint, false, false, {});
    auto spirv = tint::spirv::writer::Generate(ir.Get(), writeOptions);
    if (spirv != tint::Success) {
        error = "SPIR-V: " + spirv.Failure().reason;
        return false;
    }

    try {
        spirv_cross::CompilerGLSL compiler(spirv.Get().spirv);
        spirv_cross::CompilerGLSL::Options options;
        options.version = 310;
        options.es = true;
        options.vulkan_semantics = false;
        options.vertex.fixup_clipspace = false;
        options.vertex.support_nonzero_base_instance = false;
        options.fragment.default_float_precision = spirv_cross::CompilerGLSL::Options::Highp;
        options.fragment.default_int_precision = spirv_cross::CompilerGLSL::Options::Highp;
        compiler.set_common_options(options);

        const uint32_t noSampler = compiler.build_dummy_sampler_for_combined_images();
        compiler.build_combined_image_samplers();
        const auto resources = compiler.get_shader_resources();
        if (!resources.storage_buffers.empty() || !resources.storage_images.empty()) {
            error = "storage buffers and images are not supported";
            return false;
        }

        const bool vertex = stage == Stage::Vertex;
        uint32_t slot = vertex ? kFragmentUbos : 0;
        for (const auto& ubo : resources.uniform_buffers) {
            const uint32_t group = compiler.get_decoration(ubo.id, spv::DecorationDescriptorSet);
            const uint32_t binding = compiler.get_decoration(ubo.id, spv::DecorationBinding);
            if (!vertex && slot >= kFragmentUbos) {
                error = "too many uniform buffers";
                return false;
            }
            compiler.unset_decoration(ubo.id, spv::DecorationDescriptorSet);
            compiler.set_decoration(ubo.id, spv::DecorationBinding, slot);
            // Blocks of one name must be one block in both stages; these are not.
            compiler.set_name(ubo.base_type_id, (vertex ? "VsBlock" : "FsBlock") + std::to_string(slot));
            out.ubos.push_back({slot, group, binding});
            ++slot;
        }

        uint32_t unit = vertex ? kFragmentUnits : 0;
        for (const auto& combined : compiler.get_combined_image_samplers()) {
            if (!vertex && unit >= kFragmentUnits) {
                error = "too many textures";
                return false;
            }
            TextureBinding texture;
            texture.unit = unit;
            texture.texGroup = compiler.get_decoration(combined.image_id, spv::DecorationDescriptorSet);
            texture.texBinding = compiler.get_decoration(combined.image_id, spv::DecorationBinding);
            texture.noSampler = noSampler != 0 && combined.sampler_id == noSampler;
            if (!texture.noSampler) {
                texture.sampGroup = compiler.get_decoration(combined.sampler_id, spv::DecorationDescriptorSet);
                texture.sampBinding = compiler.get_decoration(combined.sampler_id, spv::DecorationBinding);
            }
            compiler.unset_decoration(combined.combined_id, spv::DecorationDescriptorSet);
            compiler.set_decoration(combined.combined_id, spv::DecorationBinding, unit);
            compiler.set_name(combined.combined_id, (vertex ? "vs_tex" : "fs_tex") + std::to_string(unit));
            out.textures.push_back(texture);
            ++unit;
        }

        for (const auto& block : resources.push_constant_buffers) {
            const auto& type = compiler.get_type(block.base_type_id);
            compiler.set_name(block.id, vertex ? "imm_vs" : "imm_fs");
            compiler.set_name(block.base_type_id, vertex ? "ImmVs" : "ImmFs");
            compiler.set_member_name(block.base_type_id, 0, "words");
            out.immediateWords = static_cast<uint32_t>(compiler.get_declared_struct_size(type) / 4);
        }

        out.glsl = compiler.compile();
    } catch (const std::exception& exception) {
        error = std::string("GLSL: ") + exception.what();
        return false;
    }

    if (stage == Stage::Vertex) {
        // WebGPU's clip space has Y up and Z from 0 to 1. Textures are drawn
        // with Y down, so that their first row is the top one; the window is not.
        const std::string entry = "void main()";
        const size_t at = out.glsl.rfind(entry);
        if (at == std::string::npos) {
            error = "GLSL: no entry point";
            return false;
        }
        out.glsl.replace(at, entry.size(), "void shader_main()");
        out.glsl += "\nuniform highp vec4 clip_fix;\n"
                    "void main()\n{\n    shader_main();\n"
                    "    gl_Position.y *= clip_fix.x;\n"
                    "    gl_Position.z = gl_Position.z * clip_fix.y + gl_Position.w * clip_fix.z;\n}\n";
    }
    return true;
}

} // namespace

uint64_t HashBytes(const void* data, size_t size, uint64_t seed) noexcept {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t hash = seed;
    for (size_t i = 0; i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

void BlobCache::Set(CacheLoadFn load, CacheStoreFn store) noexcept {
    std::lock_guard lock{m_mutex};
    m_load = load;
    m_store = store;
}

bool BlobCache::Load(const std::string& key, std::vector<uint8_t>& value) {
    std::lock_guard lock{m_mutex};
    if (!m_load) return false;
    const size_t size = m_load(key.data(), key.size(), nullptr, 0);
    if (size == 0) return false;
    value.resize(size);
    return m_load(key.data(), key.size(), value.data(), size) == size;
}

bool BlobCache::Has(const std::string& key) {
    std::lock_guard lock{m_mutex};
    return m_load && m_load(key.data(), key.size(), nullptr, 0) != 0;
}

void BlobCache::Store(const std::string& key, const void* value, size_t size) {
    std::lock_guard lock{m_mutex};
    if (m_store) m_store(key.data(), key.size(), value, size);
}

bool TranslateStage(const std::string& wgsl, uint64_t wgslHash, const std::string& entryPoint, Stage stage,
                    BlobCache& cache, StageSource& out, std::string& error) {
    char prefix[64];
    std::snprintf(prefix, sizeof prefix, "essl%u:%016llx:%d:", kCacheRevision,
                  static_cast<unsigned long long>(wgslHash), static_cast<int>(stage));
    const std::string key = prefix + entryPoint;
    if (LoadStage(cache, key, out)) return true;
    out = {};
    if (!Translate(wgsl, entryPoint, stage, out, error)) return false;
    const auto blob = Serialize(out);
    cache.Store(key, blob.data(), blob.size());
    out.cacheKey = key;
    return true;
}

bool LoadStage(BlobCache& cache, const std::string& key, StageSource& out) {
    std::vector<uint8_t> blob;
    if (!cache.Load(key, blob) || !Deserialize(blob, out)) return false;
    out.cacheKey = key;
    return true;
}

} // namespace mscharged::gles
