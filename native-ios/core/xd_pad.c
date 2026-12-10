#include "xd_pad.h"
#include "function_dispatch.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#ifdef ORRE_XD_BATTLE_SPEED
#include "xd_battle_clock.h"
#endif

typedef struct {
    OrreRuntime *runtime;
    OrrePadBackend backend;
    OrrePadSample origin[ORRE_PAD_PORTS];
    uint32_t callback;
    unsigned analog_mode;
} PadState;

struct OrreTouchPad {
    pthread_mutex_t mutex;
    uint16_t held, pending, sampled;
    int8_t x, y, cx, cy;
    int active, wait_for_neutral, changed, stick_held, substick_held;
    uint64_t last_delivery_ns, changed_input_ns, delivered_input_ns;
    unsigned forced_releases;
};

OrreTouchPad *orre_touch_pad_open(void) {
    OrreTouchPad *pad = calloc(1, sizeof *pad);
    if (pad && pthread_mutex_init(&pad->mutex, NULL) != 0) {
        free(pad);
        return NULL;
    }
    return pad;
}

void orre_touch_pad_close(OrreTouchPad *pad) {
    if (!pad) return;
    pthread_mutex_destroy(&pad->mutex);
    free(pad);
}

void orre_touch_pad_set_active(OrreTouchPad *pad, int active) {
    pthread_mutex_lock(&pad->mutex);
    pad->active = active;
    if (!active) {
        pad->changed_input_ns = 0;
        pad->delivered_input_ns = 0;
        if (pad->held || pad->stick_held || pad->substick_held) {
            ++pad->forced_releases;
            pad->changed = 1;
        }
        pad->held = pad->pending = pad->sampled = 0;
        pad->x = pad->y = pad->cx = pad->cy = 0;
        pad->stick_held = pad->substick_held = 0;
        pad->wait_for_neutral = 1;
    }
    pthread_mutex_unlock(&pad->mutex);
}

void orre_touch_pad_button(OrreTouchPad *pad, uint16_t buttons, int pressed) {
    pthread_mutex_lock(&pad->mutex);
    if (pad->active) {
        if (pressed) {
            const uint16_t newly_pressed = (uint16_t)(buttons & ~pad->held);
            pad->pending |= newly_pressed;
            pad->sampled &= (uint16_t)~newly_pressed;
            pad->held |= buttons;
        } else {
            pad->held &= (uint16_t)~buttons;
        }
    }
    pthread_mutex_unlock(&pad->mutex);
}

void orre_touch_pad_stick(OrreTouchPad *pad, int8_t x, int8_t y) {
    pthread_mutex_lock(&pad->mutex);
    if (pad->active) {
        pad->x = x;
        pad->y = y;
        pad->stick_held = x || y;
    }
    pthread_mutex_unlock(&pad->mutex);
}

enum { Directions = ORRE_PAD_UP | ORRE_PAD_DOWN | ORRE_PAD_LEFT | ORRE_PAD_RIGHT };

void orre_touch_pad_set_state(OrreTouchPad *pad, OrreTouchPadSnapshot state, int cancelled) {
    const uint16_t buttons = state.buttons;
    pthread_mutex_lock(&pad->mutex);
    if (pad->active) {
        const uint16_t released = (uint16_t)(pad->held & ~buttons);
        const uint16_t pressed = (uint16_t)(buttons & ~pad->held);
        if (cancelled) {
            if (released || (pad->stick_held && !state.stick_held) ||
                (pad->substick_held && !state.substick_held)) ++pad->forced_releases;
            pad->pending &= buttons;
        }
        if ((buttons & Directions) && ((pad->held ^ buttons) & Directions)) {
            // A pending short tap can be delivered once, but never combined with a new direction.
            pad->pending &= (uint16_t)~Directions;
            pad->sampled &= (uint16_t)~Directions;
            pad->pending |= buttons & Directions;
        }
        pad->pending |= pressed & ~Directions;
        pad->sampled &= (uint16_t)~pressed;
        if (pad->held != buttons || pad->x != state.x || pad->y != state.y ||
            pad->cx != state.cx || pad->cy != state.cy || pad->stick_held != state.stick_held ||
            pad->substick_held != state.substick_held) {
            pad->changed = 1;
            pad->changed_input_ns = cancelled ? 0 : orre_host_monotonic_ns(NULL);
        }
        pad->held = buttons;
        pad->stick_held = state.stick_held;
        pad->substick_held = state.substick_held;
        pad->x = state.x;
        pad->y = state.y;
        pad->cx = state.cx;
        pad->cy = state.cy;
    }
    pthread_mutex_unlock(&pad->mutex);
}

