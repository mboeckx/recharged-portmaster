// SPDX-License-Identifier: CC0-1.0
// The WebGPU C API over gl_device.hpp, and the parts of dawn::native and
// dawn::platform Aurora links against (as src/platform/switch/deko3d has them).
#include "gl_device.hpp"

#include <SDL2/SDL.h>
#include <dawn/native/DawnNative.h>
#include <dawn/platform/DawnPlatform.h>
#include <webgpu/webgpu.h>
#include <webgpu/webgpu_cpp.h>

#include <sys/mman.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

// ---- dawn::native & dawn::platform bindings ----
namespace dawn::native {

DawnInstanceDescriptor::DawnInstanceDescriptor() {
    sType = wgpu::SType::DawnInstanceDescriptor;
}

bool DawnInstanceDescriptor::operator==(const DawnInstanceDescriptor& rhs) const {
    return sType == rhs.sType && nextInChain == rhs.nextInChain &&
           additionalRuntimeSearchPathsCount == rhs.additionalRuntimeSearchPathsCount &&
           additionalRuntimeSearchPaths == rhs.additionalRuntimeSearchPaths &&
           platform == rhs.platform &&
           backendValidationLevel == rhs.backendValidationLevel &&
           beginCaptureOnStartup == rhs.beginCaptureOnStartup &&
           loggingCallbackInfo.nextInChain == rhs.loggingCallbackInfo.nextInChain &&
           loggingCallbackInfo.callback == rhs.loggingCallbackInfo.callback &&
           loggingCallbackInfo.userdata1 == rhs.loggingCallbackInfo.userdata1 &&
           loggingCallbackInfo.userdata2 == rhs.loggingCallbackInfo.userdata2;
}

Adapter::Adapter() = default;
Adapter::Adapter(AdapterBase* impl) : mImpl(impl) {
    if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter::~Adapter() {
    if (mImpl) wgpuAdapterRelease(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter::Adapter(const Adapter& other) : mImpl(other.mImpl) {
    if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
}
Adapter& Adapter::operator=(const Adapter& other) {
    if (this != &other) {
        if (mImpl) wgpuAdapterRelease(reinterpret_cast<WGPUAdapter>(mImpl));
        mImpl = other.mImpl;
        if (mImpl) wgpuAdapterAddRef(reinterpret_cast<WGPUAdapter>(mImpl));
    }
    return *this;
}
void Adapter::SetUseTieredLimits(bool) {}
bool Adapter::SupportsExternalImages() const {
    return false;
}
Adapter::operator bool() const {
    return mImpl != nullptr;
}
WGPUDevice Adapter::CreateDevice(const WGPUDeviceDescriptor* desc) {
    return mImpl ? wgpuAdapterCreateDevice(reinterpret_cast<WGPUAdapter>(mImpl), desc) : nullptr;
}
WGPUDevice Adapter::CreateDevice(const wgpu::DeviceDescriptor* desc) {
    return CreateDevice(reinterpret_cast<const WGPUDeviceDescriptor*>(desc));
}
WGPUAdapter Adapter::Get() const {
    return reinterpret_cast<WGPUAdapter>(mImpl);
}
void Adapter::ResetInternalDeviceForTesting() {}

Instance::Instance(const WGPUInstanceDescriptor* desc)
    : mImpl(reinterpret_cast<InstanceBase*>(wgpuCreateInstance(desc))) {}
Instance::Instance(const wgpu::InstanceDescriptor* desc)
    : mImpl(reinterpret_cast<InstanceBase*>(
          wgpuCreateInstance(reinterpret_cast<const WGPUInstanceDescriptor*>(desc)))) {}
Instance::Instance(InstanceBase* impl) : mImpl(impl) {
    if (mImpl) wgpuInstanceAddRef(reinterpret_cast<WGPUInstance>(mImpl));
}
Instance::~Instance() {
    if (mImpl) wgpuInstanceRelease(reinterpret_cast<WGPUInstance>(mImpl));
}
WGPUInstance Instance::Get() const {
    return reinterpret_cast<WGPUInstance>(mImpl);
}

std::vector<Adapter> Instance::EnumerateAdapters(const WGPURequestAdapterOptions*) const {
    if (!mImpl) return {};
    auto* ad = new mscharged::gles::Adapter();
    ad->instance = mscharged::gles::Ref<mscharged::gles::Instance>(
        reinterpret_cast<mscharged::gles::Instance*>(mImpl));
    std::vector<Adapter> out;
    out.emplace_back(reinterpret_cast<AdapterBase*>(ad));
    ad->Release();
    return out;
}

std::vector<Adapter> Instance::EnumerateAdapters(const wgpu::RequestAdapterOptions* options) const {
    return EnumerateAdapters(reinterpret_cast<const WGPURequestAdapterOptions*>(options));
}

void Instance::SetBackendValidationLevel(BackendValidationLevel) {}
void Instance::DisconnectDawnPlatform() {}

std::vector<const char*> GetTogglesUsed(const wgpu::Adapter&) {
    return {};
}
std::vector<const char*> GetTogglesUsed(WGPUDevice) {
    return {};
}
bool DeviceTick(WGPUDevice device) {
    wgpuDeviceTick(device);
    return false;
}
bool InstanceProcessEvents(WGPUInstance instance) {
    wgpuInstanceProcessEvents(instance);
    return false;
}
void PerformIdleTasks(const wgpu::Device&) {}
bool ReduceMemoryUsage(WGPUDevice) {
    return false;
}
bool IsDeviceLost(WGPUDevice) {
    return false;
}

}  // namespace dawn::native

namespace dawn::platform {

CachingInterface::CachingInterface() = default;
CachingInterface::~CachingInterface() = default;
Platform::Platform() = default;
Platform::~Platform() = default;

const unsigned char* Platform::GetTraceCategoryEnabledFlag(TraceCategory) {
    static const unsigned char disabled = 0;
    return &disabled;
}
double Platform::MonotonicallyIncreasingTime() {
    return 0.0;
}
uint64_t Platform::AddTraceEvent(char, const unsigned char*, const char*, uint64_t, double, int,
                                 const char**, const unsigned char*, const uint64_t*, unsigned char) {
    return 0;
}
void Platform::HistogramCustomCounts(const char*, int, int, int, int) {}
void Platform::HistogramCustomCountsHPC(const char*, int, int, int, int) {}
void Platform::HistogramEnumeration(const char*, int, int) {}
void Platform::HistogramSparse(const char*, int) {}
void Platform::HistogramBoolean(const char*, bool) {}
CachingInterface* Platform::GetCachingInterface() {
    return nullptr;
}
std::unique_ptr<WorkerTaskPool> Platform::CreateWorkerTaskPool() {
    return nullptr;
}
std::unique_ptr<JobHandle> WorkerTaskPool::PostWorkerJob(PostWorkerJobCallback, void*) {
    return nullptr;
}
bool Platform::IsFeatureEnabled(Features) {
    return false;
}
void Platform::ReportProgress() {}

}  // namespace dawn::platform


namespace {

namespace g = mscharged::gles;
using g::Copy;
using g::PassCommand;
using g::Ref;
using g::ToView;

template <typename T, typename H>
T* As(H handle) noexcept {
    return reinterpret_cast<T*>(handle);
}

const WGPUChainedStruct* FindChain(const WGPUChainedStruct* chain, WGPUSType type) noexcept {
    for (; chain; chain = chain->next) {
        if (chain->sType == type) return chain;
    }
    return nullptr;
}

std::vector<WGPUFeatureName> Features() {
    std::vector<WGPUFeatureName> features{WGPUFeatureName_CoreFeaturesAndLimits,
                                          WGPUFeatureName_TextureComponentSwizzle};
    if (g::caps.s3tc) features.push_back(WGPUFeatureName_TextureCompressionBC);
    return features;
}

void FillLimits(WGPULimits* limits) {
    auto* next = limits->nextInChain;
    *limits = {};
    limits->nextInChain = next;
    const auto size = static_cast<uint32_t>(std::clamp(g::caps.maxTextureSize, 2048, 8192));
    limits->maxTextureDimension1D = size;
    limits->maxTextureDimension2D = size;
    limits->maxTextureDimension3D = 512;
    limits->maxTextureArrayLayers = 256;
    limits->maxBindGroups = 4;
    limits->maxBindGroupsPlusVertexBuffers = 12;
    limits->maxBindingsPerBindGroup = 64;
    limits->maxDynamicUniformBuffersPerPipelineLayout = 8;
    limits->maxDynamicStorageBuffersPerPipelineLayout = 4;
    limits->maxSampledTexturesPerShaderStage = 16;
    limits->maxSamplersPerShaderStage = 16;
    limits->maxStorageBuffersPerShaderStage = 8; // textures; see gl_device.hpp
    limits->maxStorageTexturesPerShaderStage = 4;
    limits->maxUniformBuffersPerShaderStage = g::kFragmentUbos;
    limits->maxUniformBufferBindingSize = 65536;
    limits->maxStorageBufferBindingSize = 128u * 1024u * 1024u;
    limits->minUniformBufferOffsetAlignment = static_cast<uint32_t>(std::clamp(g::caps.uniformOffsetAlignment, 32, 256));
    limits->minStorageBufferOffsetAlignment = 256;
    limits->maxVertexBuffers = 8;
    limits->maxBufferSize = 256u * 1024u * 1024u;
    limits->maxVertexAttributes = 16;
    limits->maxVertexBufferArrayStride = 2048;
    limits->maxInterStageShaderVariables = 15;
    limits->maxColorAttachments = 4;
    limits->maxColorAttachmentBytesPerSample = 32;
    limits->maxComputeWorkgroupStorageSize = 16384;
    limits->maxComputeInvocationsPerWorkgroup = 256;
    limits->maxComputeWorkgroupSizeX = 256;
    limits->maxComputeWorkgroupSizeY = 256;
    limits->maxComputeWorkgroupSizeZ = 64;
    limits->maxComputeWorkgroupsPerDimension = 65535;
    limits->maxImmediateSize = 128;
}

void FillInfo(WGPUAdapterInfo* info) {
    auto* next = info->nextInChain;
    *info = {};
    info->nextInChain = next;
    info->vendor = ToView(g::caps.vendor);
    info->architecture = ToView("");
    info->device = ToView(g::caps.renderer);
    info->description = ToView(g::caps.version);
    // Aurora asks for this backend; see cmake/Dawn.cmake.
    info->backendType = WGPUBackendType_Vulkan;
    info->adapterType = WGPUAdapterType_IntegratedGPU;
    info->subgroupMinSize = info->subgroupMaxSize = 4;
}

// Dawn's cache callbacks behind the plain ones of BlobCache, which lets only
// one caller in at a time.
WGPUDawnLoadCacheDataCallbackInfo g_load{};
WGPUDawnStoreCacheDataCallbackInfo g_store{};
size_t LoadCache(const void* key, size_t keySize, void* value, size_t valueSize) {
    return g_load.callback(keySize, static_cast<const uint8_t*>(key), valueSize, static_cast<uint8_t*>(value),
                           g_load.userdata1, g_load.userdata2);
}
void StoreCache(const void* key, size_t keySize, const void* value, size_t valueSize) {
    g_store.callback(keySize, static_cast<const uint8_t*>(key), valueSize, static_cast<const uint8_t*>(value),
                     g_store.userdata1, g_store.userdata2);
}

// A future whose result is known already.
WGPUFuture Done(g::Instance& instance, WGPUCallbackMode mode, std::function<void()> callback) {
    const uint64_t id = instance.CreateFuture(mode, std::move(callback));
    instance.Complete(id);
    return {id};
}

GLint Swizzle(WGPUComponentSwizzle swizzle, GLint fallback) noexcept {
    switch (swizzle) {
    case WGPUComponentSwizzle_Zero: return GL_ZERO;
    case WGPUComponentSwizzle_One: return GL_ONE;
    case WGPUComponentSwizzle_R: return GL_RED;
    case WGPUComponentSwizzle_G: return GL_GREEN;
    case WGPUComponentSwizzle_B: return GL_BLUE;
    case WGPUComponentSwizzle_A: return GL_ALPHA;
    default: return fallback;
    }
}

GLint Address(WGPUAddressMode mode) noexcept {
    switch (mode) {
    case WGPUAddressMode_Repeat: return GL_REPEAT;
    case WGPUAddressMode_MirrorRepeat: return GL_MIRRORED_REPEAT;
    default: return GL_CLAMP_TO_EDGE;
    }
}

uint64_t RowBytes(const WGPUTexelCopyBufferLayout& layout) noexcept {
    return layout.bytesPerRow == WGPU_COPY_STRIDE_UNDEFINED ? 0 : layout.bytesPerRow;
}
uint64_t ImageRows(const WGPUTexelCopyBufferLayout& layout) noexcept {
    return layout.rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED ? 0 : layout.rowsPerImage;
}

// Bytes a texture upload reads from the start of its layout.
uint64_t UploadBytes(const g::FormatInfo& info, const WGPUTexelCopyBufferLayout& layout, const WGPUExtent3D& size) {
    const uint64_t row = uint64_t{(size.width + info.blockSize - 1) / info.blockSize} * info.blockBytes;
    const uint64_t rows = (size.height + info.blockSize - 1) / info.blockSize;
    const uint64_t stride = RowBytes(layout) ? RowBytes(layout) : row;
    const uint64_t imageRows = ImageRows(layout) ? ImageRows(layout) : rows;
    const uint64_t layers = std::max(1u, size.depthOrArrayLayers);
    return rows == 0 ? 0 : stride * (imageRows * (layers - 1) + rows - 1) + row;
}

// A render pipeline descriptor and all it points to, for another thread.
struct PipelineCopy {
    WGPURenderPipelineDescriptor desc{};
    Ref<g::PipelineLayout> layout;
    Ref<g::ShaderModule> vertex, fragmentModule;
    std::string vertexEntry, fragmentEntry;
    WGPUDepthStencilState depth{};
    WGPUFragmentState fragment{};
    std::vector<WGPUColorTargetState> targets;
    std::vector<WGPUBlendState> blends;
    std::vector<WGPUVertexBufferLayout> buffers;
    std::vector<std::vector<WGPUVertexAttribute>> attributes;

    explicit PipelineCopy(const WGPURenderPipelineDescriptor& source)
        : desc(source), layout(As<g::PipelineLayout>(source.layout)), vertex(As<g::ShaderModule>(source.vertex.module)) {
        desc.nextInChain = nullptr;
        desc.label = {};
        const auto keep = [](std::string& text, WGPUStringView& view) {
            if (!view.data) return;
            text = g::ToString(view);
            view = {text.data(), text.size()};
        };
        keep(vertexEntry, desc.vertex.entryPoint);
        buffers.assign(source.vertex.buffers, source.vertex.buffers + source.vertex.bufferCount);
        for (auto& buffer : buffers) {
            attributes.emplace_back(buffer.attributes, buffer.attributes + buffer.attributeCount);
            buffer.attributes = attributes.back().data();
        }
        desc.vertex.buffers = buffers.data();
        if (source.depthStencil) {
            depth = *source.depthStencil;
            desc.depthStencil = &depth;
        }
        if (source.fragment) {
            fragment = *source.fragment;
            fragmentModule = Ref<g::ShaderModule>(As<g::ShaderModule>(fragment.module));
            keep(fragmentEntry, fragment.entryPoint);
            targets.assign(fragment.targets, fragment.targets + fragment.targetCount);
            blends.resize(targets.size());
            for (size_t i = 0; i < targets.size(); ++i) {
                if (!targets[i].blend) continue;
                blends[i] = *targets[i].blend;
                targets[i].blend = &blends[i];
            }
            fragment.targets = targets.data();
            desc.fragment = &fragment;
        }
    }
    PipelineCopy(const PipelineCopy&) = delete;
};

g::RenderPass* Pass(WGPURenderPassEncoder encoder) noexcept {
    auto* pass = As<g::RenderPassEncoder>(encoder);
    return pass ? pass->pass.get() : nullptr; // null once it has ended
}

PassCommand* Record(WGPURenderPassEncoder encoder, PassCommand::Kind kind) {
    auto* pass = Pass(encoder);
    if (!pass) return nullptr;
    auto& command = pass->commands.emplace_back();
    command.kind = kind;
    std::memset(command.u, 0, sizeof command.u);
    return &command;
}

template <typename T, typename H>
void* Hold(H handle) noexcept {
    auto* object = As<T>(handle);
    if (object) object->AddRef();
    return object;
}

void Append(WGPUCommandEncoder encoder, std::unique_ptr<Copy> copy) {
    As<g::CommandEncoder>(encoder)->ops.push_back({nullptr, std::move(copy)});
}

} // namespace

extern "C" {

// Reference counts, and labels nobody reads
#define GLES_OBJECT(Name, Type) \
    void wgpu##Name##AddRef(WGPU##Name object) { \
        if (object) As<g::Type>(object)->AddRef(); \
    } \
    void wgpu##Name##Release(WGPU##Name object) { \
        if (object) As<g::Type>(object)->Release(); \
    }
#define GLES_LABELLED(Name, Type) \
    GLES_OBJECT(Name, Type) \
    void wgpu##Name##SetLabel(WGPU##Name, WGPUStringView) {}

GLES_OBJECT(Instance, Instance)
GLES_OBJECT(Adapter, Adapter)
GLES_LABELLED(Device, Device)
GLES_LABELLED(Queue, Queue)
GLES_LABELLED(Surface, Surface)
GLES_LABELLED(Buffer, Buffer)
GLES_LABELLED(Texture, Texture)
GLES_LABELLED(TextureView, TextureView)
GLES_LABELLED(Sampler, Sampler)
GLES_LABELLED(ShaderModule, ShaderModule)
GLES_LABELLED(BindGroupLayout, BindGroupLayout)
GLES_LABELLED(BindGroup, BindGroup)
GLES_LABELLED(PipelineLayout, PipelineLayout)
GLES_LABELLED(RenderPipeline, RenderPipeline)
GLES_LABELLED(ComputePipeline, ComputePipeline)
GLES_LABELLED(QuerySet, QuerySet)
GLES_LABELLED(CommandEncoder, CommandEncoder)
GLES_LABELLED(CommandBuffer, CommandBuffer)
GLES_LABELLED(RenderPassEncoder, RenderPassEncoder)
GLES_LABELLED(ComputePassEncoder, ComputePassEncoder)

// ---- Instance ----
WGPUInstance wgpuCreateInstance(WGPUInstanceDescriptor const*) {
    return reinterpret_cast<WGPUInstance>(new g::Instance());
}
void wgpuInstanceProcessEvents(WGPUInstance instance) {
    if (instance) As<g::Instance>(instance)->ProcessEvents();
}
WGPUWaitStatus wgpuInstanceWaitAny(WGPUInstance instance, size_t count, WGPUFutureWaitInfo* futures,
                                   uint64_t timeout) {
    return instance ? As<g::Instance>(instance)->WaitAny(count, futures, timeout) : WGPUWaitStatus_Error;
}
WGPUBool wgpuInstanceHasWGSLLanguageFeature(WGPUInstance, WGPUWGSLLanguageFeatureName) {
    return 1;
}
void wgpuInstanceGetWGSLLanguageFeatures(WGPUInstance, WGPUSupportedWGSLLanguageFeatures* features) {
    if (features) *features = {};
}
WGPUSurface wgpuInstanceCreateSurface(WGPUInstance instance, WGPUSurfaceDescriptor const* desc) {
    if (!instance || !desc) return nullptr;
    const auto* source = reinterpret_cast<const MschargedSurfaceSourceSDL2Window*>(
        FindChain(desc->nextInChain, MSCHARGED_STYPE_SURFACE_SOURCE_SDL2_WINDOW));
    // The context comes first: the adapter describes its driver.
    if (!source || !source->window || !g::g_context.Start(source->window)) return nullptr;
    auto* surface = new g::Surface();
    surface->window = source->window;
    return reinterpret_cast<WGPUSurface>(surface);
}
WGPUFuture wgpuInstanceRequestAdapter(WGPUInstance instance, WGPURequestAdapterOptions const*,
                                      WGPURequestAdapterCallbackInfo info) {
    if (!instance) return {0};
    g::Adapter* adapter = nullptr;
    if (g::g_context.Running()) {
        adapter = new g::Adapter();
        adapter->instance = Ref<g::Instance>(As<g::Instance>(instance));
    }
    return Done(*As<g::Instance>(instance), info.mode, [info, adapter] {
        info.callback(adapter ? WGPURequestAdapterStatus_Success : WGPURequestAdapterStatus_Unavailable,
                      reinterpret_cast<WGPUAdapter>(adapter), ToView(adapter ? "" : "no OpenGL ES 3.1 context"),
                      info.userdata1, info.userdata2);
    });
}

// ---- Adapter ----
WGPUInstance wgpuAdapterGetInstance(WGPUAdapter adapter) {
    if (!adapter) return nullptr;
    return reinterpret_cast<WGPUInstance>(Ref<g::Instance>(As<g::Adapter>(adapter)->instance).Detach());
}
WGPUStatus wgpuAdapterGetLimits(WGPUAdapter, WGPULimits* limits) {
    if (limits) FillLimits(limits);
    return WGPUStatus_Success;
}
WGPUStatus wgpuAdapterGetInfo(WGPUAdapter, WGPUAdapterInfo* info) {
    if (info) FillInfo(info);
    return WGPUStatus_Success;
}
void wgpuAdapterInfoFreeMembers(WGPUAdapterInfo) {}
WGPUBool wgpuAdapterHasFeature(WGPUAdapter, WGPUFeatureName feature) {
    const auto features = Features();
    return std::find(features.begin(), features.end(), feature) != features.end();
}
void wgpuAdapterGetFeatures(WGPUAdapter, WGPUSupportedFeatures* out) {
    if (!out) return;
    static const auto features = Features();
    out->featureCount = features.size();
    out->features = features.data();
}
void wgpuSupportedFeaturesFreeMembers(WGPUSupportedFeatures) {}

WGPUDevice wgpuAdapterCreateDevice(WGPUAdapter handle, WGPUDeviceDescriptor const* desc) {
    auto* adapter = As<g::Adapter>(handle);
    if (!adapter || !g::g_context.Running()) return nullptr;
    auto* device = new g::Device();
    device->adapter = Ref<g::Adapter>(adapter);
    device->instance = adapter->instance;
    if (desc) {
        device->errors = desc->uncapturedErrorCallbackInfo;
        if (const auto* cache = reinterpret_cast<const WGPUDawnCacheDeviceDescriptor*>(
                FindChain(desc->nextInChain, WGPUSType_DawnCacheDeviceDescriptor))) {
            g_load = cache->dawnLoadCacheDataCallbackInfo;
            g_store = cache->dawnStoreCacheDataCallbackInfo;
        }
    }
    g::g_cache.Set(g_load.callback ? LoadCache : nullptr, g_store.callback ? StoreCache : nullptr);
    device->queue = new g::Queue();
    device->queue->device = device;
    device->lostFuture = device->instance->CreateFuture(WGPUCallbackMode_WaitAnyOnly, nullptr);
    return reinterpret_cast<WGPUDevice>(device);
}
WGPUFuture wgpuAdapterRequestDevice(WGPUAdapter adapter, WGPUDeviceDescriptor const* desc,
                                    WGPURequestDeviceCallbackInfo info) {
    if (!adapter) return {0};
    WGPUDevice device = wgpuAdapterCreateDevice(adapter, desc);
    return Done(*As<g::Adapter>(adapter)->instance.get(), info.mode, [info, device] {
        info.callback(device ? WGPURequestDeviceStatus_Success : WGPURequestDeviceStatus_Error, device, ToView(""),
                      info.userdata1, info.userdata2);
    });
}

// ---- Device ----
void wgpuDeviceDestroy(WGPUDevice device) {
    if (!device) return;
    g::g_context.Wait();
    g::g_cache.Set(nullptr, nullptr); // its owner may go now
}
void wgpuDeviceTick(WGPUDevice device) {
    if (device) As<g::Device>(device)->instance->ProcessEvents();
}
WGPUQueue wgpuDeviceGetQueue(WGPUDevice device) {
    if (!device) return nullptr;
    auto* queue = As<g::Device>(device)->queue;
    queue->AddRef();
    return reinterpret_cast<WGPUQueue>(queue);
}
WGPUAdapter wgpuDeviceGetAdapter(WGPUDevice device) {
    if (!device) return nullptr;
    return reinterpret_cast<WGPUAdapter>(Ref<g::Adapter>(As<g::Device>(device)->adapter).Detach());
}
WGPUStatus wgpuDeviceGetAdapterInfo(WGPUDevice, WGPUAdapterInfo* info) {
    return wgpuAdapterGetInfo(nullptr, info);
}
WGPUStatus wgpuDeviceGetLimits(WGPUDevice, WGPULimits* limits) {
    return wgpuAdapterGetLimits(nullptr, limits);
}
WGPUBool wgpuDeviceHasFeature(WGPUDevice, WGPUFeatureName feature) {
    return wgpuAdapterHasFeature(nullptr, feature);
}
void wgpuDeviceGetFeatures(WGPUDevice, WGPUSupportedFeatures* features) {
    wgpuAdapterGetFeatures(nullptr, features);
}
WGPUFuture wgpuDeviceGetLostFuture(WGPUDevice device) {
    return {device ? As<g::Device>(device)->lostFuture : 0};
}
void wgpuDeviceSetLoggingCallback(WGPUDevice device, WGPULoggingCallbackInfo info) {
    if (device) As<g::Device>(device)->logging = info;
}
void wgpuDevicePushErrorScope(WGPUDevice, WGPUErrorFilter) {}
WGPUFuture wgpuDevicePopErrorScope(WGPUDevice device, WGPUPopErrorScopeCallbackInfo info) {
    if (!device) return {0};
    return Done(*As<g::Device>(device)->instance.get(), info.mode, [info] {
        info.callback(WGPUPopErrorScopeStatus_Success, WGPUErrorType_NoError, ToView(""), info.userdata1,
                      info.userdata2);
    });
}
void wgpuDeviceInjectError(WGPUDevice device, WGPUErrorType type, WGPUStringView message) {
    if (device) As<g::Device>(device)->ReportError(type, g::ToString(message));
}

// ---- Queue ----
void wgpuQueueSubmit(WGPUQueue queue, size_t count, WGPUCommandBuffer const* buffers) {
    if (!queue) return;
    for (size_t i = 0; i < count; ++i) {
        if (!buffers[i]) continue;
        g::g_context.Post(
            [commands = Ref<g::CommandBuffer>(As<g::CommandBuffer>(buffers[i]))] { g::Execute(*commands.get()); });
    }
}
WGPUFuture wgpuQueueOnSubmittedWorkDone(WGPUQueue queue, WGPUQueueWorkDoneCallbackInfo info) {
    if (!queue) return {0};
    auto instance = As<g::Queue>(queue)->device->instance;
    const uint64_t id = instance->CreateFuture(info.mode, [info] {
        if (info.callback) info.callback(WGPUQueueWorkDoneStatus_Success, ToView(""), info.userdata1, info.userdata2);
    });
    g::g_context.PostFence([instance, id] { instance->Complete(id); });
    return {id};
}
void wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer handle, uint64_t offset, void const* data, size_t size) {
    auto* buffer = As<g::Buffer>(handle);
    if (!queue || !buffer || !data || size == 0 || offset + size > buffer->size) return;
    const auto* bytes = static_cast<const uint8_t*>(data);
    g::g_context.Post([buffer = Ref<g::Buffer>(buffer), offset, copy = std::vector<uint8_t>(bytes, bytes + size)] {
        buffer->Write(offset, copy.data(), copy.size());
    });
}
void wgpuQueueWriteTexture(WGPUQueue queue, WGPUTexelCopyTextureInfo const* target, void const* data, size_t dataSize,
                           WGPUTexelCopyBufferLayout const* layout, WGPUExtent3D const* size) {
    if (!queue || !target || !target->texture || !data || !layout || !size) return;
    auto* texture = As<g::Texture>(target->texture);
    const uint64_t bytes = UploadBytes(*texture->info, *layout, *size);
    if (bytes == 0 || layout->offset + bytes > dataSize) return;
    const auto* first = static_cast<const uint8_t*>(data) + layout->offset;
    g::g_context.Post([texture = Ref<g::Texture>(texture), mip = target->mipLevel, origin = target->origin,
                       size = *size, row = static_cast<uint32_t>(RowBytes(*layout)),
                       rows = static_cast<uint32_t>(ImageRows(*layout)),
                       copy = std::vector<uint8_t>(first, first + bytes)] {
        g::UploadTexture(*texture.get(), mip, origin, size, copy.data(), row, rows);
    });
}

// ---- Surface ----
WGPUStatus wgpuSurfaceGetCapabilities(WGPUSurface, WGPUAdapter, WGPUSurfaceCapabilities* out) {
    if (!out) return WGPUStatus_Error;
    static const WGPUTextureFormat formats[]{WGPUTextureFormat_RGBA8Unorm};
    static const WGPUPresentMode modes[]{WGPUPresentMode_Fifo, WGPUPresentMode_Immediate};
    static const WGPUCompositeAlphaMode alphas[]{WGPUCompositeAlphaMode_Opaque};
    out->usages = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    out->formatCount = 1;
    out->formats = formats;
    out->presentModeCount = 2;
    out->presentModes = modes;
    out->alphaModeCount = 1;
    out->alphaModes = alphas;
    return WGPUStatus_Success;
}
void wgpuSurfaceCapabilitiesFreeMembers(WGPUSurfaceCapabilities) {}
void wgpuSurfaceConfigure(WGPUSurface handle, WGPUSurfaceConfiguration const* config) {
    auto* surface = As<g::Surface>(handle);
    if (!surface || !config) return;
    auto* texture = new g::Texture();
    texture->window = true;
    texture->width = std::max(1u, config->width);
    texture->height = std::max(1u, config->height);
    texture->format = WGPUTextureFormat_RGBA8Unorm;
    texture->info = g::FindFormat(texture->format);
    texture->usage = config->usage;
    surface->texture = Ref<g::Texture>::Adopt(texture);
    const int interval = config->presentMode == WGPUPresentMode_Fifo ? 1 : 0;
    g::g_context.Post([interval] { SDL_GL_SetSwapInterval(interval); });
}
void wgpuSurfaceUnconfigure(WGPUSurface surface) {
    if (surface) As<g::Surface>(surface)->texture = {};
}
void wgpuSurfaceGetCurrentTexture(WGPUSurface surface, WGPUSurfaceTexture* out) {
    if (!out) return;
    out->texture = nullptr;
    out->status = WGPUSurfaceGetCurrentTextureStatus_Error;
    if (!surface || !As<g::Surface>(surface)->texture) return;
    out->texture = reinterpret_cast<WGPUTexture>(Ref<g::Texture>(As<g::Surface>(surface)->texture).Detach());
    out->status = WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal;
}
WGPUStatus wgpuSurfacePresent(WGPUSurface surface) {
    if (!surface) return WGPUStatus_Error;
    g::g_context.Post([] { g::Present(); });
    return WGPUStatus_Success;
}

// ---- Buffer ----
WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice device, WGPUBufferDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* buffer = new g::Buffer();
    buffer->instance = As<g::Device>(device)->instance;
    buffer->size = desc->size;
    buffer->usage = desc->usage;
    buffer->mappable = (desc->usage & (WGPUBufferUsage_MapRead | WGPUBufferUsage_MapWrite)) != 0;
    if (buffer->mappable || desc->mappedAtCreation) {
        // Pages come with their first use, so a large staging buffer costs
        // only what a frame fills.
        void* memory = mmap(nullptr, std::max<uint64_t>(desc->size, 1), PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (memory == MAP_FAILED) {
            buffer->Release();
            As<g::Device>(device)->ReportError(WGPUErrorType_OutOfMemory, "no memory for a buffer");
            return nullptr;
        }
        buffer->memory = static_cast<uint8_t*>(memory);
    }
    if (desc->mappedAtCreation) buffer->mapState = WGPUBufferMapState_Mapped;
    return reinterpret_cast<WGPUBuffer>(buffer);
}
void wgpuBufferDestroy(WGPUBuffer) {} // when the last reference goes
uint64_t wgpuBufferGetSize(WGPUBuffer buffer) {
    return buffer ? As<g::Buffer>(buffer)->size : 0;
}
WGPUBufferUsage wgpuBufferGetUsage(WGPUBuffer buffer) {
    return buffer ? As<g::Buffer>(buffer)->usage : WGPUBufferUsage_None;
}
WGPUBufferMapState wgpuBufferGetMapState(WGPUBuffer buffer) {
    return buffer ? As<g::Buffer>(buffer)->mapState.load() : WGPUBufferMapState_Unmapped;
}
void* wgpuBufferGetMappedRange(WGPUBuffer handle, size_t offset, size_t size) {
    auto* buffer = As<g::Buffer>(handle);
    if (!buffer || !buffer->memory || offset > buffer->size) return nullptr;
    if (size != WGPU_WHOLE_MAP_SIZE && size > buffer->size - offset) return nullptr;
    return buffer->memory + offset;
}
void const* wgpuBufferGetConstMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
    return wgpuBufferGetMappedRange(buffer, offset, size);
}
WGPUStatus wgpuBufferWriteMappedRange(WGPUBuffer buffer, size_t offset, void const* data, size_t size) {
    void* target = wgpuBufferGetMappedRange(buffer, offset, size);
    if (!target) return WGPUStatus_Error;
    std::memcpy(target, data, size);
    return WGPUStatus_Success;
}
WGPUStatus wgpuBufferReadMappedRange(WGPUBuffer buffer, size_t offset, void* data, size_t size) {
    const void* source = wgpuBufferGetConstMappedRange(buffer, offset, size);
    if (!source) return WGPUStatus_Error;
    std::memcpy(data, source, size);
    return WGPUStatus_Success;
}
void wgpuBufferUnmap(WGPUBuffer handle) {
    auto* buffer = As<g::Buffer>(handle);
    if (!buffer || buffer->mapState.exchange(WGPUBufferMapState_Unmapped) != WGPUBufferMapState_Mapped) return;
    // One that is only copied from (an upload) stays in this memory.
    if (!buffer->mappable && buffer->memory && (buffer->usage & WGPUBufferUsage_CopySrc) == 0) {
        g::g_context.Post([buffer = Ref<g::Buffer>(buffer)] {
            uint8_t* memory = buffer->memory;
            buffer->Write(0, memory, buffer->size);
            buffer->memory = nullptr;
            munmap(memory, std::max<uint64_t>(buffer->size, 1));
        });
    }
}
WGPUFuture wgpuBufferMapAsync(WGPUBuffer handle, WGPUMapMode, size_t, size_t, WGPUBufferMapCallbackInfo info) {
    auto* buffer = As<g::Buffer>(handle);
    if (!buffer) return {0};
    buffer->mapState = WGPUBufferMapState_Pending;
    const uint64_t id = buffer->instance->CreateFuture(info.mode, [info, buffer = Ref<g::Buffer>(buffer)] {
        buffer->mapState = WGPUBufferMapState_Mapped;
        if (info.callback) info.callback(WGPUMapAsyncStatus_Success, ToView(""), info.userdata1, info.userdata2);
    });
    // Every copy out of the buffer posted so far has read it by then.
    g::g_context.Post([instance = buffer->instance, id] { instance->Complete(id); });
    return {id};
}

