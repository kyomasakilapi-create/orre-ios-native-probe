#include "runtime_core.h"
#include "os_threads.h"
#include <stdlib.h>

enum { QUEUE_BYTES = 0x20, MESSAGE_BYTES = 4, RECEIVE_QUEUE = 8,
       ARRAY = 0x10, CAPACITY = 0x14, FIRST = 0x18, USED = 0x1c, BLOCK = 1 };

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

typedef struct {
    unsigned char *fields, *messages;
    uint32_t first, used, capacity;
} MessageQueue;

static MessageQueue load_queue(OrreGuestWindow *window, const void *pointer) {
    uint32_t address;
    unsigned char *fields = orre_guest_checked(window, pointer, QUEUE_BYTES, &address);
    if (!fields || (address & 3)) abort();
    const uint32_t count = orre_read_be32(fields + CAPACITY);
    const uint32_t used = orre_read_be32(fields + USED);
    const uint32_t first = orre_read_be32(fields + FIRST);
    const uint32_t array = orre_read_be32(fields + ARRAY);
    if (!count || count > UINT32_MAX / MESSAGE_BYTES || used > count || first >= count || (array & 3)) abort();
    unsigned char *messages = orre_guest_pointer(window, array, count * MESSAGE_BYTES);
    if (!messages) abort();
    return (MessageQueue){fields, messages, first, used, count};
}

int32_t OSSendMessage(void *queue, const void *message, int32_t flags) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t value;
    if (!runtime || !orre_guest_logical(runtime->window, message, &value)) abort();
    MessageQueue state = load_queue(runtime->window, queue);
    while (state.used == state.capacity) {
        if (!(flags & BLOCK)) return 0;
        OSSleepThread(state.fields);
        state = load_queue(runtime->window, queue);
    }
    const uint32_t index = (state.first + state.used) % state.capacity;
    orre_write_be32(state.messages + index * MESSAGE_BYTES, value);
    orre_write_be32(state.fields + USED, state.used + 1);
    OSWakeupThread(state.fields + RECEIVE_QUEUE);
    return 1;
}

int32_t OSReceiveMessage(void *queue, void *message, int32_t flags) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    unsigned char *destination = message ? orre_guest_checked(runtime->window, message, MESSAGE_BYTES, NULL) : NULL;
    if (message && (!destination || ((uintptr_t)message & 3))) abort();
    MessageQueue state = load_queue(runtime->window, queue);
    while (!state.used) {
        if (!(flags & BLOCK)) return 0;
        OSSleepThread(state.fields + RECEIVE_QUEUE);
        state = load_queue(runtime->window, queue);
    }
    if (destination) orre_write_be32(destination, orre_read_be32(state.messages + state.first * MESSAGE_BYTES));
    orre_write_be32(state.fields + FIRST, (state.first + 1) % state.capacity);
    orre_write_be32(state.fields + USED, state.used - 1);
    OSWakeupThread(state.fields);
    return 1;
}
