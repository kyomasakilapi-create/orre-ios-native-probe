#include "renderer_namespace.h"
#include "guest_bridge.h"
extern "C" {
#include "guest_access.h"
}
#include "xd_render_diagnostics.h"
#include "sms_gx/gx_pc.h"
#include <dolphin/gx.h>
#include <cstdio>
#include <cstdlib>

extern "C" {
void orre_xd_GXInitTexObj(GXTexObj *, void *, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, u8);
void orre_xd_GXInitTexObjCI(GXTexObj *, void *, u16, u16, GXCITexFmt, GXTexWrapMode, GXTexWrapMode, u8, u32);
void orre_xd_GXInitTexObjLOD(GXTexObj *, GXTexFilter, GXTexFilter, f32, f32, f32, GXBool, GXBool, GXAnisotropy);
void orre_xd_GXInitTexObjWrapMode(GXTexObj *, GXTexWrapMode, GXTexWrapMode);
void orre_xd_GXInitTexObjTlut(GXTexObj *, u32);
void orre_xd_GXInitTlutObj(GXTlutObj *, void *, GXTlutFmt, u16);
}

extern "C" bool orre_xd_test_texture_objects(int (*start)(void *), void (*stop)(void *)) {
    OrreGuestWindow window{};
    if (!orre_guest_window_open(&window)) return false;
    const bool bound = orre_renderer_memory_acquire(&window);
    const bool renderer = bound && start(nullptr);
    bool result = false;
    if (renderer && GXInit(window.mem1 + 0x40000, 0x10000)) {
        auto *tex = window.mem1 + 0x510000;
        void *xfb = window.mem1 + 0x10000;
        GXTexObj guest{};
        for (unsigned i = 0; i < 32; i += 2) {
            tex[i] = 0xff; tex[i+1] = 0xd0;
            tex[32+i] = 0x55; tex[33+i] = 0x13;
        }
        orre_xd_GXInitTexObj(&guest, tex, 4, 4, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
        orre_xd_GXInitTexObjWrapMode(&guest, GX_REPEAT, GX_CLAMP);
        orre_xd_GXInitTexObjLOD(&guest, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        const auto *record = reinterpret_cast<const unsigned char *>(&guest);
        const uint32_t image = orre_read_be32(record + 12);

        GXTlutObj palette{};
        orre_xd_GXInitTlutObj(&palette, tex + 64, GX_TL_RGB565, 16);
        const auto *tlut = reinterpret_cast<const unsigned char *>(&palette);
        GXTexObj indexed{};
        orre_xd_GXInitTexObjCI(&indexed, tex + 128, 8, 8, GX_TF_C4, GX_CLAMP, GX_CLAMP, GX_FALSE, 1);
        orre_xd_GXInitTexObjTlut(&indexed, 3);
        const auto *ci = reinterpret_cast<const unsigned char *>(&indexed);
        const bool objectsReady = image == (0x510000 >> 5) &&
            (orre_read_be32(record) & 3) == GX_REPEAT && orre_read_be32(record + 8) == 0x600c03 &&
            orre_read_be32(tlut) == 1u << 10 && orre_read_be32(tlut + 4) == (0x64000000u | (0x510040u >> 5)) &&
            tlut[8] == 0 && tlut[9] == 16 && !(ci[31] & 2) && orre_read_be32(ci + 24) == 3;

        GXSetViewport(0, 0, 64, 64, 0, 1);
        GXSetScissor(0, 0, 64, 64);
        GXSetCullMode(GX_CULL_NONE);
        GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
        GXSetNumChans(0);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        float projection[4][4] = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1}};
        float transform[3][4] = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}};
        GXSetProjection(projection, GX_ORTHOGRAPHIC);
        GXLoadPosMtxImm(transform, 0);
        GXSetCurrentMtx(0);
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GXSetDispCopySrc(0, 0, 64, 64);
        GXSetDispCopyDst(64, 64);
        GXSetDispCopyYScale(1);

        // Follow the game state writer: use the guest words verbatim as the BP fields.
        unsigned char commands[20] = {};
        constexpr unsigned bp[] = {0x80, 0x84, 0x88, 0x94};
        for (unsigned i = 0; i < 4; ++i) {
            commands[5*i] = 0x61;
            orre_write_be32(commands + 5*i + 1, bp[i] << 24 | (orre_read_be32(record + i*4) & 0xffffff));
        }
        orre_sms_gx_diagnostics_enable(1);
        const bool fed = GXPC_FifoRun(commands, sizeof commands) == sizeof commands;
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
        GXPosition3f32(-1, -1, -0.5); GXTexCoord2f32(0, 0);
        GXPosition3f32(1, -1, -0.5); GXTexCoord2f32(1, 0);
        GXPosition3f32(-1, 1, -0.5); GXTexCoord2f32(0, 1);
        GXEnd();
        GXCopyDisp(xfb, GX_FALSE);
        OrreXdRenderSummary summary{};
        int width = 0, height = 0;
        unsigned matched = 0;
        if (orre_sms_gx_diagnostics_take(xfb, &summary) && GXPC_ReadXFB(xfb, nullptr, &width, &height) &&
            width == 64 && height == 64) {
            uint8_t pixels[64*64*4] = {};
            if (GXPC_ReadXFB(xfb, pixels, &width, &height)) {
                for (size_t p = 0; p < sizeof pixels; p += 4)
                    matched += std::abs(int(pixels[p]) - 0xd0) < 4 && std::abs(int(pixels[p+1]) - 0x55) < 4 &&
                               std::abs(int(pixels[p+2]) - 0x13) < 4;
            }
        }
        result = objectsReady && fed && summary.texture_loads == 1 && !summary.texture_unmapped &&
            summary.texture_uploads && matched > 100;
        if (!result)
            std::fprintf(stderr, "Texture object test: layout=%d fifo=%d load=%u unmapped=%u uploaded=%u color=%u\n",
                objectsReady, fed, summary.texture_loads, summary.texture_unmapped, summary.texture_uploads, matched);
    }
    if (renderer) stop(nullptr);
    if (bound) result = orre_renderer_memory_release() && result;
    orre_guest_window_close(&window);
    return result;
}
