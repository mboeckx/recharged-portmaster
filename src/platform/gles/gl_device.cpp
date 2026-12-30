// SPDX-License-Identifier: CC0-1.0
#include "gl_device.hpp"

#include <EGL/egl.h>
#include <SDL2/SDL.h>

#include <dlfcn.h>
#include <malloc.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mscharged::gles {

Context& g_context = *new Context;
BlobCache g_cache;

// ---- Futures ----

uint64_t Instance::CreateFuture(WGPUCallbackMode mode, std::function<void()> callback) {
    std::lock_guard lock{m_mutex};
    const uint64_t id = m_next++;
    m_futures.emplace(id, Future{mode, false, std::move(callback)});
    return id;
}

void Instance::Complete(uint64_t id) {
    std::function<void()> callback;
    {
        std::lock_guard lock{m_mutex};
        const auto it = m_futures.find(id);
        if (it == m_futures.end()) return;
        if (it->second.mode == WGPUCallbackMode_AllowSpontaneous) {
            callback = std::move(it->second.callback);
            m_futures.erase(it);
        } else {
            it->second.ready = true;
        }
    }
    if (callback) callback();
    m_changed.notify_all();
}

WGPUWaitStatus Instance::WaitAny(size_t count, WGPUFutureWaitInfo* infos, uint64_t timeout) {
    using Clock = std::chrono::steady_clock;
    // A wait of centuries overflows the clock.
    const auto wait = std::chrono::nanoseconds(std::min<uint64_t>(timeout, 3'600'000'000'000ull));
    const auto deadline = Clock::now() + wait;
    std::vector<std::function<void()>> callbacks;
    {
        std::unique_lock lock{m_mutex};
        for (;;) {
            bool any = false;
            for (size_t i = 0; i < count; ++i) {
                infos[i].completed = false;
                const auto it = m_futures.find(infos[i].future.id);
                // A future that is gone has run its callback already.
                if (it != m_futures.end() && !it->second.ready) continue;
                infos[i].completed = any = true;
                if (it != m_futures.end()) {
                    callbacks.push_back(std::move(it->second.callback));
                    m_futures.erase(it);
                }
            }
            if (any || count == 0) break;
            if (timeout == 0 || m_changed.wait_until(lock, deadline) == std::cv_status::timeout) {
                if (Clock::now() >= deadline) return WGPUWaitStatus_TimedOut;
            }
        }
    }
    for (auto& callback : callbacks) {
        if (callback) callback();
    }
    return WGPUWaitStatus_Success;
}

