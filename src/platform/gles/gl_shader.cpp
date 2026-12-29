// SPDX-License-Identifier: CC0-1.0
#include "gl_shader.hpp"

#include "spirv_glsl.hpp"
#include "src/tint/api/helpers/generate_bindings.h"
#include "src/tint/api/tint.h"
#include "src/tint/lang/spirv/writer/writer.h"
#include "src/tint/lang/wgsl/reader/reader.h"

#include <cstdio>
#include <cctype>
#include <cstring>
#include <exception>
#include <regex>
#include <set>

namespace mscharged::gles {
namespace {

// Raise when the translation changes, so that no old text is used.
constexpr uint32_t kCacheRevision = 2;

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
    Append(out, static_cast<uint32_t>(source.constants.size()));
    Append(out, static_cast<uint32_t>(source.constantIndices.size()));
    for (const auto& ubo : source.ubos) Append(out, ubo);
    for (const auto& texture : source.textures) Append(out, texture);
    for (const auto& range : source.constants) Append(out, range);
    for (const uint32_t index : source.constantIndices) Append(out, index);
    out.insert(out.end(), source.glsl.begin(), source.glsl.end());
    return out;
}

bool Deserialize(const std::vector<uint8_t>& in, StageSource& source) {
    size_t offset = 0;
    uint32_t revision = 0, ubos = 0, textures = 0, length = 0, ranges = 0, constants = 0;
    if (!Read(in, offset, revision) || revision != kCacheRevision || !Read(in, offset, ubos) ||
        !Read(in, offset, textures) || !Read(in, offset, source.immediateWords) || !Read(in, offset, length) ||
        !Read(in, offset, ranges) || !Read(in, offset, constants) || ubos > 32 || textures > 64 || ranges > 32 ||
        constants > kMaxConstants) {
        return false;
    }
    source.ubos.resize(ubos);
    source.textures.resize(textures);
    source.constants.resize(ranges);
    source.constantIndices.resize(constants);
    for (auto& ubo : source.ubos) {
        if (!Read(in, offset, ubo)) return false;
    }
    for (auto& texture : source.textures) {
        if (!Read(in, offset, texture)) return false;
    }
    for (auto& range : source.constants) {
        if (!Read(in, offset, range) || range.first + uint64_t{range.count} > constants) return false;
    }
    for (auto& index : source.constantIndices) {
        if (!Read(in, offset, index)) return false;
    }
    if (length == 0 || in.size() - offset != length) return false;
    source.glsl.assign(reinterpret_cast<const char*>(in.data()) + offset, length);
    return true;
}

// Panfrost reads a plain uniform from a register, and one in a block from
// memory, which is most of what a GX fragment shader takes on a Mali-G31.
// Reads at a fixed place in a block become plain uniforms; a block without
// others goes.
void UsePlainUniforms(StageSource& source, Stage stage) {
    static const std::regex block(
        R"(layout\(binding = (\d+), std140\) uniform \w+\n\{\n    uvec4 inner\[\d+\];\n\} (\w+);\n\n)");
    const std::string array = kConstantNames[static_cast<int>(stage)];
    // Matrices are read by functions that take the offset. A call with a fixed
    // one becomes what the function returns.
    static const std::regex reader(
        R"(\n\w+ (\w+)\(uint start_byte_offset\)\n\{\n    return (.*);\n\}\n)");
    static const std::regex place(R"(\[(?:\((\d+)u \+ start_byte_offset\)|start_byte_offset) / 16u\])");
    std::vector<std::pair<std::string, std::string>> readers;
    for (std::sregex_iterator it(source.glsl.begin(), source.glsl.end(), reader), last; it != last; ++it) {
        readers.emplace_back((*it)[1], (*it)[2]);
    }
    for (const auto& [name, value] : readers) {
        const std::regex call("\\b" + name + R"(\((\d+)u\))");
        std::string out;
        size_t done = 0;
        for (std::sregex_iterator it(source.glsl.begin(), source.glsl.end(), call), last; it != last; ++it) {
            const unsigned long offset = std::stoul((*it)[1]);
            std::string text;
            size_t copied = 0;
            for (std::sregex_iterator part(value.begin(), value.end(), place); part != last; ++part) {
                const unsigned long more = (*part)[1].matched ? std::stoul((*part)[1]) : 0;
                text.append(value, copied, static_cast<size_t>(part->position()) - copied);
                text += "[" + std::to_string((offset + more) / 16) + "u]";
                copied = static_cast<size_t>(part->position() + part->length());
            }
            text.append(value, copied, std::string::npos);
            if (offset % 16 != 0 || text.find("start_byte_offset") != std::string::npos) continue;
            out.append(source.glsl, done, static_cast<size_t>(it->position()) - done);
            out += text;
            done = static_cast<size_t>(it->position() + it->length());
        }
        if (done == 0) continue;
        out.append(source.glsl, done, std::string::npos);
        source.glsl = std::move(out);
        // Without a call left, it would only keep the block.
        const std::string head = " " + name + "(uint start_byte_offset)\n{\n    return " + value + ";\n}\n";
        if (source.glsl.find(" " + name + "(uint") == source.glsl.rfind(name + "(") - 1) {
            const size_t at = source.glsl.find(head);
            const size_t start = source.glsl.rfind('\n', at) + 1;
            source.glsl.erase(start, at + head.size() - start);
        }
    }
    struct Found {
        uint32_t slot;
        std::string text, name;
    };
    std::vector<Found> blocks;
    for (std::sregex_iterator it(source.glsl.begin(), source.glsl.end(), block), last; it != last; ++it) {
        blocks.push_back({static_cast<uint32_t>(std::stoul((*it)[1])), it->str(), (*it)[2]});
    }
    size_t declare = std::string::npos;
    for (const auto& found : blocks) {
        const auto ubo = std::find_if(source.ubos.begin(), source.ubos.end(),
                                      [&](const UboBinding& other) { return other.slot == found.slot; });
        if (ubo == source.ubos.end()) continue;
        ConstantRange range{ubo->group, ubo->binding, static_cast<uint32_t>(source.constantIndices.size()), 0};
        const std::string read = found.name + ".inner[";
        bool others = false;
        for (size_t at = 0; (at = source.glsl.find(read, at)) != std::string::npos;) {
            // As in uint x_8.inner[, whose name only ends the same.
            const bool whole = at == 0 || (!std::isalnum(static_cast<unsigned char>(source.glsl[at - 1])) &&
                                           source.glsl[at - 1] != '_');
            size_t end = at + read.size();
            uint32_t index = 0;
            const size_t digits = end;
            while (end < source.glsl.size() && std::isdigit(static_cast<unsigned char>(source.glsl[end]))) {
                index = index * 10 + static_cast<uint32_t>(source.glsl[end++] - '0');
            }
            if (!whole) {
                at = end;
                continue;
            }
            if (end == digits || source.glsl.compare(end, 2, "u]") != 0) {
                others = true;
                at = end;
                continue;
            }
            const auto first = source.constantIndices.begin() + range.first;
            auto place = std::find(first, source.constantIndices.end(), index);
            if (place == source.constantIndices.end()) {
                if (source.constantIndices.size() == kMaxConstants) {
                    others = true;
                    at = end;
                    continue;
                }
                source.constantIndices.push_back(index);
                place = source.constantIndices.end() - 1;
                ++range.count;
            }
            const std::string plain = array + "[" + std::to_string(place - source.constantIndices.begin()) + "u]";
            source.glsl.replace(at, end + 2 - at, plain);
            at += plain.size();
        }
        if (range.count) source.constants.push_back(range);
        const size_t text = source.glsl.find(found.text);
        if (!others) {
            source.glsl.erase(text, found.text.size());
            source.ubos.erase(ubo);
        }
        declare = std::min(declare, text);
    }
    if (!source.constantIndices.empty()) {
        source.glsl.insert(declare, "uniform highp uvec4 " + array + "[" +
                                        std::to_string(source.constantIndices.size()) + "];\n\n");
    }
}

// The colours of a GX shader's TEV stages in half precision, which a Mali-G31
// calculates twice as fast: the Wii itself has 8 to 11 bits there. Texture
// coordinates, depth and fog keep full precision.
void UseHalfPrecision(std::string& glsl) {
    const std::string entry = "vec4 fs_main_inner(VertexOutput _in)\n{\n";
    const size_t start = glsl.find(entry);
    if (start == std::string::npos || glsl.find("\n    vec4 prev = ", start) == std::string::npos) return;
    const std::string head = glsl.substr(0, start + entry.size());
    std::string body = glsl.substr(start + entry.size());

    // TEV's own variables, and the temporaries made of nothing else.
    std::set<std::string> half;
    static const std::regex named(R"(^    (vec[34]|float) (prev|tevreg\d+|rast\d+|sampled\d+) = )");
    static const std::regex temporary(R"(^ +(vec[234]|float) (_\d+) = (.*);$)");
    static const std::regex assigned(R"(^ +(prev|tevreg\d+)(\.[xyzw]+)? = )");
    static const std::regex identifier(R"([A-Za-z_][A-Za-z_0-9]*)");
    static const std::regex colour(R"(uintBitsToFloat\((fs_constants)\[(\d+)u\]\))");
    static const std::set<std::string> functions{"vec2", "vec3", "vec4", "bvec3", "mix", "min", "max", "clamp",
                                                 "floor", "roundEven", "x", "y", "z", "w", "xyz", "xxx", "yyy",
                                                 "zzz", "www", "tev_overflow_vec3f", "tev_overflow_f32"};
    std::set<std::string> colours;
    std::string out;
    for (size_t at = 0; at < body.size();) {
        const size_t end = std::min(body.find('\n', at), body.size());
        std::string line = body.substr(at, end - at);
        at = end + 1;
        std::smatch match;
        const auto uniforms = [&] {
            for (std::smatch found; std::regex_search(line, found, colour);) {
                const std::string name = "half_" + found[2].str();
                colours.insert("    mediump vec4 " + name + " = " + found[0].str() + ";\n");
                half.insert(name);
                line = found.prefix().str() + name + found.suffix().str();
            }
        };
        if (std::regex_search(line, match, named)) {
            half.insert(match[2]);
            if (line.find("texture") == std::string::npos) uniforms();
            line.insert(4, "mediump ");
        } else if (std::regex_search(line, assigned)) {
            uniforms();
        } else if (std::regex_match(line, match, temporary)) {
            // With each uniform colour in its place: only then is it one.
            const std::string value = std::regex_replace(match[3].str(), colour, "vec4");
            bool all = true, any = false;
            for (std::sregex_iterator it(value.begin(), value.end(), identifier), last; it != last && all; ++it) {
                const std::string name = it->str();
                if (half.count(name)) any = true;
                else all = functions.count(name) != 0;
            }
            if (all && any) {
                half.insert(match[2]);
                uniforms();
                line.insert(line.find_first_not_of(' '), "mediump ");
            }
        }
        out += line;
        if (end < body.size()) out += '\n';
    }
    std::string declared;
    for (const auto& line : colours) declared += line;
    glsl = head + declared + out;
    static const std::regex overflow(R"(\n(vec3|float) (tev_overflow_\w+)\((vec3|float) _in\)\n\{\n    (vec3|float) )");
    glsl = std::regex_replace(glsl, overflow, "\nmediump $1 $2(mediump $3 _in)\n{\n    mediump $4 ");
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
        // min, max and clamp without a test for NaN around each; the GPU's own
        // return the number of the two, as Metal's and Vulkan's do.
        options.relax_nan_checks = true;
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

    UsePlainUniforms(out, stage);
    if (stage == Stage::Fragment) UseHalfPrecision(out.glsl);
    if (stage == Stage::Vertex) {
        // No draw is of points, and with a size for them a Mali runs all of a
        // vertex shader for each vertex, not its position first and the rest
        // for what is seen.
        const std::string size = "    gl_PointSize = 1.0;\n";
        if (const size_t at = out.glsl.find(size); at != std::string::npos) out.glsl.erase(at, size.size());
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
