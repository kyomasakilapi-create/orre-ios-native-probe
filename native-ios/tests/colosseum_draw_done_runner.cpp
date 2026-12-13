#include "colosseum_draw_done.h"
#include <cassert>

extern "C" {
#include "os_context.h"
void orre_gc6e01_GXSetDrawDoneCallback(void *);
void orre_gc6e01_GXSetDrawDone(void);
void orre_gc6e01_GXWaitDrawDone(void);
void orre_gc6e01_GXDrawDone(void);
void *orre_gc6e01_GXSetDrawSyncCallback(void *);
void orre_gc6e01_GXSetDrawSync(uint32_t);
}

namespace {
constexpr uint32_t callbackAddress = 0x801bfcb0;
constexpr uint32_t syncAddress = 0x80101b34;
struct Fence {
    int status;
    bool destroyed;
};
Fence fences[8]{};
size_t allocated, notifications, commands, diagnostics;
uint32_t syncToken;
bool synchronous;
void (*consumeCommand)(void);
void (*consumeToken)(uint16_t);
void *interruptContext;

void completed() {
    ++notifications;
    assert(orre_runtime_current()->interrupts == 0);
    assert(OSGetCurrentContext() == interruptContext);
    assert(orre_runtime_poll(orre_runtime_current()) == 0);
}
void synced(uint32_t token) {
    assert(orre_runtime_current()->interrupts == 0);
    assert(OSGetCurrentContext() == interruptContext);
    syncToken = token;
}
uint64_t clock(void *context) { return *static_cast<uint64_t *>(context); }
void advanceClock(void *context, uint64_t nanoseconds) {
    assert(nanoseconds == 1000000);
    *static_cast<uint64_t *>(context) += nanoseconds;
}
void diagnostic(void *, const char *) { ++diagnostics; }
}

extern "C" void orre_sms_GXObserveDrawDoneGC6E01(void (*observer)(void)) { consumeCommand = observer; }
extern "C" void orre_sms_GXObserveDrawSyncGC6E01(void (*observer)(uint16_t)) { consumeToken = observer; }
extern "C" void orre_host_wait_ns(void *, uint64_t) { assert(false); }
extern "C" void orre_sms_GXIssueDrawDoneGC6E01(void) {
    ++commands;
    if (synchronous) {
        consumeCommand();
        fences[allocated - 1].status = 1;
    }
}
extern "C" void orre_sms_GXIssueDrawSyncGC6E01(uint16_t token) { consumeToken(token); }
extern "C" int orre_sms_fifo_recording(void) { return 0; }
extern "C" void orre_sms_GXFlush(void) {}
extern "C" void *orre_sms_GXCreateDrawFenceGC6E01(void) {
    assert(allocated < sizeof fences / sizeof *fences);
    return &fences[allocated++];
}
extern "C" int orre_sms_GXPollDrawFenceGC6E01(void *fence) {
    auto *entry = static_cast<Fence *>(fence);
    assert(!entry->destroyed);
    return entry->status;
}
extern "C" void orre_sms_GXDestroyDrawFenceGC6E01(void *fence) {
    auto *entry = static_cast<Fence *>(fence);
    assert(!entry->destroyed);
    entry->destroyed = true;
}