OrreTouchPadSnapshot orre_touch_pad_snapshot(OrreTouchPad *pad) {
    OrreTouchPadSnapshot result = {0};
    if (!pad) return result;
    pthread_mutex_lock(&pad->mutex);
    result = (OrreTouchPadSnapshot){
        .buttons = pad->held, .x = pad->x, .y = pad->y, .cx = pad->cx, .cy = pad->cy,
        .last_delivery_ns = pad->last_delivery_ns, .delivered_input_ns = pad->delivered_input_ns,
        .forced_releases = pad->forced_releases,
        .stick_held = pad->stick_held, .substick_held = pad->substick_held
    };
    pthread_mutex_unlock(&pad->mutex);
    return result;
}

static int controller_neutral(const OrrePadSample *controller) {
    return !controller->buttons &&
        abs(controller->stick_x) <= 16 && abs(controller->stick_y) <= 16 &&
        abs(controller->substick_x) <= 16 && abs(controller->substick_y) <= 16 &&
        controller->left <= 16 && controller->right <= 16 &&
        controller->analog_a <= 16 && controller->analog_b <= 16;
}

OrrePadSample orre_touch_pad_sample(OrreTouchPad *pad, const OrrePadSample *controller, int polling) {
    OrrePadSample sample = {.connected = 1};
    if (controller && !controller->connected) controller = NULL;
    pthread_mutex_lock(&pad->mutex);
    if (polling && pad->changed) {
        pad->last_delivery_ns = orre_host_monotonic_ns(NULL);
        pad->delivered_input_ns = pad->changed_input_ns;
        pad->changed_input_ns = 0;
        pad->changed = 0;
    }
    if (pad->active) {
        if (!controller || controller_neutral(controller)) pad->wait_for_neutral = 0;
        if (controller && !pad->wait_for_neutral) sample = *controller;
        if (polling) {
            const uint16_t touch = pad->held | pad->pending;
            pad->sampled = pad->pending;
            if (touch & Directions) sample.buttons &= (uint16_t)~Directions;
            sample.buttons |= touch;
            if (pad->stick_held) {
                sample.touch_stick = 1;
                sample.stick_x = pad->x;
                sample.stick_y = pad->y;
            }
            if (pad->substick_held) {
                sample.touch_substick = 1;
                sample.substick_x = pad->cx;
                sample.substick_y = pad->cy;
            }
            if (touch & ORRE_PAD_L) sample.left = 255;
            if (touch & ORRE_PAD_R) sample.right = 255;
            if (touch & ORRE_PAD_A) sample.analog_a = 255;
            if (touch & ORRE_PAD_B) sample.analog_b = 255;
        }
    }
    pthread_mutex_unlock(&pad->mutex);
    return sample;
}

// PADReadは一描画中に複数回来る。原作が最後のサンプルを取り込んだ時点で短いタッチを解除する。
void orre_touch_pad_latched(OrreTouchPad *pad) {
    pthread_mutex_lock(&pad->mutex);
    pad->pending &= (uint16_t)~pad->sampled;
    pad->sampled = 0;
    pthread_mutex_unlock(&pad->mutex);
}

static void sample_callback(void *context) {
    PadState *state = context;
    if (state->callback) ((void (*)(void))colo_fn_host(state->callback))();
}

static void sample_latched(void *context) {
    PadState *state = context;
    state->backend.latched(state->backend.context);
}

static void dispose(void *context) {
    PadState *state = context;
    if (state->backend.dispose) state->backend.dispose(state->backend.context);
    free(state);
}

int orre_pad_bind(OrreRuntime *runtime, const OrrePadBackend *backend) {
    if (!orre_runtime_active(runtime) || runtime->pad_context || !backend || !backend->read) return 0;
    PadState *state = calloc(1, sizeof *state);
    if (!state) return 0;
    state->runtime = runtime;
    state->backend = *backend;
    state->analog_mode = 3;
    runtime->pad_context = state;
    runtime->pad_dispose = dispose;
    runtime->pad_sample = sample_callback;
    runtime->pad_latched = backend->latched ? sample_latched : NULL;
    return 1;
}

static PadState *pad(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    if (!runtime->pad_context) {
        const OrrePadBackend backend = orre_apple_pad_backend();
        if (!orre_pad_bind(runtime, &backend)) abort();
    }
    return runtime->pad_context;
}

int32_t PADInit(void) {
    (void)pad();
    return 1;
}

void PADSetAnalogMode(uint32_t mode) {
    if (mode > 7) return;
    pad()->analog_mode = mode;
}

void *PADSetSamplingCallback(void *callback) {
    PadState *state = pad();
    uint32_t selected;
    if (!orre_guest_logical(state->runtime->window, callback, &selected)) abort();
    if (selected && !colo_fn_host(selected)) abort();
    uint32_t old = state->callback;
    state->callback = selected;
    return old ? (unsigned char *)state->runtime->window->reservation + old : NULL;
}

static uint8_t centered(int value, int origin) {
    int relative = value - origin;
    if (relative < -128) relative = -128;
    if (relative > 127) relative = 127;
    return (uint8_t)relative;
}

