#include "renderer_namespace.h"
#include "guest_bridge.h"
#include "xd_bootstrap.h"
#include "xd_render_diagnostics.h"
#include "sms_gx/gx_pc.h"
#include <dolphin/gx.h>
#include <cstdio>
#include <cstdlib>

extern "C" {
#include "xd_pad.h"
void orre_context_switch(OrreRuntime *runtime, uint32_t address);
int32_t PADInit(void);
uint32_t PADRead(void *status);
void orre_xd_GXLoadPosMtxImm(const void *source, u32 index);
void sndStreamARAMUpdate(uint32_t stream, uint32_t offset1, uint32_t length1, uint32_t offset2, uint32_t length2);
}

namespace {
constexpr uint64_t Second = 1'000'000'000;
constexpr uint64_t MaximumGap = 2 * Second;
constexpr unsigned Period = 15, Duration = 90, Side = 64;
constexpr unsigned AudioValue = 256, StreamId = 7;
constexpr uint32_t AudioAddress = 0x80510000, StreamBuffer = 0x80511000;
constexpr GXColor Colors[] = {{0x60, 0xa0, 0x30, 0xff}, {0xb0, 0x40, 0x80, 0xff}};

struct Interval {
    unsigned retraces = 0, frames = 0, completed = 0, pressed = 0, released = 0, streamUpdates = 0;
    uint64_t deliveredSamples = 0;
};

struct Session {
    OrreGuestWindow memory{};
    OrreRuntime runtime{};
    OrreDispatchState dispatch{};
    OrreVideo *video = nullptr;
    bool ownsMemory = false, renderer = false, audioRunning = false;
    bool requireMetal = false, pressed = false, queuedWarning = true;
    const char *failure = nullptr;
    unsigned submitted = 0, lastRetrace = 0;
    uint64_t displayFrame = 0;
    uint64_t lastFrameAt = 0, lastPcmAt = 0;
    uint64_t largestFrameGap = 0, largestPcmGap = 0;
    void *buffers[2] = {};
    void *pending = nullptr;
    unsigned char *padStatus = nullptr, *stream = nullptr, *streamHeader = nullptr;
    Interval interval{};

