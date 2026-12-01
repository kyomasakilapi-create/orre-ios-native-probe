#include "xd_serial.h"
#include "function_dispatch.h"
#include "os_context.h"
#include <stdlib.h>
#include <string.h>

enum { CHANNELS = 4, MAX_PACKET = 128 };

typedef struct {
    uint64_t eligible, sequence;
    uint32_t reply, callback, request_size, reply_size;
    uint8_t request[MAX_PACKET];
} SiPacket;

typedef struct {
    OrreRuntime *runtime;
    OrreSerialBackend backend;
    SiPacket packets[CHANNELS];
    uint64_t last_complete[CHANNELS], sequence, transfer_due, sample_due, sample_interval;
    unsigned active, rate, samples_left;
} SiBus;

static uint64_t add_ticks(uint64_t time, uint64_t delay) {
    return delay >= UINT64_MAX - time ? UINT64_MAX - 1 : time + delay;
}

static unsigned next_channel(const SiBus *bus) {
    unsigned next = CHANNELS;
    for (unsigned channel = 0; channel < CHANNELS; ++channel) {
        const SiPacket *entry = &bus->packets[channel];
        if (!entry->request_size) continue;
        if (next == CHANNELS || entry->eligible < bus->packets[next].eligible ||
            (entry->eligible == bus->packets[next].eligible && entry->sequence < bus->packets[next].sequence))
            next = channel;
    }
    return next;
}

static int start_transfer(SiBus *bus, uint64_t now) {
    if (bus->active) return 0;
    unsigned channel = next_channel(bus);
    if (channel == CHANNELS || now < bus->packets[channel].eligible) return 0;
    const SiPacket *packet = &bus->packets[channel];
    // 各バイトは8ビット、コマンドと応答に終端ビットが一つずつ。バスは4µs/ビット。
    unsigned bits = 8 * (packet->request_size + packet->reply_size) + 2;
    bus->active = channel + 1;
    bus->transfer_due = add_ticks(now, bits * UINT64_C(162));
    return 1;
}

static void finish_transfer(SiBus *bus, uint64_t now) {
    unsigned channel = bus->active - 1;
    SiPacket packet = bus->packets[channel];
    bus->active = 0;
    bus->packets[channel] = (SiPacket){0};
    bus->last_complete[channel] = now;
    uint8_t answer[MAX_PACKET] = {0};
    uint32_t status = ORRE_SI_NO_RESPONSE;
    uint8_t *reply = orre_guest_pointer(bus->runtime->window, packet.reply, packet.reply_size);
    if (reply && bus->backend.transfer) {
        status = bus->backend.transfer(bus->backend.context, channel, packet.request, packet.request_size,
                                       answer, packet.reply_size);
        if (!status) memcpy(reply, answer, packet.reply_size);
        if (status > 0xf) status = ORRE_SI_COLLISION;
    }
    if (packet.callback) {
        void (*callback)(int32_t, uint32_t, void *) = (void (*)(int32_t, uint32_t, void *))colo_fn_host(packet.callback);
        if (!callback) abort();
        callback((int32_t)channel, status, OSGetCurrentContext());
    }
}

static uint64_t serial_deadline(void *context) {
    const SiBus *bus = context;
    uint64_t transfer = bus->transfer_due;
    if (!bus->active) {
        unsigned channel = next_channel(bus);
        transfer = channel == CHANNELS ? UINT64_MAX : bus->packets[channel].eligible;
    }
    return bus->samples_left && bus->sample_due < transfer ? bus->sample_due : transfer;
}

static size_t serial_dispatch(void *context, uint64_t now) {
    SiBus *bus = context;
    size_t dispatched = 0;
    if (bus->active && bus->transfer_due <= now) {
        finish_transfer(bus, now);
        bus->runtime->interrupts = 0;
        ++dispatched;
    }
    if (bus->samples_left && bus->sample_due <= now) {
        uint64_t elapsed = 1 + (now - bus->sample_due) / bus->sample_interval;
        if (elapsed >= bus->samples_left) bus->samples_left = 0;
        else {
            bus->samples_left -= (unsigned)elapsed;
            bus->sample_due = add_ticks(bus->sample_due, elapsed * bus->sample_interval);
        }
        bus->runtime->pad_sample(bus->runtime->pad_context);
        bus->runtime->interrupts = 0;
        ++dispatched;
    }
    return dispatched + (size_t)start_transfer(bus, now);
}

