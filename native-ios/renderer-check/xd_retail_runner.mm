#import <Foundation/Foundation.h>
#include "xd_bootstrap.h"
#include "xd_render_diagnostics.h"
#include "renderer_namespace.h"
#include "guest_bridge.h"
#include <dolphin/gx.h>
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <vector>

extern "C" {
void orre_xd_GXInitTexObj(GXTexObj *, void *, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, u8);
void orre_xd_GXInitTexObjCI(GXTexObj *, void *, u16, u16, GXCITexFmt, GXTexWrapMode, GXTexWrapMode, u8, u32);
void orre_xd_GXInitTexObjLOD(GXTexObj *, GXTexFilter, GXTexFilter, f32, f32, f32, GXBool, GXBool, GXAnisotropy);
void orre_xd_GXInitTexObjWrapMode(GXTexObj *, GXTexWrapMode, GXTexWrapMode);
void orre_xd_GXInitTexObjTlut(GXTexObj *, u32);
void orre_xd_GXInitTlutObj(GXTlutObj *, void *, GXTlutFmt, u16);
}

namespace {
int readAt(void *context, uint64_t offset, void *destination, size_t bytes) {
    auto *file = static_cast<FILE *>(context);
    return offset <= INT64_MAX && !fseeko(file, static_cast<off_t>(offset), SEEK_SET) &&
           std::fread(destination, 1, bytes, file) == bytes;
}

int startRenderer(void *) {
    if (!glmtl::init({})) return 0;
    GXPC_SetAutoPresent(0);
    if (GXPC_Init(glmtl::getProc, 1)) return 1;
    glmtl::shutdown();
    return 0;
}

void stopRenderer(void *) {
    GXPC_Shutdown();
    glmtl::shutdown();
}

void milestone(void *, OrreXdBootPhase phase) {
    static const char *const names[] = {"disc-verified", "services-ready", "constructors-done",
                                       "original-entered", "original-returned"};
    if (phase >= ORRE_XD_STARTUP_FIRST) std::printf("ORRE_XD_START checkpoint %u\n", static_cast<unsigned>(phase));
    else std::printf("ORRE_XD_START %s\n", names[phase]);
    std::fflush(stdout);
}

struct Observation {
    unsigned visible_frames = 0;
    std::vector<uint8_t> pixels;
};

struct DiagnosticsFixture {
    unsigned scans = 0, failures_logged = 0, copied_samples = 0;
    bool damaged = false, saw_black_copy = false, saw_color_copy = false;
};

void verifyFifoReport(void *context, const char *message) {
    auto &s = *static_cast<DiagnosticsFixture *>(context);
    ++s.failures_logged;
    s.damaged |= !std::strstr(message, "呼出し元") || std::strstr(message, "+0x0)") ||
        !std::strstr(message, "obj=804e1bc0 base=804e1b60") ||
        !std::strstr(message, s.failures_logged == 1 ? "要求rd=804e1b61" : "要求hi=33 lo=32");
    if (std::strstr(message, "継続不可")) {
        std::puts(message);
        std::fflush(stdout);
    }
}

void verifyHandoff(void *context, const OrreVideoFrame *frame) {
    if (frame->black || !frame->yuyv || frame->width != 640 || frame->height != 480) return;
    int width = 0, height = 0;
    if (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) || width != 640 || height != 480) return;
    std::vector<uint8_t> pixels(static_cast<size_t>(width)*height*4);
    if (!GXPC_ReadXFB(frame->yuyv, pixels.data(), &width, &height)) return;
    const uint8_t *center = pixels.data() + 4*(width*(height/2)+width/2);
    auto &fixture = *static_cast<DiagnosticsFixture *>(context);
    auto &scans = fixture.scans;
    constexpr uint8_t expected[][3] = {
        {0, 0, 0}, {0x60, 0xa0, 0x30}, {0xb0, 0x40, 0x80}, {0x60, 0xa0, 0x30}, {0xb0, 0x40, 0x80},
    };
    if (scans == 5) return;
    for (unsigned channel = 0; channel < 3; ++channel)
        if (std::abs(int(center[channel]) - expected[scans][channel]) > 4) return;
    OrreXdRenderSummary summary{};
    const bool measured = orre_sms_gx_diagnostics_take(frame->yuyv, &summary);
    const uint32_t viAddress = 0x80000000u + GXPC_PtrToPhys(frame->yuyv);
    fixture.damaged |= !measured || !summary.displayed_xfb_exists || frame->xfb_guest != viAddress ||
        summary.displayed_xfb.total != 640*480 ||
        (summary.displayed_xfb.nonblack > 0) != (scans != 0);
    if (summary.frames) {
        ++fixture.copied_samples;
        fixture.damaged |= !summary.efb.total || summary.width != 640 || summary.height != 480 ||
            summary.copied_xfb.total != 640*480 || summary.copies_without_destination ||
            (summary.sampled_xfb != 0x80600000 && summary.sampled_xfb != 0x80700000) ||
            (summary.efb.nonblack > 0) != (summary.copied_xfb.nonblack > 0);
        fixture.saw_black_copy |= summary.copied_xfb.nonblack == 0;
        fixture.saw_color_copy |= summary.copied_xfb.nonblack != 0;
    }
    ++scans;
}

bool verifyTextureObjects() {
    OrreGuestWindow window{};
    if (!orre_guest_window_open(&window)) return false;
    const bool bound = orre_renderer_memory_acquire(&window);
    const bool renderer = bound && startRenderer(nullptr);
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
    if (renderer) stopRenderer(nullptr);
    if (bound) result = orre_renderer_memory_release() && result;
    orre_guest_window_close(&window);
    return result;
}

