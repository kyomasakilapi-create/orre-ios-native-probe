#import <Foundation/Foundation.h>
#include "xd_bootstrap.h"
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <vector>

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

void verifyHandoff(void *context, const OrreVideoFrame *frame) {
    if (frame->black || !frame->yuyv || frame->width != 640 || frame->height != 480) return;
    int width = 0, height = 0;
    if (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) || width != 640 || height != 480) return;
    std::vector<uint8_t> pixels(static_cast<size_t>(width)*height*4);
    if (!GXPC_ReadXFB(frame->yuyv, pixels.data(), &width, &height)) return;
    const uint8_t *center = pixels.data() + 4*(width*(height/2)+width/2);
    auto &scans = *static_cast<unsigned *>(context);
    constexpr uint8_t expected[][3] = {
        {0, 0, 0}, {0x60, 0xa0, 0x30}, {0xb0, 0x40, 0x80}, {0x60, 0xa0, 0x30}, {0xb0, 0x40, 0x80},
    };
    if (scans == 5) return;
    for (unsigned channel = 0; channel < 3; ++channel)
        if (std::abs(int(center[channel]) - expected[scans][channel]) > 4) return;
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

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc == 2 && !std::strcmp(argv[1], "--host-check")) {
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            if (!orre_xd_boot_memory_selftest()) return 1;
            std::puts("ORRE_XD_START boot-memory-ready");
            if (!startRenderer(nullptr)) return 77;
            int haltCopied = orre_xd_boot_halt_copy_selftest();
            stopRenderer(nullptr);
            if (!haltCopied) return 1;
            std::puts("ORRE_XD_START halt-copy-ready");
            unsigned videoHandoff = 0;
            const OrreXdBootHost fixture{&videoHandoff, startRenderer, stopRenderer, verifyHandoff, nullptr, nullptr};
            if (!orre_xd_boot_fifo_selftest(&fixture)) return 1;
            std::puts("ORRE_XD_START guest-fifo-ready");
            if (videoHandoff != 5) {
                std::printf("ORRE_XD_START video-handoff-samples %u/5\n", videoHandoff);
                return 1;
            }
            std::puts("ORRE_XD_START video-handoff-ready");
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
        const OrreXdBootHost host{&state, startRenderer, stopRenderer, present, milestone, nullptr};
        bool returned = reader && orre_xd_boot_retail(reader, &host, error, sizeof error);
        if (reader) orre_disc_reader_close(reader);
        std::fclose(file);
        if (returned) std::fputs("原作の入口から戻りました。画面の確認条件には未到達です。\n", stderr);
        else std::fprintf(stderr, "%s\n", error);
        return 1;
    }
}
