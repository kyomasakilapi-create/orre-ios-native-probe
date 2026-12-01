#include "runtime_core.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

void LCEnable(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !orre_guest_enable_locked_cache(runtime->window)) abort();
}

uint32_t LCStoreData(void *destination, const void *source, uint32_t size) {
    if (!size) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    const void *src = orre_guest_checked(runtime->window, source, size, NULL);
    void *dst = orre_guest_checked(runtime->window, destination, size, NULL);
    // 固定版と同じく、転送元と転送先はゲスト窓内のアドレスとして扱う。
    if (!src || !dst || !runtime->window->locked_cache) abort();
    memmove(dst, src, size);
    // SDKと同じく、一つの転送コマンドで最大4KiBを扱う。
    return size / 4096 + (size % 4096 != 0);
}

uint32_t LCQueueLength(void) {
    // 転送は呼び出しの中で完了する。
    return 0;
}

void LCQueueWait(uint32_t remaining) {
    (void)remaining;
    atomic_thread_fence(memory_order_seq_cst);
}
