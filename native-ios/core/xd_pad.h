#ifndef ORRE_XD_PAD_H
#define ORRE_XD_PAD_H
#include "runtime_core.h"

#ifdef __cplusplus
extern "C" {
#endif
enum { ORRE_PAD_PORTS = 4 };
enum {
    ORRE_PAD_LEFT = 0x0001, ORRE_PAD_RIGHT = 0x0002, ORRE_PAD_DOWN = 0x0004, ORRE_PAD_UP = 0x0008,
    ORRE_PAD_Z = 0x0010, ORRE_PAD_R = 0x0020, ORRE_PAD_L = 0x0040,
    ORRE_PAD_A = 0x0100, ORRE_PAD_B = 0x0200, ORRE_PAD_X = 0x0400, ORRE_PAD_Y = 0x0800, ORRE_PAD_START = 0x1000,
};
typedef struct {
    uint16_t buttons;
    int8_t stick_x, stick_y, substick_x, substick_y;
    uint8_t left, right, analog_a, analog_b;
    int connected, rumble, touch_stick, touch_substick;
} OrrePadSample;

typedef struct {
    void *context;
    // 接続照合・再較正はPADReadのサンプルとして扱わない。
    void (*read)(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling);
    void (*motor)(void *context, unsigned port, int enabled);
    void (*dispose)(void *context);
    void (*latched)(void *context);
} OrrePadBackend;

// 入力値を提供するホストを差し替える。最初にSDKの入力を呼ぶまで指定できる。
int orre_pad_bind(OrreRuntime *runtime, const OrrePadBackend *backend);
OrrePadBackend orre_apple_pad_backend(void);

typedef struct OrreTouchPad OrreTouchPad;
OrreTouchPad *orre_touch_pad_open(void);
void orre_touch_pad_close(OrreTouchPad *pad);
void orre_touch_pad_set_active(OrreTouchPad *pad, int active);
void orre_touch_pad_button(OrreTouchPad *pad, uint16_t buttons, int pressed);
void orre_touch_pad_stick(OrreTouchPad *pad, int8_t x, int8_t y);
OrrePadSample orre_touch_pad_sample(OrreTouchPad *pad, const OrrePadSample *controller, int polling);
void orre_touch_pad_latched(OrreTouchPad *pad);
typedef struct {
    uint16_t buttons;
    int8_t x, y, cx, cy;
    uint64_t last_delivery_ns, delivered_input_ns;
    unsigned forced_releases;
    int stick_held, substick_held;
} OrreTouchPadSnapshot;
void orre_touch_pad_set_state(OrreTouchPad *pad, OrreTouchPadSnapshot state, int cancelled);
OrreTouchPadSnapshot orre_touch_pad_snapshot(OrreTouchPad *pad);
#ifdef __cplusplus
}
#endif
#endif
