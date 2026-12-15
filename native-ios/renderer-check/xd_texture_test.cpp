#include "renderer_namespace.h"
#include "guest_bridge.h"
extern "C" {
#include "guest_access.h"
}
#include "xd_render_diagnostics.h"
#include "xd_bootstrap.h"
#ifdef ORRE_XD_BOOT_SELFTEST
#include "xd_fifo_sdk.h"
#include <algorithm>
#endif
#include "sms_gx/gx_pc.h"
#include <dolphin/gx.h>
#include "gx_internal.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef ORRE_XD_BOOT_SELFTEST
namespace gx { void orreWaitDrawSync(); }
#endif

extern "C" {
void orre_xd_GXLoadPosMtxImm(const void *, u32);
void orre_xd_GXLoadNrmMtxImm(const void *, u32);
void orre_xd_GXInitTexObj(GXTexObj *, void *, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, u8);
void orre_xd_GXInitTexObjCI(GXTexObj *, void *, u16, u16, GXCITexFmt, GXTexWrapMode, GXTexWrapMode, u8, u32);
void orre_xd_GXInitTexObjLOD(GXTexObj *, GXTexFilter, GXTexFilter, f32, f32, f32, GXBool, GXBool, GXAnisotropy);
void orre_xd_GXInitTexObjWrapMode(GXTexObj *, GXTexWrapMode, GXTexWrapMode);
void orre_xd_GXInitTexObjTlut(GXTexObj *, u32);
void orre_xd_GXInitTlutObj(GXTlutObj *, void *, GXTlutFmt, u16);
void orre_xd_GXInitLightColor(GXLightObj *, u32);
void orre_xd_GXSetChanAmbColor(GXChannelID, u32);
void orre_xd_GXSetChanMatColor(GXChannelID, u32);
void orre_xd_GXSetTevColor(GXTevRegID, u32);
void orre_xd_GXSetTevKColor(GXTevKColorID, u32);
void orre_xd_GXSetTevColorS10(GXTevRegID, u64);
void orre_xd_GXSetFog(GXFogType, f32, f32, f32, f32, u32);
}

static bool warningPattern(const uint8_t *pixels, int width) {
    const uint8_t *light = pixels + (220 * width + 200) * 4;
    const uint8_t *dark = pixels + (220 * width + 465) * 4;
    return light[0] > 240 && light[1] > 240 && light[2] > 240 && !(dark[0] | dark[1] | dark[2]);
}

static bool writeWarningProjection(const float (&matrix)[4][4]) {
    // XF 0x1020へ正射影係数と投影種別を送る。
    unsigned char command[33] = {0x10, 0, 6, 0x10, 0x20};
    const float coefficients[] = {matrix[0][0], matrix[0][3], matrix[1][1], matrix[1][3], matrix[2][2], matrix[2][3]};
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t bits;
        std::memcpy(&bits, coefficients + i, sizeof(bits));
        orre_write_be32(command + 5 + 4*i, bits);
    }
    orre_write_be32(command + 29, 1);
    return GXPC_FifoRun(command, sizeof command) == sizeof command;
}

#ifdef ORRE_XD_BOOT_SELFTEST
static bool allBytes(const uint8_t *first, const uint8_t *last, uint8_t expected) {
    return std::all_of(first, last, [expected](uint8_t byte) { return byte == expected; });
}

static bool captureList(OrreXdFifo *fifo, unsigned char *list) {
    const auto *saved = GXPC_FifoRecordPtr();
    constexpr uint8_t expected[] = {0x61, 0xf6, 0x01, 0x23, 0x45, 0x61, 0xf7, 0xab, 0xcd, 0xe0};
    std::memset(list - 32, 0xa5, 128);
    GXBeginDisplayList(list, 64);
    GXResetWriteGatherPipe();
    orre_xd_wgpipe_i8(0x61);
    orre_xd_wgpipe_i16(0xf601);
    orre_xd_wgpipe_i16(0x2345);
    orre_xd_GXFlush();  // While the list owns the write pipe, the outer ring stays uncommitted.
    orre_xd_wgpipe_i8(0x61);
    orre_xd_wgpipe_i32(0xf7abcde0);
    const uint32_t size = GXEndDisplayList();
    if (size != 32 || GXPC_FifoRecordPtr() != saved || orre_xd_fifo_fault(fifo) ||
        std::memcmp(list, expected, sizeof expected) || !allBytes(list + sizeof expected, list + size, 0) ||
        !allBytes(list - 32, list, 0xa5) || !allBytes(list + size, list + 96, 0xa5)) return false;

    // Exercise the real display-list opcode's address translation and command decoder.
    orre_sms_gx_diagnostics_enable(1);
    unsigned char call[9] = {0x40};
    orre_write_be32(call + 1, GXPC_PtrToPhys(list));
    orre_write_be32(call + 5, size);
    OrreXdRenderSummary summary{};
    const bool played = GXPC_FifoRun(call, sizeof call) == sizeof call &&
        orre_sms_gx_diagnostics_take(nullptr, &summary) && summary.events[ORRE_LIST_FIFO] == 1 &&
        !summary.events[ORRE_LIST_REJECT] && !summary.events[ORRE_FIFO_UNKNOWN] &&
        !summary.events[ORRE_FIFO_TRUNCATED] && summary.tev_writes == 2;
    orre_sms_gx_diagnostics_enable(0);

    std::memset(list - 32, 0xa5, 128);
    GXBeginDisplayList(list, 32);
    for (unsigned i = 0; i < 8; ++i) orre_xd_wgpipe_i32(0);
    orre_xd_wgpipe_i16(0x5678);
    return GXEndDisplayList() == 0 && GXPC_FifoRecordPtr() == saved && !orre_xd_fifo_fault(fifo) &&
        allBytes(list - 32, list, 0xa5) && allBytes(list, list + 32, 0) &&
        allBytes(list + 32, list + 96, 0xa5) && played;
}