static void serial_dispose(void *context) {
    SiBus *bus = context;
    if (bus->backend.dispose) bus->backend.dispose(bus->backend.context);
    free(bus);
}

static uint32_t serial_probe(void *context, unsigned channel) {
    SiBus *bus = context;
    return bus->backend.probe ? bus->backend.probe(bus->backend.context, channel) : 0;
}

static SiBus *serial(OrreRuntime *runtime) {
    if (!orre_runtime_active(runtime)) return NULL;
    if (runtime->serial.context) return runtime->serial.context;
    SiBus *bus = calloc(1, sizeof *bus);
    if (!bus) return NULL;
    bus->runtime = runtime;
    runtime->serial = (OrreRuntimeSource){bus, serial_deadline, serial_dispatch};
    runtime->serial_dispose = serial_dispose;
    runtime->serial_probe = serial_probe;
    return bus;
}

int orre_serial_bind(OrreRuntime *runtime, const OrreSerialBackend *backend) {
    if (!backend || !backend->transfer || !orre_runtime_active(runtime) || runtime->polling) return 0;
    SiBus *bus = serial(runtime);
    if (!bus || bus->backend.transfer || next_channel(bus) != CHANNELS) return 0;
    bus->backend = *backend;
    return 1;
}

int32_t SITransfer(int32_t channel, const void *request, uint32_t request_size, void *reply, uint32_t reply_size,
                   void *callback, int64_t delay) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || (uint32_t)channel >= CHANNELS || delay < 0 ||
        !request_size || request_size > MAX_PACKET || !reply_size || reply_size > MAX_PACKET) return 0;
    uint32_t destination, handler;
    const uint8_t *bytes = orre_guest_checked(runtime->window, request, request_size, NULL);
    if (!bytes || !orre_guest_checked(runtime->window, reply, reply_size, &destination) ||
        !orre_guest_logical(runtime->window, callback, &handler)) return 0;
    if (handler) {
        const char *signature = orre_dispatch_word_signature(handler);
        if (!signature || strcmp(signature, "viip")) return 0;
    }
    SiBus *bus = serial(runtime);
    if (!bus || bus->packets[channel].request_size) return 0;
    uint64_t now = orre_runtime_ticks(runtime);
    SiPacket *packet = &bus->packets[channel];
    *packet = (SiPacket){
        .eligible = delay ? add_ticks(bus->last_complete[channel], (uint64_t)delay) : now,
        .sequence = ++bus->sequence, .reply = destination, .callback = handler,
        .request_size = request_size, .reply_size = reply_size,
    };
    memcpy(packet->request, bytes, request_size);
    (void)start_transfer(bus, now);
    return 1;
}

static void serial_retrace(void *context, uint64_t now, uint64_t period, unsigned tv_format) {
    static const struct { unsigned lines, polls; } rates[2][12] = {
        {{246,2}, {14,19}, {30,9}, {44,6}, {52,5}, {65,4}, {87,3}, {87,3}, {87,3}, {131,2}, {131,2}, {131,2}},
        {{296,2}, {15,21}, {29,11}, {45,7}, {52,6}, {63,5}, {78,4}, {104,3}, {104,3}, {104,3}, {104,3}, {156,2}},
    };
    SiBus *bus = context;
    if (!bus->runtime->pad_sample) return;
    unsigned pal = tv_format == 1;
    unsigned rate = tv_format <= 2 || tv_format == 5 ? bus->rate : 0;
    bus->sample_interval = (period * rates[pal][rate].lines) / (pal ? 313 : 263);
    bus->sample_due = add_ticks(now, bus->sample_interval);
    bus->samples_left = rates[pal][rate].polls - 1;
    bus->runtime->pad_sample(bus->runtime->pad_context);
}

void SISetSamplingRate(uint32_t milliseconds) {
    OrreRuntime *runtime = orre_runtime_current();
    SiBus *bus = serial(runtime);
    if (!bus) return;
    bus->rate = milliseconds > 11 ? 11 : milliseconds;
    runtime->serial_retrace = serial_retrace;
}
