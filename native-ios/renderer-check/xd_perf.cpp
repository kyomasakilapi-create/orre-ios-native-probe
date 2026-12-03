extern "C" {
#include "runtime_core.h"
}
#include "extension_overlay.h"
#include "sms_gx/gx_pc.h"
#include <cmath>
#include <cstdio>

void GSgfxGPUSetDrawSyncCallback(void (*callback)(uint16_t));

namespace {
constexpr double ticksPerMillisecond = 40500.0;
struct PerfState {
    uint64_t generation;
    uint64_t frameStart;
    uint64_t drawStart;
    uint64_t drawTicks;
    double samplingPeriod;
    uint64_t lastSample;
    uint64_t frameTicks;
    uint64_t sampledDrawTicks;
    GXPCStats gx;
    bool active;
    bool showGx;
};
PerfState perf{};

OrreRuntime *runtime() {
    OrreRuntime *current = orre_runtime_current();
    return current && current->generation == perf.generation ? current : nullptr;
}

void finishDraw(uint64_t now) {
    if (!perf.drawStart) return;
    perf.drawTicks += now - perf.drawStart;
    perf.drawStart = 0;
}
}

extern "C" void PERFInit(uint32_t, uint32_t, uint32_t, void *, void *, void *) {
    perf = {};
    if (OrreRuntime *current = orre_runtime_current()) perf.generation = current->generation;
}

extern "C" void PERFStartFrame(void) {
    if (OrreRuntime *current = runtime()) {
        perf.frameStart = orre_runtime_ticks(current);
        perf.drawStart = perf.drawTicks = 0;
        perf.active = true;
    }
}

extern "C" void PERFPreDraw(void) {
    if (OrreRuntime *current = runtime(); current && perf.active && !perf.drawStart)
        perf.drawStart = orre_runtime_ticks(current);
}

extern "C" void PERFPostDraw(void) {
    if (OrreRuntime *current = runtime(); current && perf.active)
        finishDraw(orre_runtime_ticks(current));
}

extern "C" void PERFEndFrame(void) {
    OrreRuntime *current = runtime();
    if (!current || !perf.active) return;
    const uint64_t now = orre_runtime_ticks(current);
    finishDraw(now);
    perf.active = false;
    if (perf.lastSample && static_cast<double>(now - perf.lastSample) < perf.samplingPeriod) return;
    perf.lastSample = now;
    perf.frameTicks = now - perf.frameStart;
    perf.sampledDrawTicks = perf.drawTicks;
    GXPC_GetLastFrameStats(&perf.gx);
}

extern "C" void PERFStartAutoSampling(float milliseconds) {
    perf.samplingPeriod = std::isfinite(milliseconds) && milliseconds > 0 ? milliseconds * ticksPerMillisecond : 0;
}

extern "C" void PERFStopAutoSampling(void) {
    perf.samplingPeriod = 0;
}

extern "C" void PERFSetDrawBWBarKey(uint32_t enabled) {
    perf.showGx = enabled != 0;
}

extern "C" void PERFSetDrawSyncCallback(void (*callback)(uint16_t)) {
    // 描画計測はホストの時刻を使うため、GXの完了トークンは既存の原作GPU経路に渡す。
    GSgfxGPUSetDrawSyncCallback(callback);
}

extern "C" void PERFDumpScreen(void) {
    if (!runtime() || !perf.lastSample) return;
    char text[192];
    size_t used = static_cast<size_t>(std::snprintf(text, sizeof text, "CPU %.2f ms / draw %.2f ms",
                                                    perf.frameTicks / ticksPerMillisecond,
                                                    perf.sampledDrawTicks / ticksPerMillisecond));
    if (perf.showGx && used < sizeof text) {
        std::snprintf(text + used, sizeof text - used, "\nGX %u draws / %u verts\n%u textures / %u EFB copies",
                      perf.gx.draws, perf.gx.vertices, perf.gx.textureUploads, perf.gx.efbCopies);
    }
    GXPC_ExtOverlaySet(ORRE_OVERLAY_BOARD, text);
}