static std::vector<uint16_t> retiredTokens;
static void captureDrawToken(uint16_t token) { retiredTokens.push_back(token); }

static bool testFifoDrawTokens(OrreXdFifo *fifo, void *recordedFifo) {
    retiredTokens.clear();
    const auto previous = GXSetDrawSyncCallback(captureDrawToken);
    const uint16_t before = GXReadDrawSync();
    GXSetDrawSync(0xfffe);
    GXSetDrawSync(1);
    orre_xd_GXFlush();
    const bool deferred = retiredTokens.empty() && GXReadDrawSync() == before;
    const bool ran = orre_xd_fifo_submit(fifo, recordedFifo);
    GXSetDrawSyncCallback(previous);
    const bool matched = retiredTokens == std::vector<uint16_t>{0xfffe, 1};
    if (!deferred || !ran || GXReadDrawSync() != 1 || !matched)
        std::fprintf(stderr, "GX draw token: deferred=%d replay=%d token=%u callbacks=%zu order=%d\n",
                     deferred, ran, unsigned(GXReadDrawSync()), retiredTokens.size(), matched);
    return deferred && ran && GXReadDrawSync() == 1 && matched;
}

static bool testGuestDisplayLists(OrreRuntime &runtime, OrreGuestWindow &window) {
    auto *fifo = orre_xd_fifo_open(&runtime);
    if (!fifo) return false;
    auto *gp = window.mem1 + 0x4000;
    auto *cpu = window.mem1 + 0x4080;
    auto *tokenFifo = window.mem1 + 0x4100;
    auto *ring = window.mem1 + 0x71000;
    auto *list = window.mem1 + 0x72000;
    auto *listAlias = window.mem1_uncached + 0x72000;
    const bool sdk = orre_xd_fifo_sdk_bind(fifo);
    bool passed = sdk && orre_xd_fifo_init(fifo, gp, window.mem1 + 0x70000, 1024) &&
        orre_xd_fifo_init(fifo, cpu, ring, 1024) && orre_xd_fifo_gpu(fifo, gp) && orre_xd_fifo_cpu(fifo, gp) &&
        captureList(fifo, list) && captureList(fifo, listAlias) &&
        std::memcmp(list,listAlias,64)==0 &&
        orre_xd_fifo_init(fifo, tokenFifo, window.mem1 + 0x73000, 1024) &&
        orre_xd_fifo_cpu(fifo, tokenFifo) && testFifoDrawTokens(fifo, tokenFifo) &&
        orre_xd_fifo_gpu(fifo, gp) && orre_xd_fifo_cpu(fifo, cpu);
    if (passed) {
        std::memset(ring, 0xa5, 1024);
        orre_xd_wgpipe_i8(0);  // Start a ring write without publishing it to the GPU.
        unsigned char descriptor[128];
        std::memcpy(descriptor, cpu, sizeof descriptor);
        passed = GXPC_FifoRecordPtr() == ring + 1 && captureList(fifo, list) &&
            !std::memcmp(cpu, descriptor, sizeof descriptor) && ring[0] == 0 && allBytes(ring + 1, ring + 1024, 0xa5);
        if (passed) {
            orre_xd_wgpipe_i16(0x1234);
            orre_xd_GXFlush();
            OrreXdFifoInfo committed{};
            passed = ring[1] == 0x12 && ring[2] == 0x34 && orre_xd_fifo_info(fifo, cpu, &committed) &&
                committed.cpu && !committed.gpu && committed.count == 32;
        }
    }
    if (sdk) passed = orre_xd_fifo_sdk_unbind() && passed;
    return orre_xd_fifo_close(fifo) && passed;
}
#endif

