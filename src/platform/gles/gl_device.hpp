// SPDX-License-Identifier: CC0-1.0
// Objects of the WebGPU C API on OpenGL ES 3.1, for handhelds whose GPU has no
// Vulkan driver Dawn accepts (Mali-G31 on the RK3326).
//
// One thread owns the context. Everything that touches OpenGL is posted to it
// in order, which is WebGPU's queue order: a queue write copies its data and
// posts, a submit posts the recorded commands. Two compile threads with
// contexts of the same share group make programs.
//
// Mapped buffers are plain memory: a copy out of one hands its bytes to
// OpenGL, so it may be mapped again once the copy has run on the GL thread,
// without waiting for the GPU.
//
// The Mali-G31 has no storage buffers in vertex shaders. A Storage buffer is
// an R32UI texture here, kStorageWidth words wide, and the shaders read it
// with textureLoad (patches/aurora-gles).
#pragma once

#include "gl_api.hpp"
#include "gl_shader.hpp"
#include "gl_surface.h"

#include <webgpu/webgpu.h>

#include <array>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mscharged::gles {

inline constexpr uint32_t kStorageWidth = 2048;
inline constexpr uint32_t kStorageRowBytes = kStorageWidth * 4;
inline constexpr uint32_t kStorageRing = 3;

template <typename Derived>
struct RefCounted {
    std::atomic<uint32_t> refs{1};
    void AddRef() noexcept { refs.fetch_add(1, std::memory_order_relaxed); }
    void Release() noexcept {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete static_cast<Derived*>(this);
    }
};

// A counted reference to an object above.
template <typename T>
class Ref {
  public:
    Ref() = default;
    explicit Ref(T* object) noexcept : m_object(object) {
        if (m_object) m_object->AddRef();
    }
    static Ref Adopt(T* object) noexcept {
        Ref ref;
        ref.m_object = object;
        return ref;
    }
    Ref(const Ref& other) noexcept : Ref(other.m_object) {}
    Ref(Ref&& other) noexcept : m_object(other.m_object) { other.m_object = nullptr; }
    Ref& operator=(Ref other) noexcept {
        std::swap(m_object, other.m_object);
        return *this;
    }
    ~Ref() {
        if (m_object) m_object->Release();
    }
    T* get() const noexcept { return m_object; }
    T* operator->() const noexcept { return m_object; }
    explicit operator bool() const noexcept { return m_object != nullptr; }
    T* Detach() noexcept {
        T* object = m_object;
        m_object = nullptr;
        return object;
    }

  private:
    T* m_object = nullptr;
};

inline std::string ToString(WGPUStringView view) {
    if (!view.data) return {};
    return view.length == WGPU_STRLEN ? std::string(view.data) : std::string(view.data, view.length);
}
inline WGPUStringView ToView(const char* text) noexcept {
    return text ? WGPUStringView{text, WGPU_STRLEN} : WGPUStringView{nullptr, 0};
}

struct Instance : RefCounted<Instance> {
    // The callback of a future runs in WaitAny, in ProcessEvents, or on the
    // completing thread, as its mode allows.
    uint64_t CreateFuture(WGPUCallbackMode mode, std::function<void()> callback);
    void Complete(uint64_t future);
    WGPUWaitStatus WaitAny(size_t count, WGPUFutureWaitInfo* infos, uint64_t timeout);
    void ProcessEvents();

  private:
    struct Future {
        WGPUCallbackMode mode = WGPUCallbackMode_WaitAnyOnly;
        bool ready = false;
        std::function<void()> callback;
    };
    std::mutex m_mutex;
    std::condition_variable m_changed;
    uint64_t m_next = 1;
    std::unordered_map<uint64_t, Future> m_futures;
};

// The OpenGL side. There is one context, made with the first surface.
class Context {
  public:
    // On the thread that made the window.
    bool Start(SDL_Window* window);
    void Stop();
    bool Running() const noexcept { return m_running.load(std::memory_order_acquire); }
    SDL_Window* Window() const noexcept { return m_window; }