static uint8_t trigger(uint8_t value, uint8_t origin) {
    return value > origin ? (uint8_t)(value - origin) : 0;
}

static void put_sample(unsigned char *output, OrrePadSample sample, OrrePadSample origin, unsigned mode) {
    unsigned sub_mask = (mode == 1 || mode == 2) ? 0xf0 : 0xff;
    unsigned trig_mask = mode == 3 || mode == 1 ? 0xff : mode == 4 ? 0 : 0xf0;
    unsigned face_mask = mode == 4 || mode == 2 ? 0xff : mode == 3 ? 0 : 0xf0;
    output[0] = (uint8_t)(sample.buttons >> 8);
    output[1] = (uint8_t)sample.buttons;
    output[2] = centered(sample.stick_x, sample.touch_stick ? 0 : origin.stick_x);
    output[3] = centered(sample.stick_y, sample.touch_stick ? 0 : origin.stick_y);
    output[4] = centered((int8_t)(sample.substick_x & sub_mask), sample.touch_substick ? 0 : (int8_t)(origin.substick_x & sub_mask));
    output[5] = centered((int8_t)(sample.substick_y & sub_mask), sample.touch_substick ? 0 : (int8_t)(origin.substick_y & sub_mask));
    output[6] = trigger(sample.left & trig_mask, origin.left & trig_mask);
    output[7] = trigger(sample.right & trig_mask, origin.right & trig_mask);
    output[8] = sample.analog_a & face_mask;
    output[9] = sample.analog_b & face_mask;
}

uint32_t PADRead(void *status) {
    PadState *state = pad();
    OrrePadSample samples[ORRE_PAD_PORTS] = {0};
    unsigned char *bytes = orre_guest_checked(state->runtime->window, status, ORRE_PAD_PORTS * 12, NULL);
    if (!bytes) abort();
    state->backend.read(state->backend.context, samples, 1);
#ifdef ORRE_XD_BATTLE_SPEED
    orre_battle_clock_input(&samples[0]);
#endif
    uint32_t rumble = 0;
    memset(bytes, 0, ORRE_PAD_PORTS * 12);
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
        unsigned char *output = bytes + i * 12;
        if (!samples[i].connected) {
            output[10] = 0xff;  // PAD_ERR_NO_CONTROLLER
            state->origin[i] = (OrrePadSample){0};
            continue;
        }
        put_sample(output, samples[i], state->origin[i], state->analog_mode);
        if (samples[i].rumble) rumble |= UINT32_C(0x80000000) >> i;
    }
    return rumble;
}

static int32_t reset(uint32_t mask, int recalibrate) {
    PadState *state = pad();
    OrrePadSample samples[ORRE_PAD_PORTS] = {0};
    if (recalibrate) state->backend.read(state->backend.context, samples, 0);
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
        if (!(mask & (UINT32_C(0x80000000) >> i))) continue;
        state->origin[i] = samples[i];
        if (state->backend.motor) state->backend.motor(state->backend.context, i, 0);
    }
    return 1;
}

int32_t PADReset(uint32_t mask) { return reset(mask, 0); }
int32_t PADRecalibrate(uint32_t mask) { return reset(mask, 1); }

void PADControlAllMotors(const void *commands) {
    PadState *state = pad();
    const unsigned char *bytes = orre_guest_checked(state->runtime->window, commands, ORRE_PAD_PORTS * 4, NULL);
    if (!bytes) abort();
    if (!state->backend.motor) return;
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i)
        state->backend.motor(state->backend.context, i, orre_read_be32(bytes + i * 4) == 1);
}

uint32_t SIProbe(int32_t channel) {
    if ((uint32_t)channel >= ORRE_PAD_PORTS) return 8;
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime && runtime->serial_probe) {
        uint32_t type = runtime->serial_probe(runtime->serial.context, (unsigned)channel);
        if (type) return type;
    }
    PadState *state = pad();
    OrrePadSample samples[ORRE_PAD_PORTS] = {0};
    state->backend.read(state->backend.context, samples, 0);
    return samples[channel].connected ? UINT32_C(0x09000000) : 8;
}

static void finish_probe(void *context, int32_t result, uint32_t callback) {
    ((void (*)(int32_t, uint32_t))colo_fn_host(callback))((int32_t)(intptr_t)context, (uint32_t)result);
}

uint32_t SIGetTypeAsync(int32_t channel, void *callback) {
    uint32_t result = SIProbe(channel);
    if (callback) {
        PadState *state = pad();
        uint32_t address;
        if (!orre_guest_logical(state->runtime->window, callback, &address) || !colo_fn_host(address) ||
            !orre_runtime_enqueue(state->runtime, finish_probe, (void *)(intptr_t)channel, (int32_t)result, address)) abort();
    }
    return result;
}