#ifdef __APPLE__
extern "C" int orre_xd_test_scan_textured_xfb(OrreRuntime *, void *, u16, u16, OrreVideoPresent, void *);
namespace {
struct Scan {
    void *xfb;
    uint64_t id;
    int width, height;
    bool visible;
    bool intensity;
    bool ok = false;
};

void verifyScan(void *context, const OrreVideoFrame *frame) {
    auto &scan = *static_cast<Scan *>(context);
    if (frame->black || frame->yuyv != scan.xfb || int(frame->width) != scan.width || int(frame->height) != scan.height ||
        orre_sms_gx_displayed_frame(frame->yuyv) != scan.id) return;
    int width = 0, height = 0;
    if (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) || width != scan.width || height != scan.height) return;
    std::vector<uint8_t> rgba(size_t(width) * height * 4);
    if (!GXPC_ReadXFB(frame->yuyv, rgba.data(), &width, &height)) return;
    if (scan.intensity) {
        scan.ok = warningPattern(rgba.data(), width);
        return;
    }
    const uint8_t *center = rgba.data() + (32 * width + 32) * 4;
    scan.ok = scan.visible ? std::abs(int(center[0]) - 0xd0) < 4 && std::abs(int(center[1]) - 0x55) < 4 &&
        std::abs(int(center[2]) - 0x13) < 4 : !(center[0] | center[1] | center[2]);
}
}
#endif

enum class TextureFixture { Opaque, ColorWritesDisabled, Transparent, WarningIntensity, Uncached };