    void Post(std::function<void()> task);
    size_t Waiting(); // tasks posted and not yet begun
    // Runs `done` on the GL thread once the GPU has finished all posted work.
    void PostFence(std::function<void()> done);
    void Wait(); // until everything posted so far has run
    void PostCompile(std::function<void()> task, bool urgent);

  private:
    void Run();
    void Compile(unsigned index);
    bool PollFences(uint64_t waitNs);

    SDL_Window* m_window = nullptr;
    void* m_context = nullptr;
    std::atomic<bool> m_running{false};
    bool m_stop = false;
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<std::function<void()>> m_tasks;
    struct Fence {
        GLsync sync;
        std::function<void()> done;
    };
    std::deque<Fence> m_fences; // GL thread only

    std::vector<std::thread> m_compilers;
    std::vector<void*> m_sharedContexts;
    void* m_display = nullptr;
    std::mutex m_compileMutex;
    std::condition_variable m_compileWake;
    std::deque<std::function<void()>> m_compileTasks;
    bool m_compileStop = false;
    unsigned m_compiled = 0; // in the background, since memory was last given back
};

extern Context& g_context; // never destroyed: its threads wait on it until the process ends
extern BlobCache g_cache;

struct Adapter : RefCounted<Adapter> {
    Ref<Instance> instance;
};

struct Queue;
struct Device : RefCounted<Device> {
    Ref<Instance> instance;
    Ref<Adapter> adapter;
    Queue* queue = nullptr; // counted by the device's own reference
    uint64_t lostFuture = 0;
    WGPULoggingCallbackInfo logging{};
    WGPUUncapturedErrorCallbackInfo errors{};

    ~Device();
    void ReportError(WGPUErrorType type, const std::string& message);
};

struct Queue : RefCounted<Queue> {
    Device* device = nullptr; // the queue is counted by its device
};

struct FormatInfo {
    GLenum internal = GL_RGBA8;
    GLenum format = GL_RGBA;
    GLenum type = GL_UNSIGNED_BYTE;
    uint8_t blockBytes = 4;
    uint8_t blockSize = 1;
    enum class Kind : uint8_t { Float, Uint, Sint, Depth, DepthStencil } kind = Kind::Float;
    bool compressed = false;
};
const FormatInfo* FindFormat(WGPUTextureFormat format) noexcept;

struct Buffer : RefCounted<Buffer> {
    Ref<Instance> instance;
    uint64_t size = 0;
    WGPUBufferUsage usage = WGPUBufferUsage_None;
    std::atomic<WGPUBufferMapState> mapState{WGPUBufferMapState_Unmapped};
    uint8_t* memory = nullptr; // a mappable buffer's, or one mapped at creation
    bool mappable = false;

    // GL thread
    GLuint name = 0;
    uint64_t allocated = 0;
    std::vector<uint8_t> uniforms; // what a uniform buffer holds, for plain uniforms
    struct Rows {
        GLuint name = 0;
        uint32_t rows = 0;
    };
    std::array<Rows, kStorageRing> storage{};
    uint32_t storageIndex = 0;

    bool IsStorage() const noexcept { return (usage & WGPUBufferUsage_Storage) != 0; }
    // GL thread: writes bytes the GPU reads from here on. A write at offset 0
    // starts new contents: what earlier commands read stays as it was.
    void Write(uint64_t offset, const void* data, uint64_t bytes);
    ~Buffer();
};

struct Texture : RefCounted<Texture> {
    uint32_t width = 1, height = 1, layers = 1, mips = 1;
    WGPUTextureDimension dimension = WGPUTextureDimension_2D;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    WGPUTextureUsage usage = WGPUTextureUsage_None;
    const FormatInfo* info = nullptr;
    bool window = false; // the surface's: the default framebuffer
    GLenum target = GL_TEXTURE_2D;