// ---- Texture ----
WGPUTexture wgpuDeviceCreateTexture(WGPUDevice device, WGPUTextureDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    const auto* info = g::FindFormat(desc->format);
    if (!info || desc->sampleCount > 1 || desc->dimension == WGPUTextureDimension_3D) {
        As<g::Device>(device)->ReportError(WGPUErrorType_Validation,
                                           "unsupported texture, format " + std::to_string(desc->format) + ", " +
                                               std::to_string(desc->sampleCount) + " samples");
        return nullptr;
    }
    auto* texture = new g::Texture();
    texture->width = std::max(1u, desc->size.width);
    texture->height = std::max(1u, desc->size.height);
    texture->layers = std::max(1u, desc->size.depthOrArrayLayers);
    texture->mips = std::max(1u, desc->mipLevelCount);
    texture->dimension = desc->dimension;
    texture->format = desc->format;
    texture->usage = desc->usage;
    texture->info = info;
    texture->target = texture->layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
    g::g_context.Post([texture = Ref<g::Texture>(texture)] { g::CreateTextureStorage(*texture.get()); });
    return reinterpret_cast<WGPUTexture>(texture);
}
void wgpuTextureDestroy(WGPUTexture) {} // when the last reference goes
uint32_t wgpuTextureGetWidth(WGPUTexture t) {
    return t ? As<g::Texture>(t)->width : 0;
}
uint32_t wgpuTextureGetHeight(WGPUTexture t) {
    return t ? As<g::Texture>(t)->height : 0;
}
uint32_t wgpuTextureGetDepthOrArrayLayers(WGPUTexture t) {
    return t ? As<g::Texture>(t)->layers : 0;
}
uint32_t wgpuTextureGetMipLevelCount(WGPUTexture t) {
    return t ? As<g::Texture>(t)->mips : 0;
}
uint32_t wgpuTextureGetSampleCount(WGPUTexture) {
    return 1;
}
WGPUTextureDimension wgpuTextureGetDimension(WGPUTexture t) {
    return t ? As<g::Texture>(t)->dimension : WGPUTextureDimension_2D;
}
WGPUTextureFormat wgpuTextureGetFormat(WGPUTexture t) {
    return t ? As<g::Texture>(t)->format : WGPUTextureFormat_Undefined;
}
WGPUTextureUsage wgpuTextureGetUsage(WGPUTexture t) {
    return t ? As<g::Texture>(t)->usage : WGPUTextureUsage_None;
}
WGPUTextureView wgpuTextureCreateView(WGPUTexture handle, WGPUTextureViewDescriptor const* desc) {
    auto* texture = As<g::Texture>(handle);
    if (!texture) return nullptr;
    auto* view = new g::TextureView();
    view->texture = Ref<g::Texture>(texture);
    view->dimension = texture->layers > 1 ? WGPUTextureViewDimension_2DArray : WGPUTextureViewDimension_2D;
    view->mips = texture->mips;
    view->layers = texture->layers;
    if (desc) {
        if (desc->dimension != WGPUTextureViewDimension_Undefined) view->dimension = desc->dimension;
        view->baseMip = std::min(desc->baseMipLevel, texture->mips - 1);
        view->mips = std::min(desc->mipLevelCount, texture->mips - view->baseMip);
        view->baseLayer = std::min(desc->baseArrayLayer, texture->layers - 1);
        view->layers = std::min(desc->arrayLayerCount, texture->layers - view->baseLayer);
        if (const auto* swizzle = reinterpret_cast<const WGPUTextureComponentSwizzleDescriptor*>(
                FindChain(desc->nextInChain, WGPUSType_TextureComponentSwizzleDescriptor))) {
            view->swizzle = {Swizzle(swizzle->swizzle.r, GL_RED), Swizzle(swizzle->swizzle.g, GL_GREEN),
                             Swizzle(swizzle->swizzle.b, GL_BLUE), Swizzle(swizzle->swizzle.a, GL_ALPHA)};
        }
    }
    return reinterpret_cast<WGPUTextureView>(view);
}