static bool testTexture(int (*start)(void *), void (*stop)(void *), TextureFixture fixture) {
    const bool masked = fixture == TextureFixture::ColorWritesDisabled;
    const bool transparent = fixture == TextureFixture::Transparent;
    const bool intensity = fixture == TextureFixture::WarningIntensity;
    const bool uncached = fixture == TextureFixture::Uncached;
    const unsigned expectedPixels = fixture == TextureFixture::Opaque || uncached ? 32 * 32 : 0;
    const int frameWidth = intensity ? 640 : 64;
    const int frameHeight = intensity ? 480 : 64;
    const unsigned textureSize = intensity ? 8 : 4;
    const GXTexFmt format = intensity ? GX_TF_I4 : GX_TF_RGBA8;
    OrreGuestWindow window{};
    if (!orre_guest_window_open(&window)) return false;
    if (uncached && !window.mem1_uncached) {
        orre_guest_window_close(&window);
        return false;
    }
#if defined(__APPLE__) || defined(ORRE_XD_BOOT_SELFTEST)
    OrreRuntime runtime{};
    OrreDiscBoot boot{};
    boot.arena_low = 0x80500000;
    boot.arena_high = 0x81700000;
    // 原作起動と同じ順で、ゲスト実行環境を描画部より先に取得する。
    if (!orre_runtime_bind(&runtime, &window, &boot, orre_host_monotonic_ns, nullptr)) {
        orre_guest_window_close(&window);
        return false;
    }
#endif
    const bool bound = orre_renderer_memory_acquire(&window);
    const bool renderer = bound && start(nullptr);
    bool initialized = renderer && GXInit(window.mem1 + 0x40000, 0x10000);
#ifdef ORRE_XD_BOOT_SELFTEST
    if (initialized && fixture == TextureFixture::Opaque) {
        OrreXdRenderQuality quality{};
        const bool scaled = orre_sms_gx_configure_quality(2, 4, 0, &quality) &&
            quality.efb_width == 1280 && quality.efb_height == 1056 && quality.anisotropy == 4;
        const bool reset = orre_sms_gx_configure_quality(1, 0, 0, &quality) &&
            quality.efb_width == 640 && quality.efb_height == 528 && !quality.anisotropy && !quality.msaa;
        if (!scaled || !reset) std::fputs("GX quality prototype: 2x configuration or baseline restoration failed\n", stderr);
        initialized = scaled && reset && testGuestDisplayLists(runtime, window) && GXInit(window.mem1 + 0x40000, 0x10000);
        if (!initialized)
            std::fputs("GX list capture: raw FIFO recording, bounds, replay or restoration failed\n", stderr);
    }
#endif
    bool result = false;
    if (initialized) {
        unsigned char *memory = uncached ? window.mem1_uncached : window.mem1;
        auto *tex = memory + 0x510000;
        const uint32_t xfbOffset = intensity ? 0x100000 : 0x10000;
        void *xfb = window.mem1 + xfbOffset;
        GXTexObj guest{};
        if (intensity) {
            // 自作のI4タイル。左半分は白、右半分は透明な黒。
            for (unsigned i = 0; i < 32; ++i) tex[i] = i % 4 < 2 ? 0xff : 0;
        } else {
            for (unsigned i = 0; i < 32; i += 2) {
                tex[i] = transparent ? 0 : 0xff; tex[i+1] = 0xd0;
                tex[32+i] = 0x55; tex[33+i] = 0x13;
            }
        }
        orre_xd_GXInitTexObj(&guest, tex, textureSize, textureSize, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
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
        const uint32_t imageFormat = (uint32_t(format) << 20) | ((textureSize - 1) << 10) | (textureSize - 1);
        const bool objectsReady = image == (0x510000 >> 5) &&
            (orre_read_be32(record) & 3) == GX_REPEAT && orre_read_be32(record + 8) == imageFormat &&
            orre_read_be32(tlut) == 1u << 10 && orre_read_be32(tlut + 4) == (0x64000000u | (0x510040u >> 5)) &&
            tlut[8] == 0 && tlut[9] == 16 && !(ci[31] & 2) && orre_read_be32(ci + 24) == 3;

        GXSetViewport(0, 0, frameWidth, frameHeight, 0, 1);
        if (intensity) GXSetScissor(0, 0, frameWidth, frameHeight);
        else GXSetScissor(16, 16, 32, 32);
        GXSetCullMode(GX_CULL_NONE);
        GXSetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
        GXSetColorUpdate(masked ? GX_FALSE : GX_TRUE);
        GXSetAlphaUpdate(GX_FALSE);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_NOOP);
        GXSetNumChans(1);
        GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
        GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        float projection[4][4] = {{2.0f/608,0,0,-1}, {0,-2.0f/471,0,425.0f/471},
                                   {0,0,1.0f/30000,-1}, {0,0,0,1}};
        bool projectionReady = true;
        if (intensity) {
            projectionReady = writeWarningProjection(projection);
            // 原作のレイヤーはゲストのビッグエンディアン行列を27番に読み込む。
            auto *guestMatrix = window.mem1 + 0x530000;
            for (unsigned i = 0; i < 12; ++i) orre_write_be32(guestMatrix + 4*i, i % 5 == 0 ? 0x3f800000 : 0);
            orre_xd_GXLoadPosMtxImm(guestMatrix, 27);
            GXSetCurrentMtx(27);
        } else {
            float transform[3][4] = {{1,0,0,0}, {0,1,0,0}, {0,0,1,0}};
            GXSetProjection(projection, GX_ORTHOGRAPHIC);
            GXLoadPosMtxImm(transform, 0);
            GXSetCurrentMtx(0);
        }
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
        GXSetDispCopySrc(0, 0, frameWidth, frameHeight);
        GXSetDispCopyDst(frameWidth, frameHeight);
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
        auto *list = window.mem1 + 0x520000;
        GXBeginDisplayList(list, 256);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        GXPosition2f32(100, 60); GXColor4u8(255,255,255,255); GXTexCoord2f32(0, 0);
        GXPosition2f32(508, 60); GXColor4u8(255,255,255,255); GXTexCoord2f32(1, 0);
        GXPosition2f32(508, 370); GXColor4u8(255,255,255,255); GXTexCoord2f32(1, 1);
        GXPosition2f32(100, 370); GXColor4u8(255,255,255,255); GXTexCoord2f32(0, 1);
        GXEnd();
        const unsigned listBytes = GXEndDisplayList();
        unsigned char call[9] = {0x40};
        orre_write_be32(call + 1, GXPC_PtrToPhys(memory + 0x520000));
        orre_write_be32(call + 5, listBytes);
        const bool replayed = listBytes && GXPC_FifoRun(call, sizeof call) == sizeof call;
        GXCopyDisp(memory + xfbOffset, GX_FALSE);
        OrreXdRenderSummary summary{};
        int width = 0, height = 0;
        unsigned matched = 0;
        bool patternReady = false;
        if (orre_sms_gx_diagnostics_take(xfb, &summary) &&
            GXPC_ReadXFB(memory + xfbOffset, nullptr, &width, &height) &&
            width == frameWidth && height == frameHeight) {
            std::vector<uint8_t> pixels(size_t(width) * height * 4);
            if (GXPC_ReadXFB(xfb, pixels.data(), &width, &height)) {
                if (intensity) patternReady = warningPattern(pixels.data(), width);
                for (size_t p = 0; p < pixels.size(); p += 4) {
                    if (intensity) matched += bool(pixels[p] | pixels[p+1] | pixels[p+2]);
                    else matched += std::abs(int(pixels[p]) - 0xd0) < 4 && std::abs(int(pixels[p+1]) - 0x55) < 4 &&
                                    std::abs(int(pixels[p+2]) - 0x13) < 4;
                }
            }
        }
        const bool pixelsReady = intensity ? patternReady && matched > 50000 && matched < 100000 : matched == expectedPixels;
        const unsigned nonblackTexels = intensity ? 32 : 16;
        result = objectsReady && projectionReady && fed && replayed && summary.texture_loads == 1 && !summary.texture_unmapped &&
            summary.texture_uploads && pixelsReady && summary.efb.nonblack == matched &&
            summary.displayed_xfb.nonblack == matched && summary.displayed_frame == summary.sampled_frame &&
            summary.events[ORRE_GX_BEGIN] == 1 && summary.events[ORRE_FIFO_RECORDED_BYTES] > 0 &&
            summary.events[ORRE_LIST_FIFO] == 1 && summary.events[ORRE_PRIMITIVE] == 1 &&
            summary.events[ORRE_VERTICES_KEPT] == 4 && summary.events[ORRE_PRIMITIVE_INDICES] == 6 &&
            summary.events[ORRE_DRAW_TEXTURED] == 1 && summary.events[ORRE_DRAW_COLOR_MASKED] == unsigned(masked) &&
            summary.events[ORRE_TEXTURE_TRANSPARENT] == unsigned(transparent) &&
            summary.texture_pixels.sampled == textureSize * textureSize && summary.texture_pixels.nonblack == nonblackTexels &&
            summary.texture_pixels.nonzero_alpha == (transparent ? 0 : nonblackTexels);
#ifdef __APPLE__
        Scan scan{xfb, summary.displayed_frame, frameWidth, frameHeight, intensity || expectedPixels != 0, intensity};
        result = result && summary.events[ORRE_METAL_DRAW] && summary.events[ORRE_METAL_COMPLETE] &&
            !summary.events[ORRE_METAL_ERROR] && summary.completed_draws && summary.first_draw_serial &&
            summary.last_completed_serial >= summary.last_draw_serial &&
            summary.completed_draw_through_frame == summary.displayed_frame &&
            orre_xd_test_scan_textured_xfb(&runtime, xfb, frameWidth, frameHeight, verifyScan, &scan) && scan.ok;
#endif
        if (result && fixture == TextureFixture::Opaque) {
            // Exercise reuse and fallback on the same XFB, including a clear
            // which must invalidate the saved EFB generation.
            std::vector<uint8_t> baseline(size_t(width) * height * 4), optimized(baseline.size());
            const auto read = [&](std::vector<uint8_t> &pixels) {
                int w = 0, h = 0;
                return GXPC_ReadXFB(xfb, nullptr, &w, &h) && w == width && h == height &&
                    GXPC_ReadXFB(xfb, pixels.data(), &w, &h);
            };
            OrreXdRenderSummary reused{}, afterClear{}, restored{};
            result = read(baseline);
#ifdef ORRE_XD_BOOT_SELFTEST
            int asyncWidth = 0, asyncHeight = 0;
            const bool queued = orre_sms_gx_queue_xfb(xfb, &asyncWidth, &asyncHeight);
            gx::orreWaitDrawSync();
            result = result && queued && asyncWidth == width && asyncHeight == height &&
                orre_sms_gx_take_xfb(optimized.data(), optimized.size()) && baseline == optimized;
            orre_sms_gx_cancel_xfb();
#endif
            orre_sms_gx_set_profile(1);
            orre_sms_gx_set_optimization(1);
            GXCopyDisp(xfb, GX_TRUE);
            result = result && read(optimized) && baseline == optimized &&
                orre_sms_gx_diagnostics_take(xfb, &reused) &&
                reused.events[ORRE_EFB_COPY_DISPLAY] == 1 && reused.events[ORRE_EFB_COPY_REUSE] == 1;
            GXCopyDisp(xfb, GX_FALSE);
            result = result && read(optimized) && baseline != optimized &&
                orre_sms_gx_diagnostics_take(xfb, &afterClear) &&
                afterClear.events[ORRE_EFB_COPY_DISPLAY] == 1 && !afterClear.events[ORRE_EFB_COPY_REUSE];
            orre_sms_gx_set_optimization(0);
            std::vector<uint8_t> cleared(optimized);
            GXCopyDisp(xfb, GX_FALSE);
            result = result && read(optimized) && cleared == optimized &&
                orre_sms_gx_diagnostics_take(xfb, &restored) && !restored.events[ORRE_EFB_COPY_REUSE];
            orre_sms_gx_set_profile(0);
#ifdef ORRE_XD_BOOT_SELFTEST
            // Replay two cached arena ranges on the same draw state, then compare
            // the full XFB and the actual Metal encodes with batching disabled/enabled.
            unsigned char twoCalls[sizeof call * 2 + 5];
            std::memcpy(twoCalls, call, sizeof call);
            const unsigned char unusedSampler[] = {0x61, 0xa0, 0, 0, 1};
            const unsigned char resetSampler[] = {0x61, 0xa0, 0, 0, 0};
            std::memcpy(twoCalls + sizeof call, unusedSampler, sizeof unusedSampler);
            std::memcpy(twoCalls + sizeof call + sizeof unusedSampler, call, sizeof call);
            OrreXdRenderSummary separate{}, combined{}, reset{};
            GXCallDisplayList(list, listBytes); // Warm the validated cache without changing the test state.
            bool batched = true;
            for (int mode = 0; mode < 2; ++mode) {
                orre_sms_gx_set_optimization(mode);
                batched = batched && GXPC_FifoRun(resetSampler, sizeof resetSampler) == sizeof resetSampler;
                GXCopyDisp(xfb, GX_TRUE);
                orre_sms_gx_diagnostics_take(xfb, &reset);
                const bool ran = GXPC_FifoRun(twoCalls, sizeof twoCalls) == sizeof twoCalls;
                GXCopyDisp(xfb, GX_FALSE);
                batched = ran && read(mode ? optimized : baseline) &&
                    orre_sms_gx_diagnostics_take(xfb, mode ? &combined : &separate) && batched;
            }
            orre_sms_gx_set_optimization(0);
            const bool same = baseline == optimized;
            if (!batched || !same || combined.events[ORRE_LIST_CACHED_RUN] != 2 ||
                combined.events[ORRE_BP_UNUSED_TEXTURE_WRITE] != 1 ||
                !combined.events[ORRE_ARENA_PACKED] ||
                combined.events[ORRE_METAL_DRAW] >= separate.events[ORRE_METAL_DRAW]) {
                std::fprintf(stderr, "GX arena packing: same=%d draws=%llu -> %llu packed=%llu\n",
                    same, (unsigned long long)separate.events[ORRE_METAL_DRAW],
                    (unsigned long long)combined.events[ORRE_METAL_DRAW],
                    (unsigned long long)combined.events[ORRE_ARENA_PACKED]);
                result = false;
            }
            OrreXdRenderQuality changed{};
            const int down = orre_gx_scale_for_cadence(2, 2, 3, 0);
            orre_sms_gx_request_scale(down);
            GXCopyDisp(xfb, GX_FALSE);
            result = result && orre_sms_gx_take_scale_result(&changed) == 1 && changed.scale == 1 && changed.efb_width == 640;
            const int up = orre_gx_scale_for_cadence(1, 2, 0, 30);
            orre_sms_gx_request_scale(up);
            GXCopyDisp(xfb, GX_FALSE);
            result = result && orre_sms_gx_take_scale_result(&changed) == 1 && changed.scale == 2 && changed.efb_width == 1280;
            orre_sms_gx_request_scale(1);
            GXCopyDisp(xfb, GX_FALSE);
            result = result && orre_sms_gx_take_scale_result(&changed) == 1 && changed.scale == 1;
#endif
            if (!result) std::fprintf(stderr, "EFB reuse: copies=%llu reuse=%llu after clear=%llu restored=%llu\n",
                static_cast<unsigned long long>(reused.events[ORRE_EFB_COPY_DISPLAY]),
                static_cast<unsigned long long>(reused.events[ORRE_EFB_COPY_REUSE]),
                static_cast<unsigned long long>(afterClear.events[ORRE_EFB_COPY_REUSE]),
                static_cast<unsigned long long>(restored.events[ORRE_EFB_COPY_REUSE]));
        }
        if (!result)
            std::fprintf(stderr, "2D GX list: case=%d layout=%d fifo=%d list=%u load=%u unmapped=%u uploaded=%u EFB=%u XFB=%u matched=%u expected=%u\n",
                int(fixture), objectsReady, fed, listBytes, summary.texture_loads, summary.texture_unmapped,
                summary.texture_uploads, summary.efb.nonblack, summary.displayed_xfb.nonblack, matched, expectedPixels);
    }
    if (renderer) stop(nullptr);
    if (bound) result = orre_renderer_memory_release() && result;
#if defined(__APPLE__) || defined(ORRE_XD_BOOT_SELFTEST)
    result = orre_runtime_unbind(&runtime) && result;
#endif
    orre_guest_window_close(&window);
    return result;
}