    // GL thread
    GLuint name = 0;
    GLint baseMip = 0, maxMip = 1000;
    std::array<GLint, 4> swizzle{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
    uint64_t Bytes() const noexcept; // about: the driver adds its own
    ~Texture();
};

struct TextureView : RefCounted<TextureView> {
    Ref<Texture> texture;
    WGPUTextureViewDimension dimension = WGPUTextureViewDimension_2D;
    uint32_t baseMip = 0, mips = 1, baseLayer = 0, layers = 1;
    std::array<GLint, 4> swizzle{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
};

struct Sampler : RefCounted<Sampler> {
    GLuint name = 0; // GL thread
    ~Sampler();
};

struct ShaderModule : RefCounted<ShaderModule> {
    std::string wgsl;
    uint64_t hash = 0;
};

struct BindGroupLayout : RefCounted<BindGroupLayout> {
    std::vector<uint32_t> dynamicBindings; // ascending
};

struct BindGroup : RefCounted<BindGroup> {
    struct Entry {
        uint32_t binding = 0;
        int dynamicIndex = -1;
        Ref<Buffer> buffer;
        uint64_t offset = 0, size = 0;
        Ref<Sampler> sampler;
        Ref<TextureView> view;
    };
    std::vector<Entry> entries;
    const Entry* Find(uint32_t binding) const noexcept {
        for (const auto& entry : entries) {
            if (entry.binding == binding) return &entry;
        }
        return nullptr;
    }
};

struct PipelineLayout : RefCounted<PipelineLayout> {
    std::vector<Ref<BindGroupLayout>> groups;
};

// A linked program, shared by the pipelines with the same shader text.
// The driver keeps each linked program's intermediate code, 1.5 MB and more on
// Mesa: the game's 650 would fill a handheld's memory. A program is therefore
// compiled once, kept as its binary in the cache, and made anew from that by
// the first draw that uses it.
struct Program {
    GLuint name = 0; // 0: in the cache only
    std::string binaryKey, vertexKey, fragmentKey;
    std::mutex loading;                 // held while it is loaded
    std::atomic<bool> ready{false};     // `name` and the locations are set
    std::atomic<bool> requested{false};
    bool failed = false;                // under `loading`
    std::vector<UboBinding> ubos;
    std::vector<TextureBinding> textures;
    GLint clipFix = -1;
    GLint immediates[2]{-1, -1};
    uint32_t immediateWords[2]{0, 0};
    struct Constants {
        std::vector<ConstantRange> ranges;
        std::vector<uint32_t> indices;
        std::vector<uint32_t> values; // GL thread: what the program holds, 4 for each index
        GLint location = -1;
        bool set = false;
    } constants[2];

