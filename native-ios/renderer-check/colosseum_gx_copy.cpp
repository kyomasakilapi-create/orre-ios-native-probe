#include "renderer_namespace.h"
#include "guest_bridge.h"
#include <dolphin/gx.h>
#include <cstdlib>
#include <cstring>
#include "sms_gx/gx_pc.h"

extern "C" {
#include "runtime_core.h"
void orre_sms_GXMapDepthTextureGC6E01(const u8 *image);
void orre_xd_GXInitTexObj(GXTexObj *object, void *image, u16 width, u16 height,
                         GXTexFmt format, GXTexWrapMode s, GXTexWrapMode t, u8 mipmap);
}

namespace {
constexpr uint32_t depthImageAddress = UINT32_C(0x10004ca8);
constexpr size_t depthImageSize = 128;
static_assert(sizeof(GXTexObj) == 32, "GXTexObj ABI");

[[noreturn]] void badDepthTexture() {
    orre_xd_startup_diagnostic("HSDの深度テクスチャーの形式またはゲスト領域が一致しません。");
    std::abort();
}
}

extern "C" void orre_gc6e01_GXInitDepthTexture(GXTexObj *object, void *image, u16 width, u16 height,
                                            GXTexFmt format, GXTexWrapMode s, GXTexWrapMode t, u8 mipmap) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || orre_renderer_memory_window() != runtime->window || width != 4 || height != 4 ||
        format != GX_TF_Z8 || s != GX_REPEAT || t != GX_REPEAT || mipmap) {
        badDepthTexture();
    }
    uint32_t imageAddress = 0;
    auto *bytes = static_cast<u8 *>(orre_guest_checked(runtime->window, image, depthImageSize, &imageAddress));
    auto *texture = static_cast<GXTexObj *>(orre_guest_checked(runtime->window, object, sizeof *object, nullptr));
    if (!texture || reinterpret_cast<uintptr_t>(texture) % alignof(GXTexObj) || !bytes || imageAddress != depthImageAddress)
        badDepthTexture();
    // この記述子はHSD_EraseRectのスタック上で、直後のGXLoadTexObjだけが読む。
    orre_sms_GXMapDepthTextureGC6E01(bytes);
    GXInitTexObj(texture, bytes, width, height, format, s, t, mipmap);
}

extern "C" void orre_gc6e01_GXLoadDepthTexture(GXTexObj *object, GXTexMapID map) {
    OrreRuntime *runtime = orre_runtime_current();
    auto *texture = runtime
        ? static_cast<GXTexObj *>(orre_guest_checked(runtime->window, object, sizeof *object, nullptr)) : nullptr;
    if (!texture || reinterpret_cast<uintptr_t>(texture) % alignof(GXTexObj) || map != GX_TEXMAP0 ||
        orre_renderer_memory_window() != runtime->window) badDepthTexture();
    GXLoadTexObj(texture, map);
}

extern "C" void orre_gc6e01_GXInitThpTexture(GXTexObj *object, void *image, u16 width, u16 height,
                                          GXTexFmt format, GXTexWrapMode s, GXTexWrapMode t, u8 mipmap) {
    // THPPlayerSetBufferはGSmemから確保した領域にY・U・VのI8画像を配置する。
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address = 0;
    if (!runtime || orre_renderer_memory_window() != runtime->window ||
        !width || width > 1024 || !height || height > 1024 || format != GX_TF_I8 ||
        s != GX_CLAMP || t != GX_CLAMP || mipmap ||
        !orre_guest_logical(runtime->window, image, &address) || address <= ORRE_MEM1_BASE || (address & 31)) {
        orre_xd_startup_diagnostic("THPの画像形式または画像メモリーが一致しません。");
        std::abort();
    }
    const u32 size = GXGetTexBufferSize(width, height, format, GX_FALSE, 0);
    void *plane = orre_guest_main(runtime->window, address, size);
    if (!plane || GXPC_PhysToPtr(address - ORRE_MEM1_BASE) != plane) {
        orre_xd_startup_diagnostic("THPの画像がMEM1の範囲を超えています。");
        std::abort();
    }
    orre_xd_GXInitTexObj(object, plane, width, height, format, s, t, mipmap);
}