WGPUSampler wgpuDeviceCreateSampler(WGPUDevice device, WGPUSamplerDescriptor const* source) {
    if (!device) return nullptr;
    auto* sampler = new g::Sampler();
    WGPUSamplerDescriptor desc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    if (source) desc = *source;
    g::g_context.Post([sampler = Ref<g::Sampler>(sampler), desc] {
        const bool linear = desc.minFilter == WGPUFilterMode_Linear;
        const bool linearMips = desc.mipmapFilter == WGPUMipmapFilterMode_Linear;
        const GLint min = linear ? (linearMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST)
                                 : (linearMips ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST);
        auto& gl = g::gl;
        gl.GenSamplers(1, &sampler->name);
        const GLuint name = sampler->name;
        gl.SamplerParameteri(name, GL_TEXTURE_MIN_FILTER, min);
        gl.SamplerParameteri(name, GL_TEXTURE_MAG_FILTER,
                             desc.magFilter == WGPUFilterMode_Linear ? GL_LINEAR : GL_NEAREST);
        gl.SamplerParameteri(name, GL_TEXTURE_WRAP_S, Address(desc.addressModeU));
        gl.SamplerParameteri(name, GL_TEXTURE_WRAP_T, Address(desc.addressModeV));
        gl.SamplerParameteri(name, GL_TEXTURE_WRAP_R, Address(desc.addressModeW));
        gl.SamplerParameterf(name, GL_TEXTURE_MIN_LOD, desc.lodMinClamp);
        gl.SamplerParameterf(name, GL_TEXTURE_MAX_LOD, desc.lodMaxClamp);
        if (g::caps.anisotropic && desc.maxAnisotropy > 1) {
            gl.SamplerParameterf(name, GL_TEXTURE_MAX_ANISOTROPY_EXT,
                                 std::min(static_cast<float>(desc.maxAnisotropy), g::caps.maxAnisotropy));
        }
    });
    return reinterpret_cast<WGPUSampler>(sampler);
}