    unsigned char *mem(uint32_t address, size_t length) {
        return static_cast<unsigned char *>(orre_guest_mem1(&memory, address, length));
    }
};

int takeWarning(void *context) {
    auto &s = *static_cast<Session *>(context);
    const bool queued = s.queuedWarning;
    s.queuedWarning = false;
    return queued;
}

void samplePad(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int) {
    const auto &s = *static_cast<Session *>(context);
    samples[0].connected = 1;
    samples[0].buttons = s.pressed ? ORRE_PAD_A : 0;
    samples[0].stick_x = s.pressed ? 21 : -21;
}

void submitPcm(void *context, const int16_t *samples, size_t frames) {
    auto &s = *static_cast<Session *>(context);
    if (frames != ORRE_AI_BLOCK || samples[0] != AudioValue || samples[frames * 2 - 1] != -int(AudioValue)) {
        s.failure = "DMAから受け取ったPCMが合成波形と一致しません。";
        return;
    }
    s.interval.deliveredSamples += frames * 2;
    const uint64_t now = orre_host_monotonic_ns(nullptr);
    const uint64_t gap = now - s.lastPcmAt;
    if (gap > s.largestPcmGap) s.largestPcmGap = gap;
    s.lastPcmAt = now;
}

void observeFrame(void *context, const OrreVideoFrame *frame) {
    auto &s = *static_cast<Session *>(context);
    if (frame->retrace != s.lastRetrace) ++s.interval.retraces;
    s.lastRetrace = frame->retrace;
    if (!s.pending || frame->yuyv != s.pending) return;

    int width = 0, height = 0;
    if (frame->black || frame->width != Side || frame->height != Side ||
        !GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) || width != Side || height != Side) {
        s.failure = "VIが選んだ画面バッファーの寸法または状態が一致しません。";
        return;
    }
    uint8_t rgba[Side * Side * 4];
    OrreXdRenderSummary summary{};
    if (!GXPC_ReadXFB(frame->yuyv, rgba, &width, &height) ||
        !orre_sms_gx_diagnostics_take(frame->yuyv, &summary) || !summary.displayed_xfb_exists ||
        summary.displayed_frame <= s.displayFrame || summary.sampled_frame != summary.displayed_frame ||
        summary.efb.nonblack != 32 * 32 || summary.copied_xfb.nonblack != 32 * 32 ||
        summary.displayed_xfb.nonblack != 32 * 32 || summary.events[ORRE_METAL_ERROR] ||
        (s.requireMetal && (!summary.events[ORRE_METAL_COMPLETE] || !summary.completed_draws ||
                           summary.completed_draw_through_frame != summary.displayed_frame))) {
        s.failure = "描画完了からVIまでの画素数またはフレーム番号が一致しません。";
        return;
    }
    const GXColor color = Colors[(s.submitted - 1) % 2];
    const uint8_t *center = rgba + (32 * Side + 32) * 4;
    if (std::abs(int(center[0]) - color.r) > 4 || std::abs(int(center[1]) - color.g) > 4 ||
        std::abs(int(center[2]) - color.b) > 4) {
        s.failure = "VIが選んだ画面バッファーの合成色が一致しません。";
        return;
    }
    s.displayFrame = summary.displayed_frame;
    s.pending = nullptr;
    const uint64_t now = orre_host_monotonic_ns(nullptr);
    const uint64_t gap = now - s.lastFrameAt;
    if (gap > s.largestFrameGap) s.largestFrameGap = gap;
    s.lastFrameAt = now;
    ++s.interval.frames;
    s.interval.completed += summary.completed_draws != 0;
}