void Instance::ProcessEvents() {
    std::vector<std::function<void()>> callbacks;
    {
        std::lock_guard lock{m_mutex};
        for (auto it = m_futures.begin(); it != m_futures.end();) {
            if (it->second.ready && it->second.mode != WGPUCallbackMode_WaitAnyOnly) {
                callbacks.push_back(std::move(it->second.callback));
                it = m_futures.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& callback : callbacks) {
        if (callback) callback();
    }
}

// ---- Context ----

namespace {

void* GetProc(const char* name) {
    return SDL_GL_GetProcAddress(name);
}

struct Egl {
    decltype(&eglGetCurrentDisplay) GetCurrentDisplay = nullptr;
    decltype(&eglGetCurrentContext) GetCurrentContext = nullptr;
    decltype(&eglQueryContext) QueryContext = nullptr;
    decltype(&eglChooseConfig) ChooseConfig = nullptr;
    decltype(&eglCreateContext) CreateContext = nullptr;
    decltype(&eglDestroyContext) DestroyContext = nullptr;
    decltype(&eglMakeCurrent) MakeCurrent = nullptr;
    decltype(&eglBindAPI) BindAPI = nullptr;

    bool Load() {
        void* library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) library = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
        if (!library) return false;
        const auto load = [&](auto& out, const char* name) {
            out = reinterpret_cast<std::remove_reference_t<decltype(out)>>(dlsym(library, name));
            return out != nullptr;
        };
        return load(GetCurrentDisplay, "eglGetCurrentDisplay") && load(GetCurrentContext, "eglGetCurrentContext") &&
               load(QueryContext, "eglQueryContext") && load(ChooseConfig, "eglChooseConfig") &&
               load(CreateContext, "eglCreateContext") && load(DestroyContext, "eglDestroyContext") &&
               load(MakeCurrent, "eglMakeCurrent") && load(BindAPI, "eglBindAPI");
    }
};
Egl g_egl;

} // namespace

bool Context::Start(SDL_Window* window) {
    if (Running()) {
        if (window == m_window) return true;
        std::fprintf(stderr, "[gles] a second window is not supported\n");
        return false;
    }
    m_window = window;
    m_context = SDL_GL_CreateContext(window);
    if (!m_context) {
        std::fprintf(stderr, "[gles] no OpenGL ES 3.1 context: %s\n", SDL_GetError());
        return false;
    }
    if (const char* missing = gl.Load(GetProc)) {
        std::fprintf(stderr, "[gles] the driver has no %s\n", missing);
        SDL_GL_DeleteContext(m_context);
        m_context = nullptr;
        return false;
    }
    ReadCaps(GetProc);
    std::fprintf(stderr, "[gles] %s, %s (s3tc %d, clip control %d, program binaries %d)\n", caps.renderer,
                 caps.version, caps.s3tc, caps.clipControl, caps.programBinaryFormats);

    // Contexts that share the programs made on the compile threads. Without
    // them (SDL on GLX, or no surfaceless contexts) programs are made on the
    // GL thread, which stalls drawing while it works.
    if (std::getenv("RECHARGED_GLES_NO_SHARED") == nullptr && g_egl.Load() &&
        (m_display = g_egl.GetCurrentDisplay()) != nullptr && g_egl.GetCurrentContext() != EGL_NO_CONTEXT) {
        EGLint id = 0;
        EGLConfig config = nullptr;
        EGLint count = 0;
        g_egl.QueryContext(m_display, g_egl.GetCurrentContext(), EGL_CONFIG_ID, &id);
        const EGLint choose[]{EGL_CONFIG_ID, id, EGL_NONE};
        const EGLint attributes[]{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
        // A handheld has four slow cores, and the game needs one of them.
        const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 2u, 4u) - 1;
        if (g_egl.ChooseConfig(m_display, choose, &config, 1, &count) && count == 1) {
            for (unsigned i = 0; i < threads; ++i) {
                EGLContext shared = g_egl.CreateContext(m_display, config, g_egl.GetCurrentContext(), attributes);
                if (shared == EGL_NO_CONTEXT) break;
                m_sharedContexts.push_back(shared);
            }
        }
    }
    SDL_GL_MakeCurrent(window, nullptr);

    m_stop = m_compileStop = false;
    m_running.store(true, std::memory_order_release);
    m_thread = std::thread(&Context::Run, this);
    bool shared = !m_sharedContexts.empty();
    if (shared) {
        // One thread proves that a context works without a surface.
        std::mutex mutex;
        std::condition_variable changed;
        int result = -1;
        std::thread probe([&] {
            g_egl.BindAPI(EGL_OPENGL_ES_API);
            const bool ok = g_egl.MakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_sharedContexts[0]);
            if (ok) g_egl.MakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            std::lock_guard lock{mutex};
            result = ok;
        });
        probe.join();
        shared = result == 1;
    }
    if (shared) {
        for (unsigned i = 0; i < m_sharedContexts.size(); ++i) m_compilers.emplace_back(&Context::Compile, this, i);
    } else {
        std::fprintf(stderr, "[gles] shaders compile on the GL thread\n");
    }
    return true;
}

void Context::Stop() {
    if (!Running()) return;
    {
        std::lock_guard lock{m_compileMutex};
        m_compileStop = true;
        m_compileTasks.clear();
    }
    m_compileWake.notify_all();
    for (auto& thread : m_compilers) thread.join();
    m_compilers.clear();
    {
        std::lock_guard lock{m_mutex};
        m_stop = true;
    }
    m_wake.notify_all();
    m_thread.join();
    for (void* context : m_sharedContexts) g_egl.DestroyContext(m_display, context);
    m_sharedContexts.clear();
    m_running.store(false, std::memory_order_release);
    SDL_GL_DeleteContext(m_context);
    m_context = nullptr;
    m_window = nullptr;
}

size_t Context::Waiting() {
    std::lock_guard lock{m_mutex};
    return m_tasks.size();
}

void Context::Post(std::function<void()> task) {
    {
        std::lock_guard lock{m_mutex};
        // Objects released after the context went took their names with them.
        if (!m_running.load(std::memory_order_relaxed)) return;
        m_tasks.push_back(std::move(task));
    }
    m_wake.notify_one();
}

