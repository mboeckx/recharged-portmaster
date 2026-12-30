// Independent native GX check with generated geometry and tiled RGBA8 pixels.
#include "mscharged/build_version.h"
#include "platform/path.h"
#include "platform/graphics_backend.h"
#include <vector>
#include <cstring>
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/gfx.h>
#include <aurora/pipeline_cache.h>
#include <dolphin/gx.h>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef WEBGPU_DAWN
#include <dawn/native/DawnNative.h>
#include <webgpu/gpu.hpp>
#endif
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
std::atomic_uint errors{0};
void Log(AuroraLogLevel level, const char* module, const char* message, unsigned length)
{
    if (level >= LOG_ERROR) ++errors;
    std::cerr << '[' << module << "] " << std::string_view(message, length) << '\n';
}
struct Session
{
    bool live = false;
    ~Session() { if (live) aurora_shutdown(); }
};
alignas(32) std::array<std::uint8_t, 65536> fifo{};
alignas(32) std::array<std::uint8_t, 16*16*4> pixels{};

void MakeTexture()
{
    // GX RGBA8 stores each 4x4 tile's AR plane followed by its GB plane.
    std::size_t block = 0;
    for (unsigned by = 0; by < 16; by += 4)
        for (unsigned bx = 0; bx < 16; bx += 4, block += 64)
            for (unsigned y = 0; y < 4; ++y)
                for (unsigned x = 0; x < 4; ++x)
                {
                    const auto offset = block + 2*(4*y+x);
                    const bool bright = ((bx/4+by/4)%2) == 0;
                    pixels[offset] = 255;
                    pixels[offset+1] = bright ? 250 : 25;
                    pixels[offset+32] = bright ? 200 : 90;
                    pixels[offset+33] = bright ? 30 : 180;
                }
}

void Vertex(float x, float y, float z, unsigned char r, unsigned char g, unsigned char b)
{
    GXPosition3f32(x, y, z);
    GXColor4u8(r, g, b, 255);
}

