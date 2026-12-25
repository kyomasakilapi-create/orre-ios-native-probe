#include "colosseum_draw_done.h"
#include <cstdlib>
#include <cstring>
#include <deque>

extern "C" {
#include "os_context.h"
void orre_sms_GXObserveDrawDoneGC6E01(void (*observer)(void));
void orre_sms_GXObserveDrawSyncGC6E01(void (*observer)(uint16_t));
void orre_sms_GXIssueDrawDoneGC6E01(void);
void orre_sms_GXIssueDrawSyncGC6E01(uint16_t token);
void *orre_sms_GXCreateDrawFenceGC6E01(void);
int orre_sms_GXPollDrawFenceGC6E01(void *fence);
void orre_sms_GXDestroyDrawFenceGC6E01(void *fence);
int orre_sms_fifo_recording(void);
void orre_sms_GXFlush(void);
}

namespace {
constexpr uint32_t hsdCallback = UINT32_C(0x801bfcb0);
constexpr uint32_t gappSyncCallback = UINT32_C(0x80101b34);
constexpr uint64_t pollInterval = 40500; // ゲストのタイムベースで1ms。

struct Fence {
    void *handle;
    uint64_t sequence;
    uint16_t token;
};

struct DrawDone {
    OrreRuntime *runtime = nullptr;
    const OrreDispatchState *dispatch = nullptr;
    uint64_t generation = 0;
    uint32_t interruptContext = 0;
    OrreNativeFunction callback = nullptr;
    OrreNativeFunction syncCallback = nullptr;
    uint64_t issued = 0;
    uint64_t consumed = 0;
    uint64_t completed = 0;
    uint64_t nextPoll = UINT64_MAX;
    bool failed = false;
    std::deque<Fence> fences;
};
DrawDone drawDone;

bool active(const DrawDone &state) {
    return state.runtime && state.runtime == orre_runtime_current() &&
           state.generation == state.runtime->generation && state.dispatch == orre_dispatch_current();
}

void reportFailure(const char *message) {
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime && runtime->xd_startup_call_failure) orre_xd_startup_call_failure(message);
    else orre_xd_startup_diagnostic(message);
}

[[noreturn]] void rejected(const char *message) {
    reportFailure(message);
    std::abort();
}

void discardFences(DrawDone &state) {
    for (const auto &fence : state.fences) orre_sms_GXDestroyDrawFenceGC6E01(fence.handle);
    state.fences.clear();
    state.nextPoll = UINT64_MAX;
}

void fail(DrawDone &state, const char *message) {
    state.failed = true;
    discardFences(state);
    reportFailure(message);
}

bool enqueueFence(DrawDone &state, uint64_t sequence, uint16_t token) {
    void *fence = orre_sms_GXCreateDrawFenceGC6E01();
    if (!fence) {
        fail(state, "GC6E01の描画完了フェンスを作成できませんでした。");
        return false;
    }
    if (state.fences.empty()) state.nextPoll = orre_runtime_ticks(state.runtime);
    state.fences.push_back({fence, sequence, token});
    return true;
}

void consume() {
    DrawDone &state = drawDone;
    if (!active(state) || state.failed) return;
    if (state.consumed == state.issued) {
        fail(state, "GC6E01のFIFOが未発行の描画完了命令を消費しました。");
        return;
    }
    if (enqueueFence(state, state.consumed + 1, 0)) ++state.consumed;
}

void consumeSync(uint16_t token) {
    DrawDone &state = drawDone;
    if (active(state) && !state.failed && state.syncCallback) enqueueFence(state, 0, token);
}

uint64_t deadline(void *context) {
    return static_cast<DrawDone *>(context)->nextPoll;
}