    // GL thread: what the program's uniforms hold.
    std::array<uint32_t, 32> immediateState{};
    bool immediatesSet = false;
    float flip = 0.0f;
    ~Program();
};

// Loads the program unless it is ready; any thread with a context.
bool EnsureProgram(Program& program);
// A frame being recorded will draw with it: a shader thread loads it meanwhile.
void RequestProgram(const std::shared_ptr<Program>& program);
void CountProgram(std::chrono::nanoseconds loading);

struct RenderPipeline : RefCounted<RenderPipeline> {
    Ref<PipelineLayout> layout;
    std::shared_ptr<Program> program;
    GLenum topology = GL_TRIANGLES;
    GLenum cull = GL_NONE;
    bool frontCw = false;
    bool depthTest = false, depthWrite = false;
    GLenum depthFunc = GL_ALWAYS;
    float depthBias = 0, depthBiasSlope = 0;
    bool stencil = false;
    uint32_t stencilRead = 0xff, stencilWrite = 0xff;
    struct Face {
        GLenum func = GL_ALWAYS, fail = GL_KEEP, depthFail = GL_KEEP, pass = GL_KEEP;
    } faces[2];
    bool blend = false;
    GLenum colorEquation = GL_FUNC_ADD, alphaEquation = GL_FUNC_ADD;
    GLenum colorSrc = GL_ONE, colorDst = GL_ZERO, alphaSrc = GL_ONE, alphaDst = GL_ZERO;
    uint8_t colorMask = 0xf;
    struct Attribute {
        uint32_t location, buffer, offset, stride, divisor;
        GLint components;
        GLenum type;
        bool normalized, integer;
    };
    std::vector<Attribute> attributes;
};

struct ComputePipeline : RefCounted<ComputePipeline> {};

struct QuerySet : RefCounted<QuerySet> {
    WGPUQueryType type = WGPUQueryType_Occlusion;
    uint32_t count = 0;
};

struct PassCommand {
    enum class Kind : uint8_t {
        Pipeline, Group, VertexBuffer, IndexBuffer, Viewport, Scissor, BlendConstant, StencilReference,
        Immediates, Draw, DrawIndexed,
    };
    Kind kind;
    uint8_t index = 0;
    uint16_t count = 0;
    union {
        float f[6];
        uint32_t u[6];
        uint64_t q[3];
    };
    void* object = nullptr; // a reference the pass owns
};

struct RenderPass {
    struct Color {
        Ref<TextureView> view;
        WGPULoadOp load = WGPULoadOp_Load;
        WGPUStoreOp store = WGPUStoreOp_Store;
        WGPUColor clear{};
    };
    std::vector<Color> colors;
    Ref<TextureView> depth;
    WGPULoadOp depthLoad = WGPULoadOp_Load, stencilLoad = WGPULoadOp_Load;
    WGPUStoreOp depthStore = WGPUStoreOp_Store;
    float depthClear = 1.0f;
    uint32_t stencilClear = 0;
    std::vector<PassCommand> commands;
    std::vector<uint32_t> immediates;

    RenderPass() = default;
    RenderPass(RenderPass&& other) noexcept = default;
    RenderPass& operator=(RenderPass&&) = delete;
    ~RenderPass();
};

struct Copy {
    enum class Kind : uint8_t { BufferToBuffer, BufferToTexture, TextureToBuffer, TextureToTexture } kind;
    Ref<Buffer> srcBuffer, dstBuffer;
    Ref<Texture> srcTexture, dstTexture;
    uint64_t srcOffset = 0, dstOffset = 0, bytes = 0;
    uint32_t srcMip = 0, dstMip = 0, bytesPerRow = 0, rowsPerImage = 0;
    WGPUOrigin3D srcOrigin{}, dstOrigin{};
    WGPUExtent3D size{};
};

struct CommandBuffer : RefCounted<CommandBuffer> {
    struct Op {
        std::unique_ptr<RenderPass> pass; // else a copy
        std::unique_ptr<Copy> copy;
    };
    std::vector<Op> ops;
};

struct CommandEncoder : RefCounted<CommandEncoder> {
    std::vector<CommandBuffer::Op> ops;
};
struct RenderPassEncoder : RefCounted<RenderPassEncoder> {
    Ref<CommandEncoder> encoder;
    std::unique_ptr<RenderPass> pass = std::make_unique<RenderPass>();
};
struct ComputePassEncoder : RefCounted<ComputePassEncoder> {};

struct Surface : RefCounted<Surface> {
    SDL_Window* window = nullptr;
    Ref<Texture> texture;
};

// gl_commands.cpp, GL thread
void InitializeState();
void Execute(CommandBuffer& commands);
void UploadTexture(Texture& texture, uint32_t mip, const WGPUOrigin3D& origin, const WGPUExtent3D& size,
                   const uint8_t* data, uint32_t bytesPerRow, uint32_t rowsPerImage);
void CreateTextureStorage(Texture& texture);
void ForgetTexture(GLuint name);
void CountTexture(uint64_t bytes, bool made);
void ForgetProgram(GLuint name);
void ForgetSampler(GLuint name);
void ForgetBuffer(GLuint name);
void BindTextureForEdit(GLenum target, GLuint name);
void Present();

// gl_pipeline.cpp, any thread; the error text when it fails
Ref<RenderPipeline> BuildPipeline(const WGPURenderPipelineDescriptor& descriptor, std::string& error);

} // namespace mscharged::gles