// ---- Shaders, layouts, groups ----
WGPUShaderModule wgpuDeviceCreateShaderModule(WGPUDevice device, WGPUShaderModuleDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* module = new g::ShaderModule();
    if (const auto* wgsl = reinterpret_cast<const WGPUShaderSourceWGSL*>(
            FindChain(desc->nextInChain, WGPUSType_ShaderSourceWGSL))) {
        module->wgsl = g::ToString(wgsl->code);
        module->hash = g::HashBytes(module->wgsl.data(), module->wgsl.size());
    }
    return reinterpret_cast<WGPUShaderModule>(module);
}
WGPUBindGroupLayout wgpuDeviceCreateBindGroupLayout(WGPUDevice device, WGPUBindGroupLayoutDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* layout = new g::BindGroupLayout();
    for (size_t i = 0; i < desc->entryCount; ++i) {
        const auto& entry = desc->entries[i];
        if (entry.buffer.type != WGPUBufferBindingType_BindingNotUsed && entry.buffer.hasDynamicOffset) {
            layout->dynamicBindings.push_back(entry.binding);
        }
    }
    std::sort(layout->dynamicBindings.begin(), layout->dynamicBindings.end());
    return reinterpret_cast<WGPUBindGroupLayout>(layout);
}
WGPUBindGroup wgpuDeviceCreateBindGroup(WGPUDevice device, WGPUBindGroupDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* group = new g::BindGroup();
    group->entries.reserve(desc->entryCount);
    const auto* layout = As<g::BindGroupLayout>(desc->layout);
    for (size_t i = 0; i < desc->entryCount; ++i) {
        const auto& source = desc->entries[i];
        auto& entry = group->entries.emplace_back();
        entry.binding = source.binding;
        entry.buffer = Ref<g::Buffer>(As<g::Buffer>(source.buffer));
        entry.offset = source.offset;
        entry.size = source.size;
        if (entry.buffer && source.size == WGPU_WHOLE_SIZE) entry.size = entry.buffer->size - source.offset;
        entry.sampler = Ref<g::Sampler>(As<g::Sampler>(source.sampler));
        entry.view = Ref<g::TextureView>(As<g::TextureView>(source.textureView));
        if (!layout) continue;
        const auto& dynamic = layout->dynamicBindings;
        const auto it = std::find(dynamic.begin(), dynamic.end(), source.binding);
        if (it != dynamic.end()) entry.dynamicIndex = static_cast<int>(it - dynamic.begin());
    }
    return reinterpret_cast<WGPUBindGroup>(group);
}
WGPUPipelineLayout wgpuDeviceCreatePipelineLayout(WGPUDevice device, WGPUPipelineLayoutDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* layout = new g::PipelineLayout();
    for (size_t i = 0; i < desc->bindGroupLayoutCount; ++i) {
        layout->groups.emplace_back(As<g::BindGroupLayout>(desc->bindGroupLayouts[i]));
    }
    return reinterpret_cast<WGPUPipelineLayout>(layout);
}