void present(void *context, const OrreVideoFrame *frame) {
    if (frame->black || !frame->yuyv) return;
    auto &state = *static_cast<Observation *>(context);
    @autoreleasepool {
        if (!GXPC_PresentXFB(frame->yuyv, static_cast<int>(frame->width), static_cast<int>(frame->height))) return;
        int width = 0, height = 0;
        if (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) ||
            width <= 0 || height <= 0 || width > 2048 || height > 2048) return;
        state.pixels.resize(static_cast<size_t>(width) * height * 4);
        if (!GXPC_ReadXFB(frame->yuyv, state.pixels.data(), &width, &height)) return;
        for (size_t i = 0; i < state.pixels.size(); i += 4) {
            if (state.pixels[i] || state.pixels[i + 1] || state.pixels[i + 2]) {
                ++state.visible_frames;
                break;
            }
        }
    }
    if (state.visible_frames < 2) return;
    std::puts("ORRE_XD_START original-frames-observed");
    std::fflush(stdout);
    // 起動検証プロセスだけを終了し、実行中の原作の呼出しを巻き戻さない。
    std::_Exit(0);
}
}

namespace gx { [[noreturn]] void fatal(const char *format, ...); }

extern "C" void orre_xd_test_renderer_failure(void) {
    gx::fatal("合成の頂点形式を拒否 (%u)", 7u);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc == 2 && (!std::strcmp(argv[1], "--host-reject-fifo") ||
                          !std::strcmp(argv[1], "--host-reject-fifo-disabled") ||
                          !std::strcmp(argv[1], "--host-reject-renderer"))) {
            DiagnosticsFixture state;
            const int scenario = !std::strcmp(argv[1], "--host-reject-fifo") ? 1 :
                (!std::strcmp(argv[1], "--host-reject-fifo-disabled") ? 2 : 3);
            const OrreXdBootHost fixture{&state, startRenderer, stopRenderer, nullptr, nullptr,
                verifyFifoReport, scenario != 2, nullptr};
            return orre_xd_boot_fifo_selftest(&fixture, scenario) ? 0 : 1;
        }
        if (argc == 2 && !std::strcmp(argv[1], "--host-check")) {
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            if (!orre_xd_boot_memory_selftest()) return 1;
            std::puts("ORRE_XD_START boot-memory-ready");
            if (!startRenderer(nullptr)) return 77;
            int haltCopied = orre_xd_boot_halt_copy_selftest();
            stopRenderer(nullptr);
            if (!haltCopied) return 1;
            std::puts("ORRE_XD_START halt-copy-ready");
            DiagnosticsFixture videoHandoff;
            const OrreXdBootHost fixture{&videoHandoff, startRenderer, stopRenderer, verifyHandoff, nullptr,
                verifyFifoReport, 1, nullptr};
            if (!orre_xd_boot_fifo_selftest(&fixture, 0)) return 1;
            std::puts("ORRE_XD_START guest-fifo-ready");
            if (videoHandoff.scans != 5 || videoHandoff.damaged || videoHandoff.copied_samples < 2 ||
                !videoHandoff.saw_black_copy || !videoHandoff.saw_color_copy || videoHandoff.failures_logged != 10) {
                std::printf("ORRE_XD_START video-handoff-samples %u/5 copies=%u black=%d color=%d reports=%u damaged=%d\n",
                    videoHandoff.scans, videoHandoff.copied_samples, videoHandoff.saw_black_copy,
                    videoHandoff.saw_color_copy, videoHandoff.failures_logged, videoHandoff.damaged);
                return 1;
            }
            std::puts("ORRE_XD_START video-handoff-ready");
            std::puts("ORRE_XD_START pixel-diagnostics-ready");
            if (!verifyTextureObjects()) return 1;
            std::puts("ORRE_XD_START guest-texture-ready");
            if (!orre_xd_boot_perf_sync_selftest()) return 1;
            std::puts("ORRE_XD_START perf-sync-ready");
            if (!orre_xd_boot_material_selftest()) return 1;
            std::puts("ORRE_XD_START material-class-ready");
            if (!orre_xd_boot_warning_fade_selftest()) return 1;
            if (!orre_xd_boot_audio_selftest()) return 1;
            std::puts("ORRE_XD_START audio-dma-ready");
            std::puts("ORRE_XD_START headless-metal-ready");
            return 0;
        }
        if (argc != 2) {
            std::fputs("OrreRetailStart <所有する固定版ディスクのISOまたはRVZ>\n", stderr);
            return 2;
        }
        FILE *file = std::fopen(argv[1], "rb");
        struct stat info{};
        if (!file || fstat(fileno(file), &info) || !S_ISREG(info.st_mode) || info.st_size <= 0) {
            if (file) std::fclose(file);
            std::fputs("原作ディスクを読み取り専用で開けません。\n", stderr);
            return 2;
        }
        char error[512] = {};
        OrreDiscReader *reader = orre_disc_reader_open(readAt, file, static_cast<uint64_t>(info.st_size), error, sizeof error);
        Observation state;
        const OrreXdBootHost host{&state, startRenderer, stopRenderer, present, milestone, nullptr, 0, nullptr};
        bool returned = reader && orre_xd_boot_retail(reader, &host, error, sizeof error);
        if (reader) orre_disc_reader_close(reader);
        std::fclose(file);
        if (returned) std::fputs("原作の入口から戻りました。画面の確認条件には未到達です。\n", stderr);
        else std::fprintf(stderr, "%s\n", error);
        return 1;
    }
}
