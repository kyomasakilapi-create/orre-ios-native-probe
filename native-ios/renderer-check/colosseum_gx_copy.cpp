#include "renderer_namespace.h"
#include <dolphin/gx.h>
#include <cstdlib>
#include "sms_gx/gx_pc.h"

extern "C" {
#include "runtime_core.h"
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

extern "C" void orre_gc6e01_GXCopyDisp(const void *destination, u8 clear) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    // 描画部の表示コピーは宛先をGPUテクスチャのキーに使う。32バイト単位のBPアドレスも同じXFBを指すことを確かめる。
    void *xfb = runtime && orre_guest_logical(runtime->window, destination, &address) &&
                address > ORRE_MEM1_BASE && !(address & 31) ? orre_guest_main(runtime->window, address, 32) : nullptr;
    if (!xfb || GXPC_PhysToPtr(address - ORRE_MEM1_BASE) != xfb || clear > 1) {
        orre_xd_startup_diagnostic("GXCopyDisp: 表示先の整列、ゲストメモリーまたは描画窓が一致しません。");
        std::abort();
    }
    GXCopyDisp(xfb, clear);
}