bool prepare(Session &s) {
    unsigned char *mode = s.mem(0x80500000, 0x3c);
    void *queue = s.mem(0x80500040, 8);
    void *interrupt = s.mem(0x80500080, 0x300);
    void *current = s.mem(0x80500400, 0x300);
    unsigned char *matrix = s.mem(0x80500800, 48);
    void *fifo = s.mem(0x80520000, 0x10000);
    unsigned char *pcm = s.mem(AudioAddress, ORRE_AI_BLOCK * 4);
    s.padStatus = s.mem(0x80500840, ORRE_PAD_PORTS * 12);
    s.stream = s.mem(0x80457348, 0x68);  // 固定版のstreamInfo先頭に自作レコードを登録。
    s.streamHeader = s.mem(StreamBuffer, 4);
    s.buffers[0] = s.mem(0x80600000, Side * Side * 2);
    s.buffers[1] = s.mem(0x80700000, Side * Side * 2);
    const OrrePadBackend pad{&s, samplePad, nullptr, nullptr, nullptr};
    const OrreAudioOutput audio{&s, submitPcm, nullptr, nullptr, nullptr};
    if (!mode || !queue || !interrupt || !current || !matrix || !fifo || !pcm || !s.padStatus ||
        !s.stream || !s.streamHeader || !s.buffers[0] || !s.buffers[1] || !GXInit(fifo, 0x10000) ||
        !orre_dispatch_bind(&s.dispatch, &s.memory, nullptr, 0, nullptr) ||
        !orre_pad_bind(&s.runtime, &pad) || !orre_ai_bind(&s.runtime, &audio)) return false;
    s.video = orre_video_bind(&s.runtime, &s.dispatch, queue, interrupt, 0, observeFrame, &s, nullptr, 0);
    if (!s.video) return false;
    orre_context_switch(&s.runtime, 0x80500400);
    OSInit();
    PADInit();
    s.runtime.xd_diagnostic_mode = 1;
    s.runtime.xd_startup_context = &s;
    s.runtime.xd_take_warning_a = takeWarning;
    if (orre_xd_warning_buttons(0) != ORRE_PAD_A || orre_xd_warning_buttons(0) != 0) return false;

    orre_write_be32(mode + 4, Side << 16 | Side);
    orre_write_be32(mode + 8, Side << 16);
    orre_write_be32(mode + 0x0c, Side);
    orre_write_be32(mode + 0x10, Side << 16);
    VIInit();
    VIConfigure(mode);
    VISetBlack(0);

    for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i)
        orre_write_be32(pcm + i * 4, AudioValue << 16 | uint16_t(-int(AudioValue)));
    orre_write_be32(s.stream, UINT32_MAX);
    orre_write_be32(s.stream + 4, StreamId);
    s.stream[0x0c] = s.stream[0x0d] = 1;
    orre_write_be32(s.stream + 0x14, StreamBuffer);
    orre_write_be32(s.stream + 0x4c, UINT32_MAX);

    GXSetViewport(0, 0, Side, Side, 0, 1);
    GXSetScissor(16, 16, 32, 32);
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_NOOP);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_TRUE);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    float projection[4][4] = {{2.0f/Side,0,0,-1}, {0,-2.0f/Side,0,1}, {0,0,1.0f/30000,-1}, {0,0,0,1}};
    GXSetProjection(projection, GX_ORTHOGRAPHIC);
    for (unsigned i = 0; i < 12; ++i) orre_write_be32(matrix + 4*i, i % 5 == 0 ? 0x3f800000 : 0);
    orre_xd_GXLoadPosMtxImm(matrix, 27);
    GXSetCurrentMtx(27);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetDispCopySrc(0, 0, Side, Side);
    GXSetDispCopyDst(Side, Side);
    GXSetDispCopyYScale(1);
    GXSetCopyClear({0, 0, 0, 0}, 0xffffff);
    orre_sms_gx_diagnostics_enable(1);
    AIInit(nullptr);
    AIInitDMA(AudioAddress & ~ORRE_MEM1_BASE, ORRE_AI_BLOCK * 4);
    return true;
}

bool drawNext(Session &s) {
    const unsigned index = s.submitted % 2;
    s.pressed = index == 0;
    PADRead(s.padStatus);
    if (s.padStatus[0] != (s.pressed ? ORRE_PAD_A >> 8 : 0) || s.padStatus[1] || s.padStatus[10] ||
        int8_t(s.padStatus[2]) != (s.pressed ? 21 : -21)) {
        s.failure = "ゲストのPAD入力が押下、解放またはスティック値と一致しません。";
        return false;
    }
    if (s.pressed) ++s.interval.pressed;
    else ++s.interval.released;

    const uint8_t header = s.pressed ? 0x57 : 0x61;
    s.streamHeader[0] = header;
    sndStreamARAMUpdate(StreamId, 0, 0, 0, 0);
    if (s.stream[0x0f] != header) {
        s.failure = "ストリーム更新後のADPCMヘッダーが合成データと一致しません。";
        return false;
    }
    ++s.interval.streamUpdates;

    const GXColor c = Colors[index];
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition2f32(0, 0); GXColor4u8(c.r, c.g, c.b, c.a);
    GXPosition2f32(Side, 0); GXColor4u8(c.r, c.g, c.b, c.a);
    GXPosition2f32(Side, Side); GXColor4u8(c.r, c.g, c.b, c.a);
    GXPosition2f32(0, Side); GXColor4u8(c.r, c.g, c.b, c.a);
    GXEnd();
    s.pending = s.buffers[index];
    ++s.submitted;
    GXCopyDisp(s.pending, GX_TRUE);
    VISetNextFrameBuffer(s.pending);
    VIFlush();
    return true;
}