bool notify(DrawDone &state, const Fence &fence) {
    const auto callback = fence.sequence ? state.callback : state.syncCallback;
    if (!callback) return true;
    uint32_t previousAddress = 0;
    void *previous = OSGetCurrentContext();
    if (!previous || !orre_guest_logical(state.runtime->window, previous, &previousAddress) ||
        (uint64_t(previousAddress) < uint64_t(state.interruptContext) + ORRE_CONTEXT_SIZE &&
         uint64_t(state.interruptContext) < uint64_t(previousAddress) + ORRE_CONTEXT_SIZE)) return false;
    void *interrupt = orre_guest_pointer(state.runtime->window, state.interruptContext, ORRE_CONTEXT_SIZE);
    if (!interrupt) return false;
    std::memset(interrupt, 0, ORRE_CONTEXT_SIZE);
    OSSetCurrentContext(interrupt);
    if (fence.sequence) callback();
    else reinterpret_cast<void (*)(uint32_t)>(callback)(fence.token);
    state.runtime->interrupts = 0;
    OSClearContext(interrupt);
    orre_context_switch(state.runtime, previousAddress);
    return true;
}

size_t poll(void *context, uint64_t now) {
    auto &state = *static_cast<DrawDone *>(context);
    if (!active(state) || now < state.nextPoll) return 0;
    size_t completed = 0;
    size_t budget = state.fences.size();
    while (budget-- && !state.fences.empty()) {
        const auto fence = state.fences.front();
        const int status = orre_sms_GXPollDrawFenceGC6E01(fence.handle);
        if (status < 0) {
            fail(state, "GC6E01の描画完了フェンスがGPUの失敗を返しました。");
            return completed;
        }
        if (!status) break;
        orre_sms_GXDestroyDrawFenceGC6E01(fence.handle);
        state.fences.pop_front();
        if (fence.sequence) ++state.completed;
        if (!notify(state, fence)) {
            if (fence.sequence) --state.completed;
            fail(state, "GC6E01の描画完了通知用OSコンテキストを利用できません。");
            return completed;
        }
        ++completed;
    }
    state.nextPoll = state.fences.empty() ? UINT64_MAX : now + pollInterval;
    return completed;
}
}

extern "C" int orre_gc6e01_draw_done_bind(OrreRuntime *runtime, const OrreDispatchState *dispatch,
                                         void *interruptContext) {
    uint32_t logical = 0;
    if (drawDone.runtime || !runtime || runtime != orre_runtime_current() || !dispatch ||
        dispatch != orre_dispatch_current() || dispatch->window != runtime->window ||
        dispatch->generation != runtime->generation || !interruptContext ||
        !orre_guest_checked(runtime->window, interruptContext, ORRE_CONTEXT_SIZE, &logical)) return 0;
    const OrreRuntimeSource source{&drawDone, deadline, poll};
    if (!orre_runtime_add_source(runtime, &source)) return 0;
    drawDone.runtime = runtime;
    drawDone.dispatch = dispatch;
    drawDone.generation = runtime->generation;
    drawDone.interruptContext = logical;
    orre_sms_GXObserveDrawDoneGC6E01(consume);
    orre_sms_GXObserveDrawSyncGC6E01(consumeSync);
    return 1;
}

extern "C" int orre_gc6e01_draw_done_unbind(OrreRuntime *runtime) {
    if (!active(drawDone) || drawDone.runtime != runtime || !orre_runtime_remove_source(runtime, &drawDone)) return 0;
    orre_sms_GXObserveDrawDoneGC6E01(nullptr);
    orre_sms_GXObserveDrawSyncGC6E01(nullptr);
    discardFences(drawDone);
    drawDone = DrawDone{};
    return 1;
}

extern "C" int orre_gc6e01_draw_done_callback(const void *guestCallback) {
    if (!active(drawDone)) return 0;
    if (!guestCallback) {
        drawDone.callback = nullptr;
        return 1;
    }
    uint32_t address = 0;
    if (!orre_guest_logical(drawDone.runtime->window, guestCallback, &address) || address != hsdCallback) return 0;
    const auto callback = orre_dispatch_lookup_callback(drawDone.dispatch, address);
    if (!callback) return 0;
    drawDone.callback = callback;
    return 1;
}