// ---- Pipelines ----
WGPUFuture wgpuDeviceCreateRenderPipelineAsync(WGPUDevice handle, WGPURenderPipelineDescriptor const* desc,
                                               WGPUCreateRenderPipelineAsyncCallbackInfo info) {
    if (!handle || !desc) return {0};
    struct Result {
        Ref<g::RenderPipeline> pipeline;
        std::string error;
    };
    auto result = std::make_shared<Result>();
    auto instance = As<g::Device>(handle)->instance;
    const uint64_t id = instance->CreateFuture(info.mode, [info, result] {
        const bool ok = static_cast<bool>(result->pipeline);
        info.callback(ok ? WGPUCreatePipelineAsyncStatus_Success : WGPUCreatePipelineAsyncStatus_InternalError,
                      reinterpret_cast<WGPURenderPipeline>(result->pipeline.Detach()), ToView(result->error.c_str()),
                      info.userdata1, info.userdata2);
    });
    g::g_context.PostCompile(
        [copy = std::make_shared<PipelineCopy>(*desc), result, instance, id] {
            result->pipeline = g::BuildPipeline(copy->desc, result->error);
            if (!result->pipeline) std::fprintf(stderr, "[gles] pipeline failed: %s\n", result->error.c_str());
            instance->Complete(id);
        },
        false);
    return {id};
}
WGPURenderPipeline wgpuDeviceCreateRenderPipeline(WGPUDevice handle, WGPURenderPipelineDescriptor const* desc) {
    if (!handle || !desc) return nullptr;
    // The caller waits, so its descriptor may be used as it is.
    std::mutex mutex;
    std::condition_variable changed;
    bool done = false;
    Ref<g::RenderPipeline> pipeline;
    std::string error;
    g::g_context.PostCompile(
        [&] {
            auto built = g::BuildPipeline(*desc, error);
            std::lock_guard lock{mutex};
            pipeline = std::move(built);
            done = true;
            changed.notify_all();
        },
        true);
    std::unique_lock lock{mutex};
    changed.wait(lock, [&] { return done; });
    if (!pipeline) As<g::Device>(handle)->ReportError(WGPUErrorType_Internal, "pipeline failed: " + error);
    return reinterpret_cast<WGPURenderPipeline>(pipeline.Detach());
}
WGPUBindGroupLayout wgpuRenderPipelineGetBindGroupLayout(WGPURenderPipeline handle, uint32_t index) {
    const auto* pipeline = As<g::RenderPipeline>(handle);
    if (!pipeline || !pipeline->layout || index >= pipeline->layout->groups.size()) return nullptr;
    return reinterpret_cast<WGPUBindGroupLayout>(Ref<g::BindGroupLayout>(pipeline->layout->groups[index]).Detach());
}
// Aurora's only compute work reads a depth value back, for a function the game
// uses in screenshots alone. It gets no result here.
WGPUComputePipeline wgpuDeviceCreateComputePipeline(WGPUDevice device, WGPUComputePipelineDescriptor const*) {
    return device ? reinterpret_cast<WGPUComputePipeline>(new g::ComputePipeline()) : nullptr;
}