void Context::PostFence(std::function<void()> done) {
    Post([this, done = std::move(done)]() mutable {
        const GLsync sync = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        gl.Flush();
        m_fences.push_back({sync, std::move(done)});
    });
}

void Context::Wait() {
    if (!Running()) return;
    std::mutex mutex;
    std::condition_variable changed;
    bool done = false;
    Post([&] {
        std::lock_guard lock{mutex};
        done = true;
        changed.notify_all();
    });
    std::unique_lock lock{mutex};
    changed.wait(lock, [&] { return done; });
}

void Context::PostCompile(std::function<void()> task, bool urgent) {
    if (m_compilers.empty()) {
        Post(std::move(task));
        return;
    }
    {
        std::lock_guard lock{m_compileMutex};
        if (urgent) m_compileTasks.push_front(std::move(task));
        else {
            m_compileTasks.push_back(std::move(task));
            ++m_compiled;
        }
    }
    m_compileWake.notify_one();
}

bool Context::PollFences(uint64_t waitNs) {
    bool any = false;
    while (!m_fences.empty()) {
        const GLenum status = gl.ClientWaitSync(m_fences.front().sync, 0, any ? 0 : waitNs);
        if (status == GL_TIMEOUT_EXPIRED) break;
        // GL_WAIT_FAILED too: a lost context must not hang the game's waits.
        auto fence = std::move(m_fences.front());
        m_fences.pop_front();
        gl.DeleteSync(fence.sync);
        if (fence.done) fence.done();
        any = true;
    }
    return any;
}

void Context::Run() {
    pthread_setname_np(pthread_self(), "gles");
    if (SDL_GL_MakeCurrent(m_window, m_context) != 0) {
        std::fprintf(stderr, "[gles] cannot use the context: %s\n", SDL_GetError());
        std::abort();
    }
    InitializeState();
    std::unique_lock lock{m_mutex};
    for (;;) {
        if (m_tasks.empty()) {
            if (m_stop) break;
            if (m_fences.empty()) {
                m_wake.wait(lock);
            } else {
                lock.unlock();
                PollFences(500'000);
                lock.lock();
            }
            continue;
        }
        auto task = std::move(m_tasks.front());
        m_tasks.pop_front();
        lock.unlock();
        task();
        task = nullptr; // releases what it holds here, not under the lock
        if (!m_fences.empty()) PollFences(0);
        lock.lock();
    }
    lock.unlock();
    gl.Finish();
    PollFences(1'000'000'000);
    SDL_GL_MakeCurrent(m_window, nullptr);
}

void Context::Compile(unsigned index) {
    pthread_setname_np(pthread_self(), "gles shaders");
    // Below the game's threads, whose frames matter more.
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);
    g_egl.BindAPI(EGL_OPENGL_ES_API);
    if (!g_egl.MakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_sharedContexts[index])) {
        std::fprintf(stderr, "[gles] shader thread %u has no context\n", index);
        std::abort();
    }
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock{m_compileMutex};
            m_compileWake.wait(lock, [this] { return m_compileStop || !m_compileTasks.empty(); });
            if (m_compileStop) break;
            task = std::move(m_compileTasks.front());
            m_compileTasks.pop_front();
        }
        task();
        task = nullptr;
        // The preparation at start leaves much freed memory with the allocator.
        std::unique_lock lock{m_compileMutex};
        if (m_compileTasks.empty() && m_compiled >= 64) {
            m_compiled = 0;
            lock.unlock();
            malloc_trim(0);
        }
    }
    g_egl.MakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

// ---- Objects ----

Device::~Device() {
    g_context.Wait();
    if (queue) queue->Release();
}

void Device::ReportError(WGPUErrorType type, const std::string& message) {
    std::fprintf(stderr, "[gles] %s\n", message.c_str());
    if (errors.callback) {
        auto handle = reinterpret_cast<WGPUDevice>(this);
        errors.callback(&handle, type, ToView(message.c_str()), errors.userdata1, errors.userdata2);
    }
}

Buffer::~Buffer() {
    if (memory) munmap(memory, std::max<uint64_t>(size, 1));
    std::array<GLuint, kStorageRing> textures{};
    for (size_t i = 0; i < textures.size(); ++i) textures[i] = storage[i].name;
    if (name || textures[0]) {
        g_context.Post([name = name, textures] {
            if (name) {
                gl.DeleteBuffers(1, &name);
                ForgetBuffer(name);
            }
            for (const GLuint texture : textures) {
                if (!texture) continue;
                gl.DeleteTextures(1, &texture);
                ForgetTexture(texture);
            }
        });
    }
}

