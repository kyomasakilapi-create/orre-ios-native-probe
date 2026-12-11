#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "xd_bootstrap.h"
#include "xd_render_diagnostics.h"
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <vector>

extern "C" bool orre_xd_test_texture_objects(int (*start)(void *), void (*stop)(void *));
extern "C" bool orre_xd_test_runtime_soak(int (*start)(void *), void (*stop)(void *), bool metal);
namespace glmtl {
id<MTLCommandBuffer> mainCmd();
void beforeSubmit();
void endMainBlit();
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

struct MetalWaitGate {
    id<MTLSharedEvent> event;
    id<MTLCommandBuffer> buffer;
    bool resumed;
};

int holdMetalWait(void *context) {
    auto *gate = static_cast<MetalWaitGate *>(context);
    // Metal encodes a shared-event wait between encoders, like a submission boundary.
    glmtl::beforeSubmit();
    glmtl::endMainBlit();
    gate->buffer = glmtl::mainCmd();
    gate->event = [gate->buffer.device newSharedEvent];
    if (!gate->event) return 0;
    [gate->buffer encodeWaitForEvent:gate->event value:1];
    return 1;
}

void resumeMetalWait(void *context) {
    auto *gate = static_cast<MetalWaitGate *>(context);
    if (gate->resumed || gate->buffer.status < MTLCommandBufferStatusCommitted) return;
    gate->event.signaledValue = 1;
    gate->resumed = true;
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
        if (argc == 2 && !std::strcmp(argv[1], "--host-metal-fifo-wait")) {
            MetalWaitGate gate{};
            const OrreXdBootHost fixture{&gate, startRenderer, stopRenderer};
            if (!orre_xd_boot_fifo_wait_selftest(&fixture, holdMetalWait, resumeMetalWait) || !gate.resumed) return 1;
            std::puts("ORRE_XD_START masked-breakpoint-metal-wait-with-pcm-ready");
            return 0;
        }
        if (argc == 2 && !std::strcmp(argv[1], "--host-soak")) {
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            if (!orre_xd_test_runtime_soak(startRenderer, stopRenderer, true)) return 1;
            std::puts("ORRE_XD_START runtime-soak-90s-ready");
            return 0;
        }
        if (argc == 2 && (!std::strcmp(argv[1], "--host-reject-fifo") ||
                          !std::strcmp(argv[1], "--host-reject-fifo-disabled") ||
                          !std::strcmp(argv[1], "--host-reject-renderer"))) {
            DiagnosticsFixture state;
            const int scenario = !std::strcmp(argv[1], "--host-reject-fifo") ? 1 :
                (!std::strcmp(argv[1], "--host-reject-fifo-disabled") ? 2 : 3);
            const OrreXdBootHost fixture{&state, startRenderer, stopRenderer, nullptr, nullptr,
                verifyFifoReport, scenario != 2, nullptr, 0, nullptr, nullptr};
            return orre_xd_boot_fifo_selftest(&fixture, scenario) ? 0 : 1;
        }
        if (argc == 2 && !std::strcmp(argv[1], "--host-check")) {
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            if (!orre_xd_boot_memory_selftest()) return 1;
            std::puts("ORRE_XD_START boot-memory-ready");
            if (!orre_xd_boot_pad_selftest()) return 1;
            std::puts("ORRE_XD_START pad-input-ready");
            if (!orre_xd_boot_stream_selftest()) return 1;
            std::puts("ORRE_XD_START stream-predictor-ready");
            if (!startRenderer(nullptr)) return 77;
            int haltCopied = orre_xd_boot_halt_copy_selftest();
            stopRenderer(nullptr);
            if (!haltCopied) return 1;
            std::puts("ORRE_XD_START halt-copy-ready");
            DiagnosticsFixture videoHandoff;
            const OrreXdBootHost fixture{&videoHandoff, startRenderer, stopRenderer, verifyHandoff, nullptr,
                verifyFifoReport, 1, nullptr, 0, nullptr, nullptr};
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
            if (!orre_xd_test_texture_objects(startRenderer, stopRenderer)) return 1;
            std::puts("ORRE_XD_START guest-texture-ready");
            std::puts("ORRE_XD_START textured-2d-fifo-metal-vi-ready");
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
        const OrreXdBootHost host{&state, startRenderer, stopRenderer, present, milestone, nullptr, 0, nullptr, 0, nullptr, nullptr};
        bool returned = reader && orre_xd_boot_retail(reader, &host, error, sizeof error);
        if (reader) orre_disc_reader_close(reader);
        std::fclose(file);
        if (returned) std::fputs("原作の入口から戻りました。画面の確認条件には未到達です。\n", stderr);
        else std::fprintf(stderr, "%s\n", error);
        return 1;
    }
}