// ---- Queries: none ----
WGPUQuerySet wgpuDeviceCreateQuerySet(WGPUDevice device, WGPUQuerySetDescriptor const* desc) {
    if (!device || !desc) return nullptr;
    auto* set = new g::QuerySet();
    set->type = desc->type;
    set->count = desc->count;
    return reinterpret_cast<WGPUQuerySet>(set);
}
void wgpuQuerySetDestroy(WGPUQuerySet) {}
WGPUQueryType wgpuQuerySetGetType(WGPUQuerySet set) {
    return set ? As<g::QuerySet>(set)->type : WGPUQueryType_Occlusion;
}
uint32_t wgpuQuerySetGetCount(WGPUQuerySet set) {
    return set ? As<g::QuerySet>(set)->count : 0;
}

// ---- Command encoder ----
WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(WGPUDevice device, WGPUCommandEncoderDescriptor const*) {
    return device ? reinterpret_cast<WGPUCommandEncoder>(new g::CommandEncoder()) : nullptr;
}
WGPUCommandBuffer wgpuCommandEncoderFinish(WGPUCommandEncoder encoder, WGPUCommandBufferDescriptor const*) {
    if (!encoder) return nullptr;
    auto* commands = new g::CommandBuffer();
    commands->ops = std::move(As<g::CommandEncoder>(encoder)->ops);
    return reinterpret_cast<WGPUCommandBuffer>(commands);
}
void wgpuCommandEncoderPushDebugGroup(WGPUCommandEncoder, WGPUStringView) {}
void wgpuCommandEncoderPopDebugGroup(WGPUCommandEncoder) {}
void wgpuCommandEncoderInsertDebugMarker(WGPUCommandEncoder, WGPUStringView) {}
void wgpuCommandEncoderCopyBufferToBuffer(WGPUCommandEncoder encoder, WGPUBuffer source, uint64_t sourceOffset,
                                          WGPUBuffer target, uint64_t targetOffset, uint64_t size) {
    if (!encoder || !source || !target || size == 0) return;
    auto copy = std::make_unique<Copy>();
    copy->kind = Copy::Kind::BufferToBuffer;
    copy->srcBuffer = Ref<g::Buffer>(As<g::Buffer>(source));
    copy->dstBuffer = Ref<g::Buffer>(As<g::Buffer>(target));
    copy->srcOffset = sourceOffset;
    copy->dstOffset = targetOffset;
    copy->bytes = size == WGPU_WHOLE_SIZE ? copy->srcBuffer->size - sourceOffset : size;
    Append(encoder, std::move(copy));
}
void wgpuCommandEncoderCopyBufferToTexture(WGPUCommandEncoder encoder, WGPUTexelCopyBufferInfo const* source,
                                           WGPUTexelCopyTextureInfo const* target, WGPUExtent3D const* size) {
    if (!encoder || !source || !source->buffer || !target || !target->texture || !size) return;
    auto copy = std::make_unique<Copy>();
    copy->kind = Copy::Kind::BufferToTexture;
    copy->srcBuffer = Ref<g::Buffer>(As<g::Buffer>(source->buffer));
    copy->dstTexture = Ref<g::Texture>(As<g::Texture>(target->texture));
    copy->srcOffset = source->layout.offset;
    copy->bytesPerRow = static_cast<uint32_t>(RowBytes(source->layout));
    copy->rowsPerImage = static_cast<uint32_t>(ImageRows(source->layout));
    copy->dstMip = target->mipLevel;
    copy->dstOrigin = target->origin;
    copy->size = *size;
    if (copy->srcOffset + UploadBytes(*copy->dstTexture->info, source->layout, *size) > copy->srcBuffer->size) return;
    Append(encoder, std::move(copy));
}
void wgpuCommandEncoderCopyTextureToBuffer(WGPUCommandEncoder encoder, WGPUTexelCopyTextureInfo const* source,
                                           WGPUTexelCopyBufferInfo const* target, WGPUExtent3D const* size) {
    if (!encoder || !source || !source->texture || !target || !target->buffer || !size) return;
    auto copy = std::make_unique<Copy>();
    copy->kind = Copy::Kind::TextureToBuffer;
    copy->srcTexture = Ref<g::Texture>(As<g::Texture>(source->texture));
    copy->dstBuffer = Ref<g::Buffer>(As<g::Buffer>(target->buffer));
    copy->srcMip = source->mipLevel;
    copy->srcOrigin = source->origin;
    copy->dstOffset = target->layout.offset;
    copy->bytesPerRow = static_cast<uint32_t>(RowBytes(target->layout));
    copy->size = *size;
    Append(encoder, std::move(copy));
}
void wgpuCommandEncoderCopyTextureToTexture(WGPUCommandEncoder encoder, WGPUTexelCopyTextureInfo const* source,
                                            WGPUTexelCopyTextureInfo const* target, WGPUExtent3D const* size) {
    if (!encoder || !source || !source->texture || !target || !target->texture || !size) return;
    auto copy = std::make_unique<Copy>();
    copy->kind = Copy::Kind::TextureToTexture;
    copy->srcTexture = Ref<g::Texture>(As<g::Texture>(source->texture));
    copy->dstTexture = Ref<g::Texture>(As<g::Texture>(target->texture));
    copy->srcMip = source->mipLevel;
    copy->dstMip = target->mipLevel;
    copy->srcOrigin = source->origin;
    copy->dstOrigin = target->origin;
    copy->size = *size;
    Append(encoder, std::move(copy));
}
void wgpuCommandEncoderClearBuffer(WGPUCommandEncoder, WGPUBuffer, uint64_t, uint64_t) {}
void wgpuCommandEncoderWriteTimestamp(WGPUCommandEncoder, WGPUQuerySet, uint32_t) {}
void wgpuCommandEncoderResolveQuerySet(WGPUCommandEncoder, WGPUQuerySet, uint32_t, uint32_t, WGPUBuffer, uint64_t) {}

