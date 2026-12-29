// SPDX-License-Identifier: CC0-1.0
// The Switch's NEON movie decoder for the handhelds. There the linker puts it
// in the generic one's place; here the game is a shared library, which finds the
// generic decoder in the program by name, so that one asks for this (Aurora
// patch in patches/aurora-gles) and goes on by itself where it has no answer.
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace {
constexpr int32_t kUseGeneric = -1;
}

namespace mscharged {
std::atomic<bool> g_switchFrameLogging{false};
}

extern "C" int32_t __real_THPVideoDecode(const void*, void*, void*, void*, void*) { return kUseGeneric; }
extern "C" int32_t __real_AuroraTHPVideoDecodeBounded(const void*, size_t, void*, size_t, void*, size_t, void*, size_t,
                                                      uint32_t, uint32_t) {
    return kUseGeneric;
}

#include "platform/switch/thp_fast_decode.cpp"

extern "C" int32_t MschargedDecodeThpVideo(const void* file, size_t fileSize, void* tileY, size_t sizeY, void* tileU,
                                           size_t sizeU, void* tileV, size_t sizeV, uint32_t width, uint32_t height) {
    bool generic = false;
    const int32_t result =
        FastDecodeVideo(file, fileSize, tileY, sizeY, tileU, sizeU, tileV, sizeV, width, height, generic);
    return generic ? kUseGeneric : result;
}