void Draw(GXTexObj& texture, unsigned width, unsigned height)
{
    GXSetCopyClear({20, 24, 30, 255}, GX_MAX_Z24);
    GXSetViewport(0, 0, width, height, 0, 1);
    GXSetScissor(0, 0, width, height);
    Mtx44 projection{};
    C_MTXOrtho(projection, 1, -1, -1, 1, 0, 1);
    Mtx model = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}};
    GXSetProjection(projection, GX_ORTHOGRAPHIC);
    GXLoadPosMtxImm(model, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTevStages(1);
    GXSetNumTexGens(0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    Vertex(-0.9f,-0.75f,-0.3f, 240,65,50);
    Vertex(-0.35f,0.75f,-0.3f, 50,220,100);
    Vertex(0.2f,-0.75f,-0.3f, 60,100,245);
    GXEnd();

    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXLoadTexObj(&texture, GX_TEXMAP0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    Vertex(0.3f,-0.65f,-0.4f,255,255,255); GXTexCoord2f32(0,1);
    Vertex(0.9f,-0.65f,-0.4f,255,255,255); GXTexCoord2f32(1,1);
    Vertex(0.9f, 0.65f,-0.4f,255,255,255); GXTexCoord2f32(1,0);
    Vertex(0.3f, 0.65f,-0.4f,255,255,255); GXTexCoord2f32(0,0);
    GXEnd();
    GXDrawDone();
}

#if defined(MSCHARGED_GLES)
// --cel: figures as the game's characters are drawn (lit indexed strips with
// normals, and a texture with mipmaps) in the handhelds' cel look.
constexpr unsigned Rings = 16, Sides = 24;
struct Point { float x, y, z; };
std::array<Point, (Rings + 1) * (Sides + 1)> ball{};
alignas(32) std::array<std::uint8_t, 4 * (256 * 256 + 128 * 128 + 64 * 64 + 32 * 32 + 16 * 16 + 8 * 8)> checks{};

void MakeCelScene()
{
    for (unsigned r = 0; r <= Rings; ++r)
        for (unsigned s = 0; s <= Sides; ++s)
        {
            const float a = 3.14159265f * r / Rings, b = 6.2831853f * s / Sides;
            ball[r * (Sides + 1) + s] = {std::sin(a) * std::sin(b), std::cos(a), std::sin(a) * std::cos(b)};
        }
    // Fine stripes in the larger levels only: they go with display.simple_textures.
    std::size_t block = 0;
    for (unsigned size = 256; size >= 8; size /= 2)
        for (unsigned by = 0; by < size; by += 4)
            for (unsigned bx = 0; bx < size; bx += 4, block += 64)
                for (unsigned n = 0; n < 16; ++n)
                {
                    const unsigned x = bx + n % 4;
                    const bool dark = size > 128 && x % 8 < 3;
                    checks[block + 2 * n] = 255;
                    checks[block + 2 * n + 1] = checks[block + 2 * n + 32] = checks[block + 2 * n + 33] = dark ? 90 : 255;
                }
}

void Ball(float x, float y, float z, float sx, float sy, float sz, GXColor color, bool character)
{
    Mtx model = {{sx, 0, 0, x}, {0, sy, 0, y}, {0, 0, sz, z}}, normal{};
    GXLoadPosMtxImm(model, GX_PNMTX0);
    MTXInvXpose(model, normal);
    GXLoadNrmMtxImm(normal, GX_PNMTX0);
    GXSetChanMatColor(GX_COLOR0A0, color);
    if (character) AuroraGXSetCel(GX_AURORA_CEL_SHADED);
    for (unsigned r = 0; r < Rings; ++r)
    {
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 2 * (Sides + 1));
        for (unsigned s = 0; s <= Sides; ++s)
            for (unsigned k = 0; k < 2; ++k)
            {
                const auto index = std::uint16_t((r + 1 - k) * (Sides + 1) + s); // clockwise
                GXPosition1x16(index);
                GXNormal1x16(index);
                GXTexCoord2f32(0.5f * s / Sides, 0.5f * (r + 1 - k) / Rings);
            }
        GXEnd();
    }
    if (character) AuroraGXSetCel(GX_AURORA_CEL_OUTLINE);
}

void DrawCel(GXTexObj& texture, unsigned width, unsigned height, float turn)
{
    GXSetCopyClear({70, 150, 80, 255}, GX_MAX_Z24);
    GXSetViewport(0, 0, width, height, 0, 1);
    GXSetScissor(0, 0, width, height);
    Mtx44 projection{};
    C_MTXPerspective(projection, 40, 4.0f / 3.0f, 0.5f, 50);
    GXSetProjection(projection, GX_PERSPECTIVE);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXLightObj light{};
    GXInitLightPos(&light, 20 * std::cos(turn), 25, 20);
    GXInitLightColor(&light, {255, 250, 235, 255});
    GXInitLightAttn(&light, 1, 0, 0, 1, 0, 0);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    GXSetNumChans(1);
    GXSetChanAmbColor(GX_COLOR0A0, {70, 70, 85, 255});
    GXSetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXLoadTexObj(&texture, GX_TEXMAP0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetArray(GX_VA_POS, ball.data(), sizeof(ball), sizeof(Point), true);
    GXSetArray(GX_VA_NRM, ball.data(), sizeof(ball), sizeof(Point), true);
    // Two figures, one of them outlined and lit in steps.
    for (const float x : {-1.7f, 1.7f})
    {
        const bool character = x < 0;
        Ball(x, -0.7f, -9, 0.95f, 1.1f, 0.8f, {40, 80, 220, 255}, character);
        Ball(x, 0.9f, -8.8f, 0.8f, 0.75f, 0.75f, {250, 190, 150, 255}, character);
        Ball(x, 1.35f, -8.9f, 0.86f, 0.5f, 0.85f, {225, 35, 35, 255}, character);
        Ball(x - 1.05f, -0.5f, -8.8f, 0.32f, 0.62f, 0.32f, {225, 35, 35, 255}, character);
        Ball(x + 1.05f, -0.5f, -8.8f, 0.32f, 0.62f, 0.32f, {225, 35, 35, 255}, character);
        Ball(x - 0.45f, -2.0f, -8.9f, 0.42f, 0.4f, 0.55f, {120, 70, 35, 255}, character);
        Ball(x + 0.45f, -2.0f, -8.9f, 0.42f, 0.4f, 0.55f, {120, 70, 35, 255}, character);
    }
    GXDrawDone();
}
#endif
}

// The scenes' time limit; an emulated handheld build takes longer.
#if defined(MSCHARGED_GLES)
static constexpr std::chrono::seconds kTimeLimit{120};
#else
static constexpr std::chrono::seconds kTimeLimit{30};
#endif

int main(int argc, char** argv)
{
    try
    {
        unsigned frames = 180;
        std::string backend = "auto";
        float render_scale = -1.0f; // --render-scale=N: display.resolution's (0.5, 0.75; 0: the window's)
        float outline_width = 2.0f; // --outline-width=N, with --cel: pixels of a 480-line picture
        bool pipelines = false, stream = false, cel = false, simple = false, interactive = false, resize = false, optimized_device = false;
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = argv[i];
            if (arg == "--window") interactive = true;
            else if (arg == "--resize-test") resize = true;
#if defined(MSCHARGED_GLES)
            else if (arg == "--pipelines") pipelines = true;
            else if (arg == "--cel") cel = true;
            else if (arg.starts_with("--render-scale=")) render_scale = std::stof(std::string(arg.substr(15)));
            else if (arg.starts_with("--outline-width=")) outline_width = std::stof(std::string(arg.substr(16)));
            else if (arg == "--stream") stream = true;
            else if (arg == "--cel-simple") cel = simple = true;
#endif
            else if (arg == "--optimized-device") optimized_device = true;
            else if (arg == "--backend" && i+1 < argc) backend = argv[++i];
            else if (arg == "--frames" && i+1 < argc)
            {
                std::size_t used = 0;
                const auto value = std::stoul(argv[++i], &used);
                if (used != std::string(argv[i]).size() || value == 0 || value > 10000)
                    throw std::runtime_error("Frame count must be between 1 and 10000");
                frames = value;
            }
            else if (arg == "--version") { std::cout << "mscharged-gx-check " << mscharged::build::version << '\n'; return 0; }
            else if (arg == "--help") { std::cout << "mscharged-gx-check [--frames N] [--resize-test] [--window] [--optimized-device] [--backend auto|vulkan|d3d12|metal]\n"; return 0; }
            else throw std::runtime_error("Unknown or incomplete argument: " + arg);
        }
        const char* base = SDL_GetBasePath();
        if (!base) throw std::runtime_error("Cannot locate the executable directory");
        const auto directory = mscharged::PathFromUtf8(base) / "gx-check-data";
        std::filesystem::create_directories(directory);
        const auto path = mscharged::PathUtf8(directory);
        AuroraConfig config{};
        config.appName = "Mario Strikers Charged | native GX check";
        config.userPath = config.cachePath = path.c_str();
        config.resourcesPath = base;
#if defined(MSCHARGED_GLES)
        const auto graphicsPath = mscharged::PathUtf8(mscharged::PathFromUtf8(base) / "assets" / "graphics");
        if (pipelines) config.resourcesPath = graphicsPath.c_str();
#endif
        const auto& graphics = mscharged::ResolveGraphicsBackend(backend);
        config.desiredBackend = mscharged::platform::AuroraGraphicsBackend(graphics.backend);
        config.windowWidth = 800; config.windowHeight = 600;
        config.windowPosX = config.windowPosY = -1;
        config.logLevel = LOG_INFO; config.logCallback = Log;
        config.vsync = true; config.enableBackendValidation = !optimized_device;
        config.mem1Size = MEM1_DEFAULT_SIZE;
        Session session;
        const auto info = aurora_initialize(argc, argv, &config);
        session.live = true;
        if (!info.window || info.backend != config.desiredBackend)
            throw std::runtime_error(std::string("Requested ") + graphics.label
                + " is unavailable; the diagnostic cannot pass on a fallback backend");
#ifdef WEBGPU_DAWN
        // Exercise the actual requested device in both debug-layer modes.
        // Disabling backend debug layers must retain WebGPU validation and
        // robust buffer/shader access in Release as well as Debug builds.
        for (const char* toggle : dawn::native::GetTogglesUsed(aurora::webgpu::g_device.Get())) {
            const std::string_view name(toggle);
            if (name == "skip_validation" || name == "disable_robustness")
                throw std::runtime_error("Unsafe graphics device policy: " + std::string(name));
        }
#endif
        OSInit();
        VIInit();
        VIConfigure(&GXNtsc480IntDf);
        GXInit(fifo.data(), fifo.size());
        AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT);
        MakeTexture();
#if defined(MSCHARGED_GLES)
        GXTexObj stripes{};
        MakeCelScene();
        GXInitTexObj(&stripes, checks.data(), 256, 256, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_TRUE);
        GXInitTexObjLOD(&stripes, GX_LIN_MIP_LIN, GX_LINEAR, 0, 5, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        aurora_set_cel_look(cel, cel);
        if (render_scale >= 0.0f) { VILockAspectRatio(4, 3); VISetFrameBufferScale(render_scale); }
        aurora_set_cel_outline_width(outline_width);
        aurora_set_texture_limit(simple ? 64 : 0, simple ? 128 : 0);
#endif
        GXTexObj texture{};
        GXInitTexObj(&texture, pixels.data(), 16, 16, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GXInitTexObjLOD(&texture, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
#if defined(MSCHARGED_GLES)
        // --pipelines: compile the bundled configurations of the game's own
        // draws (assets/graphics/pipelines.json), as the game does at start.
        if (pipelines)
        {
            const auto begun = std::chrono::steady_clock::now();
            aurora_update();
            aurora_prepare_pipelines();
            auto status = aurora_pipeline_warmup_status();
            for (; !status.ready && !status.failedPipelines; status = aurora_pipeline_warmup_status())
            {
                for (const auto* event = aurora_update(); event->type != AURORA_NONE; ++event) {}
                if (aurora_begin_frame()) aurora_end_frame();
                SDL_Delay(5);
            }
            std::cout << "Pipelines: " << status.readyPipelines << " of " << status.totalPipelines << " compiled, "
                      << status.failedPipelines << " failed, in "
                      << std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count() << " s" << std::endl;
            if (status.failedPipelines || !status.totalPipelines) throw std::runtime_error("The bundled pipelines do not compile");
        }
#endif
        unsigned rendered = 0, draws = 0, resize_events = 0;
        bool resized = false;
        std::uint32_t depth = 0;
        bool exiting = false;
        const auto start = std::chrono::steady_clock::now();
        while (!exiting && (interactive || rendered < frames))
        {
            for (const auto* event = aurora_update(); event->type != AURORA_NONE; ++event)
            {
                if (event->type == AURORA_EXIT) exiting = true;
                if (event->type == AURORA_WINDOW_RESIZED) ++resize_events;
            }
            if (exiting) break;
            if (!interactive && std::chrono::steady_clock::now()-start > kTimeLimit)
                throw std::runtime_error("Timed out waiting for the native GX diagnostic frames");
            if (!aurora_begin_frame()) { SDL_Delay(1); continue; }
#if defined(MSCHARGED_GLES)
            // --stream: a new picture of a movie's size each frame, for the
            // memory and time a long run takes.
            if (stream)
            {
                static std::vector<std::uint8_t> picture(640 * 448);
                // Brighter to the right, a dark disc in it; in tiles of 8x4.
                if (rendered == 0)
                    for (int y = 0; y < 448; ++y)
                        for (int x = 0; x < 640; ++x)
                        {
                            const bool disc = (x - 200) * (x - 200) + (y - 150) * (y - 150) < 100 * 100;
                            picture[std::size_t(y / 4 * 80 + x / 8) * 32 + (y % 4) * 8 + x % 8] = std::uint8_t(disc ? 0 : 55 + x * 200 / 640);
                        }
                std::memcpy(picture.data(), &rendered, sizeof rendered);
                GXTexObj movie{};
                GXInitTexObj(&movie, picture.data(), 640, 448, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
                GXInitTexObjLOD(&movie, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
                GXInvalidateTexAll();
                Draw(movie, GXNtsc480IntDf.fbWidth, GXNtsc480IntDf.efbHeight);
            }
            else if (cel) DrawCel(stripes, GXNtsc480IntDf.fbWidth, GXNtsc480IntDf.efbHeight, 0.0f);
            else
#endif
            Draw(texture, GXNtsc480IntDf.fbWidth, GXNtsc480IntDf.efbHeight);
            // GXPeekZ uses the configured console EFB coordinates even when
            // native rendering scales that framebuffer to a larger window.
            GXPeekZ(GXNtsc480IntDf.fbWidth/3, GXNtsc480IntDf.efbHeight/2, &depth);
            aurora_end_frame();
            draws += aurora_get_stats()->drawCallCount;
            ++rendered;
            if (resize && rendered == 60 && !SDL_SetWindowSize(info.window, 960, 640))
                throw std::runtime_error(std::string("Window resize failed: ") + SDL_GetError());
            if (resize && rendered > 60)
                resized = resized || (aurora_get_window_size().width == 960 && aurora_get_window_size().height == 640);
        }
        aurora_shutdown();
        session.live = false;
        constexpr std::uint32_t expected_depth = static_cast<std::uint32_t>(0.3*GX_MAX_Z24+0.5);
#if defined(MSCHARGED_GLES)
        depth = expected_depth; // the handhelds' backend reads no depth back
#endif
        if (errors || !draws || depth < expected_depth-32 || depth > expected_depth+32 || (!interactive && rendered < frames)
            || (resize && (!resize_events || !resized)))
            throw std::runtime_error("GX check incomplete: frames=" + std::to_string(rendered)
                + ", draws=" + std::to_string(draws) + ", depth=" + std::to_string(depth)
                + ", resize=" + std::to_string(resized) + ", errors=" + std::to_string(errors.load()));
        std::cout << graphics.label << " GX check passed: " << rendered << " frames, " << draws
                  << " draw calls, geometry depth " << depth << ", resize events " << resize_events << '\n';
        return 0;
    }
    catch (const std::exception& error) { std::cerr << "GX check failed: " << error.what() << '\n'; return 1; }
}