extern "C" void orre_gc6e01_GXSetCopyClear(u32 rgba, u32 depth) {
    // 原作はGXColorの4バイトをビッグエンディアンの整数として渡す。
    const GXColor color{u8(rgba >> 24), u8(rgba >> 16), u8(rgba >> 8), u8(rgba)};
    GXSetCopyClear(color, depth);
}

extern "C" void orre_gc6e01_GXSetCopyFilter(u8 antialias, const void *, u8 vertical, const u8 *taps) {
    // 固定版のHSD映像モードはすべてAAなし。垂直フィルターの7係数はゲスト側の値を使う。
    OrreRuntime *runtime = orre_runtime_current();
    auto *filter = vertical && runtime
        ? static_cast<const u8 *>(orre_guest_checked(runtime->window, taps, 7, nullptr)) : nullptr;
    if (antialias || vertical > 1 || (vertical && !filter)) {
        orre_xd_startup_diagnostic("GXSetCopyFilter: AA設定またはゲストの垂直フィルターが不正です。");
        std::abort();
    }
    GXSetCopyFilter(GX_FALSE, nullptr, vertical, filter);
}

namespace {
void *copyDestination(const void *destination, u8 clear) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    // 描画部の表示コピーは宛先をGPUテクスチャのキーに使う。32バイト単位のBPアドレスも同じXFBを指すことを確かめる。
    void *xfb = runtime && orre_guest_logical(runtime->window, destination, &address) &&
                address > ORRE_MEM1_BASE && !(address & 31) ? orre_guest_main(runtime->window, address, 32) : nullptr;
    if (!xfb || GXPC_PhysToPtr(address - ORRE_MEM1_BASE) != xfb || clear > 1) {
        orre_xd_startup_diagnostic("GX EFBコピー: 宛先の整列、ゲストメモリーまたは描画窓が一致しません。");
        std::abort();
    }
    return xfb;
}
}

extern "C" void orre_gc6e01_GXCopyDisp(const void *destination, u8 clear) {
    GXCopyDisp(copyDestination(destination, clear), clear);
}

extern "C" void orre_gc6e01_GXCopyTex(const void *destination, u8 clear) {
    GXCopyTex(copyDestination(destination, clear), clear);
}

namespace {
unsigned char *fogBuffer(const void *pointer, size_t length) {
    OrreRuntime *runtime = orre_runtime_current();
    auto *bytes = runtime
        ? static_cast<unsigned char *>(orre_guest_checked(runtime->window, pointer, length, nullptr)) : nullptr;
    if (!bytes) {
        orre_xd_startup_call_failure("GC6E01 GX fog: 霧の行列または係数がゲスト領域外です。");
        std::abort();
    }
    return bytes;
}
}

extern "C" void orre_gc6e01_GXInitFogAdjTable(GXFogAdjTable *table, u16 width, const void *projection) {
    f32 matrix[4][4];
    const unsigned char *source = fogBuffer(projection, sizeof matrix);
    for (auto &row : matrix) {
        for (f32 &entry : row) {
            const u32 bits = orre_read_be32(source);
            std::memcpy(&entry, &bits, sizeof entry);
            source += sizeof entry;
        }
    }
    GXFogAdjTable native{};
    unsigned char *output = fogBuffer(table, sizeof native.r);
    GXInitFogAdjTable(&native, width, matrix);
    for (u16 entry : native.r) {
        *output++ = u8(entry >> 8);
        *output++ = u8(entry);
    }
}

extern "C" void orre_gc6e01_GXSetFogRangeAdj(u8 enable, u16 center, const GXFogAdjTable *table) {
    if (!enable) {
        GXSetFogRangeAdj(GX_FALSE, center, nullptr);
        return;
    }
    GXFogAdjTable native{};
    const unsigned char *input = fogBuffer(table, sizeof native.r);
    for (u16 &entry : native.r) {
        entry = (u16(input[0]) << 8) | u16(input[1]);
        input += 2;
    }
    GXSetFogRangeAdj(enable, center, &native);
}

extern "C" void colo_edge_anchor(int enabled) {
    GXPC_SetEdgeAnchor2D(enabled != 0);
}