int main() {
    OrreGuestWindow window{};
    OrreRuntime runtime{};
    OrreDispatchState dispatch{};
    OrreDiscBoot boot{};
    boot.arena_low = 0x80500000;
    boot.arena_high = 0x81700000;
    const OrreFunctionEntry functions[] = {
        {syncAddress, reinterpret_cast<OrreNativeFunction>(synced), "fn_80101B34", nullptr, "vi"},
        {callbackAddress, completed, "HSD_VIGXDrawDoneCB", "", "v"},
    };
    uint64_t now = 0;

    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, clock, &now));
    assert(orre_runtime_set_wait(&runtime, advanceClock, &now));
    runtime.xd_startup_diagnostic = diagnostic;
    assert(orre_dispatch_bind(&dispatch, &window, functions, 2, nullptr));
    interruptContext = orre_guest_pointer(&window, 0x80500100, ORRE_CONTEXT_SIZE);
    void *gameContext = orre_guest_pointer(&window, 0x80500500, ORRE_CONTEXT_SIZE);
    OSSetCurrentContext(gameContext);
    assert(!orre_gc6e01_draw_done_bind(&runtime, &dispatch, interruptContext));
    assert(orre_dispatch_claim_current(&dispatch));
    assert(orre_gc6e01_draw_done_bind(&runtime, &dispatch, interruptContext));
    assert(!orre_gc6e01_draw_done_bind(&runtime, &dispatch, interruptContext));
    assert(!orre_runtime_unbind(&runtime));
    assert(!orre_gc6e01_draw_done_callback(reinterpret_cast<void *>(uintptr_t(callbackAddress + 4))));
    assert(orre_gc6e01_draw_done_callback(reinterpret_cast<void *>(uintptr_t(callbackAddress))));

    const auto first = orre_gc6e01_draw_done_issue();
    const auto second = orre_gc6e01_draw_done_issue();
    assert(first == 1 && second == 2 && commands == 2);
    assert(orre_runtime_poll(&runtime) == 0 && allocated == 0 && notifications == 0);
    assert(orre_gc6e01_draw_done_status(first) == 0);

    consumeCommand();
    consumeCommand();
    assert(allocated == 2 && notifications == 0);
    fences[1].status = 1; // 後着フェンスだけを先に完了させても通知順序を守る。
    assert(orre_runtime_poll(&runtime) == 0 && notifications == 0);
    fences[0].status = 1;
    assert(OSDisableInterrupts());
    assert(orre_runtime_poll(&runtime) == 0);
    assert(orre_runtime_wait(&runtime) && !runtime.interrupts);
    OSRestoreInterrupts(1);
    assert(notifications == 2 && OSGetCurrentContext() == gameContext);
    assert(fences[0].destroyed && fences[1].destroyed);
    assert(orre_gc6e01_draw_done_status(first) == 1 && orre_gc6e01_draw_done_status(second) == 1);

    const auto failed = orre_gc6e01_draw_done_issue();
    const auto later = orre_gc6e01_draw_done_issue();
    consumeCommand();
    consumeCommand();
    fences[2].status = -1;
    fences[3].status = 1;
    assert(orre_runtime_poll(&runtime) == 0 && notifications == 2);
    assert(diagnostics == 1 && fences[2].destroyed && fences[3].destroyed);
    assert(orre_gc6e01_draw_done_status(failed) == -1 && orre_gc6e01_draw_done_status(later) == -1);
    assert(orre_gc6e01_draw_done_status(second) == 1 && orre_gc6e01_draw_done_issue() == 0);
    assert(orre_gc6e01_draw_done_unbind(&runtime));
    assert(!consumeCommand && orre_gc6e01_draw_done_status(second) == -1);
    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));

    assert(orre_runtime_bind(&runtime, &window, &boot, clock, &now));
    assert(orre_runtime_set_wait(&runtime, advanceClock, &now));
    assert(orre_dispatch_claim_current(&dispatch));
    assert(orre_gc6e01_draw_done_bind(&runtime, &dispatch, interruptContext));
    assert(orre_gc6e01_draw_done_issue() == 1);
    consumeCommand();
    assert(allocated == 5 && !fences[4].destroyed);
    assert(orre_gc6e01_draw_done_unbind(&runtime) && fences[4].destroyed);
    assert(!consumeCommand && notifications == 2);
    assert(orre_gc6e01_draw_done_bind(&runtime, &dispatch, interruptContext));
    orre_gc6e01_GXWaitDrawDone();
    assert(notifications == 2);
    orre_gc6e01_GXSetDrawDoneCallback(reinterpret_cast<void *>(uintptr_t(callbackAddress)));
    synchronous = true;
    orre_gc6e01_GXDrawDone();
    assert(notifications == 3 && fences[5].destroyed);
    auto *syncPointer = reinterpret_cast<void *>(orre_guest_base + syncAddress);
    assert(!orre_gc6e01_GXSetDrawSyncCallback(syncPointer));
    assert(orre_gc6e01_GXSetDrawSyncCallback(syncPointer) == syncPointer);
    orre_gc6e01_GXSetDrawSync(3);
    orre_gc6e01_GXSetDrawDone();
    assert(!orre_runtime_poll(&runtime) && !syncToken && notifications == 3);
    fences[6].status = 1;
    orre_gc6e01_GXWaitDrawDone();
    assert(syncToken == 3 && notifications == 4 && fences[6].destroyed && fences[7].destroyed);
    assert(orre_gc6e01_GXSetDrawSyncCallback(nullptr) == syncPointer);
    assert(orre_gc6e01_draw_done_unbind(&runtime));
    assert(!consumeToken);
    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}
