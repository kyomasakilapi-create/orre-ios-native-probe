#ifndef ORRE_XD_PAD_H
#define ORRE_XD_PAD_H
#include "runtime_core.h"

enum { ORRE_PAD_PORTS = 4 };
typedef struct {
    uint16_t buttons;
    int8_t stick_x, stick_y, substick_x, substick_y;
    uint8_t left, right, analog_a, analog_b;
    int connected, rumble;
} OrrePadSample;

typedef struct {
    void *context;
    void (*read)(void *context, OrrePadSample samples[ORRE_PAD_PORTS]);
    void (*motor)(void *context, unsigned port, int enabled);
    void (*dispose)(void *context);
} OrrePadBackend;

// 入力値を提供するホストを差し替える。最初にSDKの入力を呼ぶまで指定できる。
int orre_pad_bind(OrreRuntime *runtime, const OrrePadBackend *backend);
OrrePadBackend orre_apple_pad_backend(void);
#endif