uint64_t Texture::Bytes() const noexcept {
    if (!info) return 0;
    const uint64_t base = uint64_t{width} * height * std::max(1u, layers) * info->blockBytes / (info->blockSize * info->blockSize);
    return mips > 1 ? base * 4 / 3 : base;
}

Texture::~Texture() {
    if (name) {
        g_context.Post([name = name, bytes = Bytes()] {
            CountTexture(bytes, false);
            gl.DeleteTextures(1, &name);
            ForgetTexture(name);
        });
    }
}

Sampler::~Sampler() {
    if (name) {
        g_context.Post([name = name] {
            gl.DeleteSamplers(1, &name);
            ForgetSampler(name);
        });
    }
}

RenderPass::~RenderPass() {
    for (auto& command : commands) {
        if (!command.object) continue;
        switch (command.kind) {
        case PassCommand::Kind::Pipeline: static_cast<RenderPipeline*>(command.object)->Release(); break;
        case PassCommand::Kind::Group: static_cast<BindGroup*>(command.object)->Release(); break;
        case PassCommand::Kind::VertexBuffer:
        case PassCommand::Kind::IndexBuffer: static_cast<Buffer*>(command.object)->Release(); break;
        default: break;
        }
    }
}

const FormatInfo* FindFormat(WGPUTextureFormat format) noexcept {
    using Kind = FormatInfo::Kind;
#define FORMAT(name, ...) \
    case WGPUTextureFormat_##name: { \
        static constexpr FormatInfo info{__VA_ARGS__}; \
        return &info; \
    }
    switch (format) {
        FORMAT(R8Unorm, GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1)
        FORMAT(R8Uint, GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1, 1, Kind::Uint)
        FORMAT(R8Sint, GL_R8I, GL_RED_INTEGER, GL_BYTE, 1, 1, Kind::Sint)
        FORMAT(RG8Unorm, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2)
        FORMAT(RG8Uint, GL_RG8UI, GL_RG_INTEGER, GL_UNSIGNED_BYTE, 2, 1, Kind::Uint)
        FORMAT(R16Uint, GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, 2, 1, Kind::Uint)
        FORMAT(R16Sint, GL_R16I, GL_RED_INTEGER, GL_SHORT, 2, 1, Kind::Sint)
        FORMAT(R16Float, GL_R16F, GL_RED, GL_HALF_FLOAT, 2)
        FORMAT(RG16Float, GL_RG16F, GL_RG, GL_HALF_FLOAT, 4)
        FORMAT(RGBA8Unorm, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4)
        FORMAT(RGBA8UnormSrgb, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4)
        FORMAT(RGBA8Uint, GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, 4, 1, Kind::Uint)
        FORMAT(RGB10A2Unorm, GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4)
        FORMAT(RGBA16Float, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8)
        FORMAT(R32Float, GL_R32F, GL_RED, GL_FLOAT, 4)
        FORMAT(R32Uint, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 4, 1, Kind::Uint)
        FORMAT(RGBA32Float, GL_RGBA32F, GL_RGBA, GL_FLOAT, 16)
        FORMAT(RGBA32Uint, GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, 16, 1, Kind::Uint)
        FORMAT(Depth32Float, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4, 1, Kind::Depth)
        FORMAT(Depth24Plus, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 4, 1, Kind::Depth)
        FORMAT(Depth16Unorm, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, 2, 1, Kind::Depth)
        FORMAT(Depth24PlusStencil8, GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 4, 1,
               Kind::DepthStencil)
        FORMAT(BC1RGBAUnorm, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 0, 8, 4, Kind::Float,
               true)
        FORMAT(BC2RGBAUnorm, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, 0, 16, 4,
               Kind::Float, true)
        FORMAT(BC3RGBAUnorm, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 0, 16, 4,
               Kind::Float, true)
    default: return nullptr;
    }
#undef FORMAT
}

} // namespace mscharged::gles

extern "C" void MschargedGlesPrepareWindow(void) {
    // SDL's X11 driver would make the context with GLX, whose share group the
    // EGL compile contexts cannot join.
    SDL_SetHint(SDL_HINT_VIDEO_X11_FORCE_EGL, "1");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
}