extern "C" uint64_t orre_gc6e01_draw_done_issue(void) {
    if (!active(drawDone) || drawDone.failed || drawDone.issued == UINT64_MAX) return 0;
    const uint64_t sequence = ++drawDone.issued;
    orre_sms_GXIssueDrawDoneGC6E01();
    return sequence;
}

extern "C" int orre_gc6e01_draw_done_status(uint64_t sequence) {
    if (!active(drawDone) || !sequence || sequence > drawDone.issued) return -1;
    if (sequence <= drawDone.completed) return 1;
    return drawDone.failed ? -1 : 0;
}

extern "C" void orre_gc6e01_GXSetDrawDoneCallback(void *guestCallback) {
    if (!orre_gc6e01_draw_done_callback(guestCallback))
        rejected("GC6E01のGX描画完了コールバックが固定版と一致しません。");
}

extern "C" void orre_gc6e01_GXSetDrawDone(void) {
    // 固定版はGXInitの共有FIFOを使用する。リスト記録中はGX完了待ちに入れない。
    if (!active(drawDone) || orre_sms_fifo_recording())
        rejected("GC6E01のGXSetDrawDoneが実行中のFIFOに接続されていません。");
    const auto sequence = orre_gc6e01_draw_done_issue();
    if (!sequence || drawDone.consumed < sequence)
        rejected("GC6E01のGXSetDrawDoneをGPUへ渡せませんでした。");
    orre_sms_GXFlush();
}

extern "C" void orre_gc6e01_GXWaitDrawDone(void) {
    if (!active(drawDone) || drawDone.runtime->polling)
        rejected("GC6E01のGXWaitDrawDoneの実行文脈が不正です。");
    const auto sequence = drawDone.issued;
    if (!sequence) return;
    int status;
    while (!(status = orre_gc6e01_draw_done_status(sequence))) {
        if (drawDone.consumed < sequence || !orre_runtime_wait(drawDone.runtime))
            rejected("GC6E01のGX描画完了を待機できません。");
    }
    if (status < 0) rejected("GC6E01のGX描画が完了しませんでした。");
}

extern "C" void orre_gc6e01_GXDrawDone(void) {
    orre_gc6e01_GXSetDrawDone();
    orre_gc6e01_GXWaitDrawDone();
}

extern "C" void *orre_gc6e01_GXSetDrawSyncCallback(void *guestCallback) {
    if (!active(drawDone))
        rejected("GC6E01のGX同期通知がゲスト実行セッションに接続されていません。");
    OrreNativeFunction callback = nullptr;
    if (guestCallback) {
        uint32_t address = 0;
        const auto *window = drawDone.runtime->window;
        if (!orre_guest_logical(window, guestCallback, &address) || address != gappSyncCallback)
            rejected("GC6E01のGX同期コールバックが固定版と一致しません。");
        const char *abi = orre_dispatch_word_signature(address);
        callback = orre_dispatch_lookup(drawDone.dispatch, address);
        if (!abi || std::strcmp(abi, "vi") || !callback)
            rejected("GC6E01のGX同期コールバックのABIが一致しません。");
    }
    void *previous = drawDone.syncCallback
        ? reinterpret_cast<void *>(orre_guest_base + gappSyncCallback) : nullptr;
    drawDone.syncCallback = callback;
    return previous;
}

extern "C" void orre_gc6e01_GXSetDrawSync(uint32_t token) {
    if (!active(drawDone) || drawDone.failed || token > UINT16_MAX || orre_sms_fifo_recording())
        rejected("GC6E01のGX同期命令を実行中のFIFOへ送れませんでした。");
    orre_sms_GXIssueDrawSyncGC6E01(static_cast<uint16_t>(token));
    orre_sms_GXFlush();
}
