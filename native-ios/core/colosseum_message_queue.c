#include "runtime_core.h"
#include <stdlib.h>

enum { QUEUE_BYTES = 0x20, MESSAGE_BYTES = 4 };

static void wr32(uint32_t address, uint32_t value) {
    OrreRuntime *runtime = orre_runtime_current();
    unsigned char *bytes = runtime ? orre_guest_pointer(runtime->window, address, MESSAGE_BYTES) : NULL;
    if (!bytes) abort();
    orre_write_be32(bytes, value);
}

#include "colosseum_message_queue_pinned.inc"

void OSInitMessageQueue(void *queue, void *messages, int32_t count) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t queue_address, message_address;
    if (!runtime || count < 1 || (uint32_t)count > UINT32_MAX / MESSAGE_BYTES ||
        !orre_guest_checked(runtime->window, queue, QUEUE_BYTES, &queue_address) ||
        !orre_guest_checked(runtime->window, messages, (size_t)count * MESSAGE_BYTES, &message_address) ||
        ((queue_address | message_address) & (MESSAGE_BYTES - 1))) abort();
    // 両方の範囲を照合してから、固定版のOS実装へ32ビットのゲストアドレスを渡す。
    orre_init_message_queue(queue_address, message_address, count);
}