// ---- Render pass ----
WGPURenderPassEncoder wgpuCommandEncoderBeginRenderPass(WGPUCommandEncoder encoder,
                                                        WGPURenderPassDescriptor const* desc) {
    if (!encoder || !desc) return nullptr;
    auto* out = new g::RenderPassEncoder();
    out->encoder = Ref<g::CommandEncoder>(As<g::CommandEncoder>(encoder));
    auto& pass = *out->pass;
    pass.commands.reserve(256);
    for (size_t i = 0; i < desc->colorAttachmentCount; ++i) {
        const auto& source = desc->colorAttachments[i];
        pass.colors.push_back({Ref<g::TextureView>(As<g::TextureView>(source.view)), source.loadOp, source.storeOp,
                               source.clearValue});
    }
    if (const auto* depth = desc->depthStencilAttachment) {
        pass.depth = Ref<g::TextureView>(As<g::TextureView>(depth->view));
        pass.depthLoad = depth->depthLoadOp;
        pass.depthStore = depth->depthStoreOp;
        pass.depthClear = depth->depthClearValue;
        pass.stencilLoad = depth->stencilLoadOp;
        pass.stencilClear = depth->stencilClearValue;
    }
    return reinterpret_cast<WGPURenderPassEncoder>(out);
}
void wgpuRenderPassEncoderPushDebugGroup(WGPURenderPassEncoder, WGPUStringView) {}
void wgpuRenderPassEncoderPopDebugGroup(WGPURenderPassEncoder) {}
void wgpuRenderPassEncoderInsertDebugMarker(WGPURenderPassEncoder, WGPUStringView) {}
void wgpuRenderPassEncoderEnd(WGPURenderPassEncoder handle) {
    auto* pass = As<g::RenderPassEncoder>(handle);
    if (!pass || !pass->pass) return;
    pass->encoder->ops.push_back({std::move(pass->pass), nullptr});
}
void wgpuRenderPassEncoderSetPipeline(WGPURenderPassEncoder pass, WGPURenderPipeline pipeline) {
    auto* command = Record(pass, PassCommand::Kind::Pipeline);
    if (!command) return;
    command->object = Hold<g::RenderPipeline>(pipeline);
    if (pipeline) g::RequestProgram(As<g::RenderPipeline>(pipeline)->program);
}
void wgpuRenderPassEncoderSetBindGroup(WGPURenderPassEncoder pass, uint32_t index, WGPUBindGroup group, size_t count,
                                       uint32_t const* offsets) {
    auto* command = Record(pass, PassCommand::Kind::Group);
    if (!command) return;
    command->index = static_cast<uint8_t>(index);
    command->count = static_cast<uint16_t>(std::min<size_t>(count, 4));
    std::copy_n(offsets, command->count, command->u);
    command->object = Hold<g::BindGroup>(group);
}
void wgpuRenderPassEncoderSetVertexBuffer(WGPURenderPassEncoder pass, uint32_t slot, WGPUBuffer buffer,
                                          uint64_t offset, uint64_t) {
    auto* command = Record(pass, PassCommand::Kind::VertexBuffer);
    if (!command) return;
    command->index = static_cast<uint8_t>(slot);
    command->q[0] = offset;
    command->object = Hold<g::Buffer>(buffer);
}
void wgpuRenderPassEncoderSetIndexBuffer(WGPURenderPassEncoder pass, WGPUBuffer buffer, WGPUIndexFormat format,
                                         uint64_t offset, uint64_t) {
    auto* command = Record(pass, PassCommand::Kind::IndexBuffer);
    if (!command) return;
    command->index = format == WGPUIndexFormat_Uint32 ? 1 : 0;
    command->q[0] = offset;
    command->object = Hold<g::Buffer>(buffer);
}
void wgpuRenderPassEncoderSetViewport(WGPURenderPassEncoder pass, float x, float y, float width, float height,
                                      float minDepth, float maxDepth) {
    if (auto* command = Record(pass, PassCommand::Kind::Viewport)) {
        const float values[6]{x, y, width, height, minDepth, maxDepth};
        std::copy_n(values, 6, command->f);
    }
}
void wgpuRenderPassEncoderSetScissorRect(WGPURenderPassEncoder pass, uint32_t x, uint32_t y, uint32_t width,
                                         uint32_t height) {
    if (auto* command = Record(pass, PassCommand::Kind::Scissor)) {
        const uint32_t values[4]{x, y, width, height};
        std::copy_n(values, 4, command->u);
    }
}
void wgpuRenderPassEncoderSetBlendConstant(WGPURenderPassEncoder pass, WGPUColor const* color) {
    if (!color) return;
    if (auto* command = Record(pass, PassCommand::Kind::BlendConstant)) {
        const float values[4]{static_cast<float>(color->r), static_cast<float>(color->g),
                              static_cast<float>(color->b), static_cast<float>(color->a)};
        std::copy_n(values, 4, command->f);
    }
}
void wgpuRenderPassEncoderSetStencilReference(WGPURenderPassEncoder pass, uint32_t reference) {
    if (auto* command = Record(pass, PassCommand::Kind::StencilReference)) command->u[0] = reference;
}
void wgpuRenderPassEncoderSetImmediates(WGPURenderPassEncoder pass, uint32_t offset, void const* data, size_t size) {
    auto* command = Record(pass, PassCommand::Kind::Immediates);
    if (!command) return;
    auto& words = Pass(pass)->immediates;
    command->u[0] = offset / 4;
    command->u[1] = static_cast<uint32_t>(words.size());
    command->count = static_cast<uint16_t>(size / 4);
    words.resize(words.size() + size / 4);
    std::memcpy(words.data() + command->u[1], data, size / 4 * 4);
}
void wgpuRenderPassEncoderDraw(WGPURenderPassEncoder pass, uint32_t vertices, uint32_t instances, uint32_t first,
                               uint32_t) {
    if (auto* command = Record(pass, PassCommand::Kind::Draw)) {
        command->u[0] = vertices;
        command->u[1] = instances;
        command->u[2] = first;
    }
}
void wgpuRenderPassEncoderDrawIndexed(WGPURenderPassEncoder pass, uint32_t indices, uint32_t instances,
                                      uint32_t first, int32_t, uint32_t) {
    if (auto* command = Record(pass, PassCommand::Kind::DrawIndexed)) {
        command->u[0] = indices;
        command->u[1] = instances;
        command->u[2] = first;
    }
}

