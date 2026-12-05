#include "xd_io_sdl.h"
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned checkpoints[ORRE_XD_AUDIO_QUEUE_PLAYED_PCM + 1];

void orre_xd_startup_checkpoint(uint32_t step) {
    if (step < sizeof checkpoints / sizeof checkpoints[0]) ++checkpoints[step];
}

static void sample(const OrrePadBackend *pad, OrrePadSample ports[ORRE_PAD_PORTS]) {
    SDL_PumpEvents();
    orre_xd_pad_sdl_update(pad->context);
    pad->read(pad->context, ports, 1);
}

static void check_pad(void) {
    OrrePadBackend pad = {0};
    OrrePadSample ports[ORRE_PAD_PORTS];
    char error[192] = {0};
    if (!orre_xd_pad_sdl_open(&pad, error, sizeof error)) {
        fputs(error, stderr);
        assert(0);
    }
    sample(&pad, ports);
    assert(ports[0].connected && !ports[0].buttons && !ports[1].connected);

    int first = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                         SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    int second = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                          SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    assert(first >= 0 && second >= 0 && SDL_IsGameController(first) && SDL_IsGameController(second));
    SDL_Joystick *a = SDL_JoystickOpen(first);
    SDL_Joystick *b = SDL_JoystickOpen(second);
    assert(a && b);
    // SDLがGameControllerを開く際に、仮想トリガーの初期値を設定する。
    sample(&pad, ports);
    assert(!SDL_JoystickSetVirtualButton(a, SDL_CONTROLLER_BUTTON_A, 1));
    assert(!SDL_JoystickSetVirtualAxis(a, SDL_CONTROLLER_AXIS_LEFTX, 32767));
    assert(!SDL_JoystickSetVirtualAxis(a, SDL_CONTROLLER_AXIS_LEFTY, -32768));
    assert(!SDL_JoystickSetVirtualAxis(a, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 32767));
    assert(!SDL_JoystickSetVirtualButton(b, SDL_CONTROLLER_BUTTON_B, 1));
    sample(&pad, ports);
    assert(ports[0].connected && (ports[0].buttons & ORRE_PAD_A) && (ports[0].buttons & ORRE_PAD_L));
    assert(ports[0].analog_a == 255 && ports[0].left == 255);
    assert(ports[0].stick_x == 127 && ports[0].stick_y == 127);
    assert(ports[1].connected && (ports[1].buttons & ORRE_PAD_B) && ports[1].analog_b == 255);
    assert(!ports[2].connected && !ports[3].connected);
    pad.motor(pad.context, 0, 1);
    pad.motor(pad.context, 0, 0);

    SDL_JoystickClose(a);
    assert(!SDL_JoystickDetachVirtual(first));
    sample(&pad, ports);
    assert(ports[0].connected && !ports[0].buttons && ports[0].stick_x == 0);
    assert(ports[1].connected && (ports[1].buttons & ORRE_PAD_B));
    const SDL_JoystickID second_id = SDL_JoystickInstanceID(b);
    SDL_JoystickClose(b);
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_JoystickGetDeviceInstanceID(i) == second_id) {
            assert(!SDL_JoystickDetachVirtual(i));
            break;
        }
    sample(&pad, ports);
    assert(!ports[1].connected);
    pad.dispose(pad.context);
}

static void check_audio(void) {
    OrreAudioOutput audio = {0};
    char error[192] = {0};
    if (!orre_xd_audio_sdl_open(&audio, error, sizeof error)) {
        fputs(error, stderr);
        assert(0);
    }
    assert(!strcmp(SDL_GetCurrentAudioDriver(), "dummy"));
    OrreAudioMetrics stats = {0};
    int16_t pcm[ORRE_AI_BLOCK * 2] = { 2400, -1200 };
    static const int16_t overflow[ORRE_AI_RATE * 2] = {0};
    audio.submit(audio.context, overflow, ORRE_AI_RATE);
    for (int i = 0; i < 8; ++i) audio.submit(audio.context, pcm, ORRE_AI_BLOCK);
    audio.metrics(audio.context, &stats);
    assert(!stats.running && stats.queued == 8 && stats.dropped_frames == ORRE_AI_RATE);
    assert(checkpoints[ORRE_XD_AUDIO_QUEUE_ENQUEUED] == 1);
    for (int i = 0; i < 4; ++i) audio.submit(audio.context, pcm, ORRE_AI_BLOCK);
    assert(checkpoints[ORRE_XD_AUDIO_QUEUE_STARTED] == 1);
    const uint32_t limit = SDL_GetTicks() + 2000;
    uint32_t returned = 0, drained = 0;
    do {
        SDL_Delay(10);
        audio.metrics(audio.context, &stats);
        returned += stats.returned;
        drained += stats.drained;
        assert(!stats.failures && !stats.dropped_frames);
    } while (!drained && !SDL_TICKS_PASSED(SDL_GetTicks(), limit));
    assert(returned == 12 && drained == 1 && !stats.queued && !stats.running);
    assert(checkpoints[ORRE_XD_AUDIO_QUEUE_PLAYED_PCM] == 1);
    audio.submit(audio.context, pcm, ORRE_AI_BLOCK);
    audio.stop(audio.context);
    audio.metrics(audio.context, &stats);
    assert(!stats.queued && !stats.running);
    audio.dispose(audio.context);
}

int main(void) {
    assert(!SDL_setenv("SDL_AUDIODRIVER", "dummy", 1));
    assert(!SDL_setenv("SDL_VIDEODRIVER", "dummy", 1));
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetMainReady();
    assert(!SDL_Init(SDL_INIT_VIDEO));
    check_pad();
    check_audio();
    assert(!SDL_WasInit(SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER));
    SDL_Quit();
    puts("SDL2 PADの合成接続・切断とPCMのキュー送出・終了に成功しました。");
}