bool checkInterval(Session &s, unsigned second, uint64_t elapsed) {
    OrreAudioMetrics audio{};
    if (!orre_ai_take_metrics(&audio)) return false;
    const auto &i = s.interval;
    std::printf("ORRE_XD_SOAK %u秒枠 経過=%.3f 再走査=%u 映像=%u Metal完了=%u PCM=%llu 入力=%u/%u ADPCM=%u 映像の最長間隔=%.3f秒 PCMの最長間隔=%.3f秒\n",
        second, double(elapsed) / Second, i.retraces, i.frames, i.completed,
        static_cast<unsigned long long>(audio.samples), i.pressed, i.released, i.streamUpdates,
        double(s.largestFrameGap) / Second, double(s.largestPcmGap) / Second);
    std::fflush(stdout);
    // 連続動作は通知間隔で判定する。仮想Macの描画速度と音声スループットは別に計測する。
    const bool ok = i.retraces && i.frames && i.pressed && i.released &&
        i.streamUpdates == i.pressed + i.released && i.streamUpdates + 1 >= i.frames &&
        (!s.requireMetal || i.completed == i.frames) && audio.samples &&
        audio.samples == audio.nonzero && audio.samples == i.deliveredSamples && audio.peak == AudioValue;
    s.interval = {};
    return ok;
}

bool run(Session &s) {
    s.audioRunning = true;
    const uint64_t start = orre_host_monotonic_ns(nullptr);
    s.lastFrameAt = s.lastPcmAt = start;
    AIStartDMA();
    unsigned checkpoint = Period;
    unsigned nextDraw = 0;
    while (!s.failure) {
        if (!s.pending && s.lastRetrace >= nextDraw) {
            if (!drawNext(s)) return false;
            nextDraw = s.lastRetrace + 6;
        }
        if (!orre_runtime_wait(&s.runtime)) {
            s.failure = "実行基盤の待機で予定された通知を進められません。";
            return false;
        }
        const uint64_t now = orre_host_monotonic_ns(nullptr);
        if (s.largestFrameGap > MaximumGap || s.largestPcmGap > MaximumGap ||
            now - s.lastFrameAt > MaximumGap || now - s.lastPcmAt > MaximumGap) {
            s.failure = "映像またはPCMの通知が2秒を超えて途切れました。";
            return false;
        }
        const uint64_t elapsed = now - start;
        if (elapsed < checkpoint * Second) continue;
        if (s.failure) return false;
        if (!checkInterval(s, checkpoint, elapsed)) {
            s.failure = "15秒枠の映像、PCM、入力またはストリーム更新回数が合格条件を満たしません。";
            return false;
        }
        if (checkpoint == Duration) return true;
        checkpoint += Period;
    }
    return false;
}
}

extern "C" bool orre_xd_test_runtime_soak(int (*startRenderer)(void *), void (*stopRenderer)(void *), bool metal) {
    Session s;
    s.requireMetal = metal;
    OrreDiscBoot boot{};
    boot.arena_low = 0x80500000;
    boot.arena_high = 0x81700000;
    const bool bound = orre_guest_window_open(&s.memory) &&
        orre_runtime_bind(&s.runtime, &s.memory, &boot, orre_host_monotonic_ns, nullptr);
    s.ownsMemory = bound && orre_renderer_memory_acquire(&s.memory);
    s.renderer = s.ownsMemory && startRenderer(nullptr);
    bool ok = s.renderer && prepare(s) && run(s);
    if (s.audioRunning) AIStopDMA();
    if (s.video) ok = orre_video_shutdown(s.video) && ok;
    if (s.renderer) stopRenderer(nullptr);
    if (s.ownsMemory) ok = orre_renderer_memory_release() && ok;
    if (bound) ok = orre_runtime_unbind(&s.runtime) && ok;
    orre_guest_window_close(&s.memory);
    if (!ok) std::fputs(s.failure ? s.failure : "無ディスク試験の初期化または解放に失敗しました。", stderr);
    return ok;
}
