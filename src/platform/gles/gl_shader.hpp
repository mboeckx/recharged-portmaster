// SPDX-License-Identifier: CC0-1.0
// WGSL to GLSL ES 3.10 (Tint, then SPIRV-Cross), with the bindings a pipeline
// has to fill in, and the cache of the results.
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace mscharged::gles {

enum class Stage : uint8_t { Vertex, Fragment };

struct UboBinding {
    uint32_t slot = 0;
    uint32_t group = 0;
    uint32_t binding = 0;
};

// Constants of a uniform buffer that the shader reads as plain uniforms,
// `count` of them from kConstantNames[stage] element `first` on.
struct ConstantRange {
    uint32_t group = 0;
    uint32_t binding = 0;
    uint32_t first = 0;
    uint32_t count = 0;
};

struct TextureBinding {
    uint32_t unit = 0;
    uint32_t texGroup = 0;
    uint32_t texBinding = 0;
    uint32_t sampGroup = 0;
    uint32_t sampBinding = 0;
    uint32_t noSampler = 0; // textureLoad only
};

struct StageSource {
    std::string glsl;
    std::vector<UboBinding> ubos;
    std::vector<TextureBinding> textures;
    std::vector<ConstantRange> constants;
    std::vector<uint32_t> constantIndices; // of each: which vec4 of its buffer
    // 32-bit words of the immediates block, 0 without one. The uniform is
    // kImmediateName[stage].
    uint32_t immediateWords = 0;
    std::string cacheKey; // where TranslateStage keeps it
};

// Uniform and texture unit numbers are per context, not per stage: the vertex
// stage takes the upper ones.
inline constexpr uint32_t kFragmentUnits = 12;
inline constexpr uint32_t kFragmentUbos = 6;
inline constexpr const char* kConstantNames[2]{"vs_constants", "fs_constants"};
inline constexpr uint32_t kMaxConstants = 64; // of one stage, vec4s

uint64_t HashBytes(const void* data, size_t size, uint64_t seed = 14695981039346656037ull) noexcept;

using CacheLoadFn = size_t (*)(const void* key, size_t keySize, void* value, size_t valueSize);
using CacheStoreFn = void (*)(const void* key, size_t keySize, const void* value, size_t valueSize);

// The device's cache callbacks, one caller at a time.
class BlobCache {
  public:
    void Set(CacheLoadFn load, CacheStoreFn store) noexcept;
    bool Load(const std::string& key, std::vector<uint8_t>& value);
    bool Has(const std::string& key);
    void Store(const std::string& key, const void* value, size_t size);

  private:
    std::mutex m_mutex;
    CacheLoadFn m_load = nullptr;
    CacheStoreFn m_store = nullptr;
};

// Safe to call from several threads.
bool TranslateStage(const std::string& wgsl, uint64_t wgslHash, const std::string& entryPoint, Stage stage,
                    BlobCache& cache, StageSource& out, std::string& error);
// A stage translated before, by its cacheKey.
bool LoadStage(BlobCache& cache, const std::string& key, StageSource& out);

} // namespace mscharged::gles