// ---- Compute pass: see wgpuDeviceCreateComputePipeline ----
WGPUComputePassEncoder wgpuCommandEncoderBeginComputePass(WGPUCommandEncoder encoder,
                                                          WGPUComputePassDescriptor const*) {
    return encoder ? reinterpret_cast<WGPUComputePassEncoder>(new g::ComputePassEncoder()) : nullptr;
}
void wgpuComputePassEncoderPushDebugGroup(WGPUComputePassEncoder, WGPUStringView) {}
void wgpuComputePassEncoderPopDebugGroup(WGPUComputePassEncoder) {}
void wgpuComputePassEncoderInsertDebugMarker(WGPUComputePassEncoder, WGPUStringView) {}
void wgpuComputePassEncoderEnd(WGPUComputePassEncoder) {}
void wgpuComputePassEncoderSetPipeline(WGPUComputePassEncoder, WGPUComputePipeline) {}
void wgpuComputePassEncoderSetBindGroup(WGPUComputePassEncoder, uint32_t, WGPUBindGroup, size_t, uint32_t const*) {}
void wgpuComputePassEncoderSetImmediates(WGPUComputePassEncoder, uint32_t, void const*, size_t) {}
void wgpuComputePassEncoderDispatchWorkgroups(WGPUComputePassEncoder, uint32_t, uint32_t, uint32_t) {}

} // extern "C"