static bool testColorWords(OrreGuestWindow &window) {
    using namespace gx;
    orre_xd_GXSetTevColor(GX_TEVREG0, 0x12345678);
    orre_xd_GXSetTevKColor(GX_KCOLOR2, 0x21436587);
    // 負の赤・青と正の緑・アルファを含む、元の16ビット成分を検査する。
    orre_xd_GXSetTevColorS10(GX_TEVREG1, UINT64_C(0xfff80060fe800117));
    orre_xd_GXSetFog(GX_FOG_NONE, 0, 1, 0, 1, 0x2468ace1);
    const bool bp = g.bp[BP_TEV_REG + 2 * GX_TEVREG0] == 0x078012 &&
        g.bp[BP_TEV_REG + 2 * GX_TEVREG0 + 1] == 0x034056 &&
        g.kreg[2 * GX_KCOLOR2] == 0x887021 && g.kreg[2 * GX_KCOLOR2 + 1] == 0x843065 &&
        g.bp[BP_TEV_REG + 2 * GX_TEVREG1] == 0x1177f8 &&
        g.bp[BP_TEV_REG + 2 * GX_TEVREG1 + 1] == 0x060680 && g.bp[BP_FOG_COLOR] == 0x2468ac;

    constexpr u32 ambient = 0x11223344;
    constexpr u32 material = 0xd2965afa;
    constexpr u32 diffuse = 0x174183cc;
    GXLightObj light{};
    orre_xd_GXInitLightColor(&light, diffuse);
    GXInitLightPos(&light, 0, 0, 10000);
    GXLoadLightObjImm(&light, GX_LIGHT0);
    orre_xd_GXSetChanAmbColor(GX_COLOR0A0, ambient);
    orre_xd_GXSetChanMatColor(GX_COLOR0A0, material);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_TRUE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
    GXSetChanCtrl(GX_ALPHA0, GX_FALSE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
    const bool xf = g.xfReg[XFR_AMB0] == ambient && g.xfReg[XFR_MAT0] == material && g.xfMem[0x603] == diffuse;

    GXSetViewport(0, 0, 64, 64, 0, 1);
    GXSetScissor(0, 0, 64, 64);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaUpdate(GX_TRUE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_NOOP);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    float projection[4][4] = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
    if (!writeWarningProjection(projection)) return false;
    auto *matrix = window.mem1 + 0x20000;
    for (unsigned i = 0; i < 12; ++i) orre_write_be32(matrix + 4 * i, i % 5 == 0 ? 0x3f800000 : 0);
    orre_xd_GXLoadPosMtxImm(matrix, GX_PNMTX0);
    orre_xd_GXLoadNrmMtxImm(matrix, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 8);
    for (int face = 0; face < 2; ++face) {
        const float left = float(face - 1), right = float(face), normal = face ? -1.0f : 1.0f;
        GXPosition3f32(left, 1, -0.5f); GXNormal3f32(0, 0, normal);
        GXPosition3f32(right, 1, -0.5f); GXNormal3f32(0, 0, normal);
        GXPosition3f32(right, -1, -0.5f); GXNormal3f32(0, 0, normal);
        GXPosition3f32(left, -1, -0.5f); GXNormal3f32(0, 0, normal);
    }
    GXEnd();
    GXSetDispCopySrc(0, 0, 64, 64);
    GXSetDispCopyDst(64, 64);
    GXSetDispCopyYScale(1);
    void *xfb = window.mem1 + 0x10000;
    GXCopyDisp(xfb, GX_FALSE);
    int width = 0, height = 0;
    std::vector<uint8_t> pixels(64 * 64 * 4);
    if (!GXPC_ReadXFB(xfb, nullptr, &width, &height) || width != 64 || height != 64 ||
        !GXPC_ReadXFB(xfb, pixels.data(), &width, &height)) return false;
    const uint8_t *front = &pixels[4 * (32 * width + 16)];
    const uint8_t *back = &pixels[4 * (32 * width + 48)];
    // 前面は拡散光と環境光、背面は環境光だけを材質色に重ねる。
    const bool colors = std::abs(int(front[0]) - 33) < 4 && std::abs(int(front[1]) - 58) < 4 &&
        std::abs(int(front[2]) - 64) < 4 && std::abs(int(back[0]) - 14) < 4 &&
        std::abs(int(back[1]) - 20) < 4 && std::abs(int(back[2]) - 18) < 4;
    std::fprintf(bp && xf && colors ? stdout : stderr, "GX guest color words: BP=%d XF=%d lit=%u,%u,%u ambient=%u,%u,%u\n",
                 bp, xf, front[0], front[1], front[2], back[0], back[1], back[2]);
    return bp && xf && colors;
}

static void drawLitPanels() {
    constexpr GXColorSrc sources[] = {GX_SRC_REG, GX_SRC_VTX};
    constexpr u32 lightMask = GX_LIGHT0 | GX_LIGHT1 | GX_LIGHT2;
    for (unsigned material = 0; material < 2; ++material) {
        GXSetChanCtrl(GX_COLOR0, GX_TRUE, GX_SRC_REG, sources[material], lightMask, GX_DF_CLAMP, GX_AF_SPOT);
        const float left = float(material) - 1, right = float(material);
        GXBegin(GX_QUADS, GX_VTXFMT0, 8);
        for (unsigned face = 0; face < 2; ++face) {
            const float top = 1 - float(face), bottom = -float(face), normal = face ? -1.0f : 1.0f;
            const float corners[][2] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
            for (const auto &corner : corners) {
                GXPosition3f32(corner[0], corner[1], -0.5f);
                GXNormal3f32(0, 0, normal);
                GXColor4u8(72, 208, 172, 127);
            }
        }
        GXEnd();
    }
}

static bool checkLitPanels(const void *xfb, unsigned stages, unsigned raster) {
    // 色0は環境光に約 (78,40,100)、色1は約 (64,46,96) を前面だけ加える。
    // 色0は左がレジスター材質色、右が頂点材質色。色1は左右とも同じレジスター材質色。
    constexpr int expected[2][2][2][3] = {
        {{{79, 50, 57}, {18, 24, 19}}, {{29, 64, 102}, {6, 32, 34}}},
        {{{40, 35, 105}, {12, 9, 27}}, {{40, 35, 105}, {12, 9, 27}}},
    };
    int width = 0, height = 0;
    std::vector<uint8_t> pixels(64 * 64 * 4);
    if (!GXPC_ReadXFB(xfb, nullptr, &width, &height) || width != 64 || height != 64 ||
        !GXPC_ReadXFB(xfb, pixels.data(), &width, &height)) return false;
    const int divisor = stages == 1 ? 1 : 2;
    for (unsigned material = 0; material < 2; ++material) {
        for (unsigned face = 0; face < 2; ++face) {
            const auto *rgb = &pixels[4 * ((16 + 32 * face) * width + 16 + 32 * material)];
            const int *want = expected[raster][material][face];
            if (std::abs(int(rgb[0]) - want[0] / divisor) < 4 &&
                std::abs(int(rgb[1]) - want[1] / divisor) < 4 &&
                std::abs(int(rgb[2]) - want[2] / divisor) < 4) continue;
            std::fprintf(stderr, "GX lighting: TEV=%u channel=%u material=%u face=%u RGB=%u,%u,%u expected=%d,%d,%d\n",
                         stages, raster, material, face, rgb[0], rgb[1], rgb[2],
                         want[0] / divisor, want[1] / divisor, want[2] / divisor);
            return false;
        }
    }
    return true;
}

static bool testRasterLighting(OrreGuestWindow &window) {
    // 直前の試験の正射影、単位法線行列、64×64のコピーを使う。
    // 別々の色・向き・減衰の3灯にして、各ライトが画素に寄与することを検査する。
    constexpr struct {
        GXLightID slot;
        u32 rgba;
        float positionZ, directionX, directionZ, angleLinear, angleQuadratic, distanceConstant;
    } lights[] = {
        {GX_LIGHT0, 0x9c000011, 16, 0, -1, 1, 0, 2},
        {GX_LIGHT1, 0x00a00061, 24, 0, -1, 0, 1, 4},
        {GX_LIGHT2, 0x00007d91, 20, 0.6f, -0.8f, 1, 0, 1},
    };
    for (const auto &parameters : lights) {
        GXLightObj light{};
        orre_xd_GXInitLightColor(&light, parameters.rgba);
        GXInitLightPos(&light, 0, 0, parameters.positionZ);
        GXInitLightDir(&light, parameters.directionX, 0, parameters.directionZ);
        GXInitLightAttn(&light, 0, parameters.angleLinear, parameters.angleQuadratic, parameters.distanceConstant, 0, 0);
        GXLoadLightObjImm(&light, parameters.slot);
    }
    orre_xd_GXSetChanAmbColor(GX_COLOR0A0, 0x172733a2);
    orre_xd_GXSetChanMatColor(GX_COLOR0A0, 0xc8a060d4);
    constexpr struct {
        GXLightID slot;
        u32 rgba;
        float distanceConstant;
    } specular[] = {
        {GX_LIGHT3, 0x7f000037, 2}, {GX_LIGHT4, 0x008a0055, 3}, {GX_LIGHT5, 0x00006079, 1},
    };
    for (const auto &parameters : specular) {
        GXLightObj light{};
        orre_xd_GXInitLightColor(&light, parameters.rgba);
        GXInitSpecularDirHA(&light, 0, 0, -1, 0, 0, 1);
        GXInitLightAttn(&light, 0, 0, 1, parameters.distanceConstant, 0, 0);
        GXLoadLightObjImm(&light, parameters.slot);
    }
    orre_xd_GXSetChanAmbColor(GX_COLOR1A1, 0x1b0f216a);
    orre_xd_GXSetChanMatColor(GX_COLOR1A1, 0x7192cfed);
    GXSetChanCtrl(GX_COLOR1, GX_TRUE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT3 | GX_LIGHT4 | GX_LIGHT5, GX_DF_NONE, GX_AF_SPEC);
    GXSetChanCtrl(GX_ALPHA1, GX_FALSE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    void *xfb = window.mem1 + 0x10000;
    for (unsigned stages = 1; stages <= 4; ++stages) {
        const u8 channels = u8(1 + (stages - 1) % 2);
        GXSetNumChans(channels);
        GXSetNumTevStages(u8(stages));
        for (unsigned i = 0; i < stages; ++i) {
            const auto stage = GXTevStageID(i);
            GXSetTevOrder(stage, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, i ? GX_COLOR_NULL : GX_COLOR0A0);
            GXSetTevOp(stage, GX_PASSCLR);
        }
        // 追加した段を無視した場合も検出できるよう、最後の段で前段のRGBを半分にする。
        if (stages > 1) GXSetTevColorOp(GXTevStageID(stages - 1), GX_TEV_ADD, GX_TB_ZERO,
                                       GX_CS_DIVIDE_2, GX_TRUE, GX_TEVPREV);
        for (unsigned raster = 0; raster < channels; ++raster) {
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, raster ? GX_COLOR1A1 : GX_COLOR0A0);
            drawLitPanels();
            GXCopyDisp(xfb, GX_FALSE);
            if (!checkLitPanels(xfb, stages, raster)) return false;
        }
    }
    std::puts("GX opening modes: XF channels 1-2, spot/CLAMP, specular/NONE, register/vertex material, raster TEV stages 1-4");
    return true;
}

static bool testColorLighting(int (*start)(void *), void (*stop)(void *)) {
    OrreGuestWindow window{};
    if (!orre_guest_window_open(&window)) return false;
    const bool bound = orre_renderer_memory_acquire(&window);
    const bool renderer = bound && start(nullptr);
    bool result = renderer && GXInit(window.mem1 + 0x40000, 0x10000) && testColorWords(window) &&
        testRasterLighting(window);
    if (renderer) stop(nullptr);
    if (bound) result = orre_renderer_memory_release() && result;
    orre_guest_window_close(&window);
    return result;
}

extern "C" bool orre_xd_test_texture_objects(int (*start)(void *), void (*stop)(void *)) {
    return testTexture(start, stop, TextureFixture::Opaque) &&
        testTexture(start, stop, TextureFixture::ColorWritesDisabled) &&
        testTexture(start, stop, TextureFixture::Transparent) &&
        testTexture(start, stop, TextureFixture::WarningIntensity) &&
        testTexture(start, stop, TextureFixture::Uncached) && testColorLighting(start, stop);
}
