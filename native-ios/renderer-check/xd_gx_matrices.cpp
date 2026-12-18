#include "guest_bridge.h"
#include "xd_fifo_sdk.h"
#include <dolphin/gx.h>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "guest_access.h"
}

namespace {
unsigned char *matrixBytes(const void *pointer, unsigned words) {
    auto *bytes = static_cast<unsigned char *>(
        orre_guest_checked(orre_renderer_memory_window(), pointer, words * sizeof(float), nullptr));
    if (bytes) return bytes;
    orre_xd_report_renderer_fatal("GX行列の入出力がゲストメモリーの範囲外です。",
                                 __builtin_extract_return_addr(__builtin_return_address(0)));
    std::abort();
}

void readFloats(const void *source, unsigned words, void *destination) {
    const auto *bytes = matrixBytes(source, words);
    auto *native = static_cast<unsigned char *>(destination);
    for (unsigned i = 0; i < words; ++i) {
        const uint32_t bits = orre_read_be32(bytes + 4 * i);
        std::memcpy(native + 4 * i, &bits, sizeof bits);
    }
}

void writeFloats(unsigned char *destination, const float *source, unsigned words) {
    for (unsigned i = 0; i < words; ++i) {
        uint32_t bits;
        std::memcpy(&bits, source + i, sizeof bits);
        orre_write_be32(destination + 4 * i, bits);
    }
}
}

// 原作呼出しだけを接続する。ホストからGXへ渡すfloat配列はホスト形式のまま扱う。
extern "C" void orre_xd_GXLoadPosMtxImm(const void *source, u32 index) {
    float native[3][4];
    readFloats(source, 12, native);
    GXLoadPosMtxImm(native, index);
}

extern "C" void orre_xd_GXLoadNrmMtxImm(const void *source, u32 index) {
    float native[3][4];
    readFloats(source, 12, native);
    GXLoadNrmMtxImm(native, index);
}

extern "C" void orre_xd_GXLoadTexMtxImm(const void *source, u32 index, u32 type) {
    float native[3][4];
    readFloats(source, type == GX_MTX2x4 ? 8 : 12, native);
    GXLoadTexMtxImm(native, index, GXTexMtxType(type));
}

#if defined(ORRE_GC6E01_MATRIX_INPUTS)
extern "C" void orre_gc6e01_read_indirect_matrix(u32 index, const void *source, u8 exponent) {
    float native[2][3];
    readFloats(source, 6, native);
    GXSetIndTexMtx(GXIndTexMtxID(index), native, static_cast<s8>(exponent));
}
#endif

extern "C" void orre_xd_GXSetProjection(const void *source, u32 type) {
    float native[4][4];
    readFloats(source, 16, native);
    GXSetProjection(native, GXProjectionType(type));
}

extern "C" void orre_xd_GXGetProjectionv(void *destination) {
    float native[7];
    GXGetProjectionv(native);
    writeFloats(matrixBytes(destination, 7), native, 7);
}

extern "C" void orre_xd_GXGetViewportv(void *destination) {
    float native[6];
    GXGetViewportv(native);
    writeFloats(matrixBytes(destination, 6), native, 6);
}

extern "C" void orre_xd_GXProject(float x, float y, float z, const void *transform, const void *projection,
                                   const void *viewport, void *screenX, void *screenY, void *screenZ) {
    float nativeTransform[3][4], nativeProjection[7], nativeViewport[6];
    readFloats(transform, 12, nativeTransform);
    readFloats(projection, 7, nativeProjection);
    readFloats(viewport, 6, nativeViewport);
    auto *outX = screenX ? matrixBytes(screenX, 1) : nullptr;
    auto *outY = screenY ? matrixBytes(screenY, 1) : nullptr;
    auto *outZ = screenZ ? matrixBytes(screenZ, 1) : nullptr;
    float sx, sy, sz;
    GXProject(x, y, z, nativeTransform, nativeProjection, nativeViewport, &sx, &sy, &sz);
    if (outX) writeFloats(outX, &sx, 1);
    if (outY) writeFloats(outY, &sy, 1);
    if (outZ) writeFloats(outZ, &sz, 1);
}
