#include "xd_io_sdl.h"
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(char *error, size_t capacity, const char *message) {
    if (error && capacity) {
        const char *detail = SDL_GetError();
        if (*detail) snprintf(error, capacity, "%s (%s)", message, detail);
        else snprintf(error, capacity, "%s", message);
    }
    return 0;
}

typedef struct {
    SDL_GameController *controller[ORRE_PAD_PORTS];
    uint32_t rumble_due[ORRE_PAD_PORTS];
    int motors[ORRE_PAD_PORTS], vibrating[ORRE_PAD_PORTS];
    OrrePadSample samples[ORRE_PAD_PORTS];
    SDL_mutex *mutex;
} SdlPad;

static int8_t stick(Sint16 axis, int invert) {
    int value = axis;
    if (invert) value = -value;
    // SDLの中心近くのゆれを、GameCubeの入力に送らない。
    const int dead = 4096;
    if (value >= -dead && value <= dead) return 0;
    return value > 0 ? (int8_t)((value - dead) * 127 / (32767 - dead)) :
                       (int8_t)((value + dead) * 128 / (32768 - dead));
}

static uint8_t trigger(SDL_GameController *controller, SDL_GameControllerAxis axis) {
    const int value = SDL_GameControllerGetAxis(controller, axis);
    return value > 0 ? (uint8_t)(value * 255 / 32767) : 0;
}

static OrrePadSample controller_sample(SDL_GameController *controller) {
    OrrePadSample sample = {0};
    if (!controller) return sample;
    sample.connected = 1;
    sample.rumble = SDL_GameControllerHasRumble(controller);
    sample.stick_x = stick(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX), 0);
    sample.stick_y = stick(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY), 1);
    sample.substick_x = stick(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTX), 0);
    sample.substick_y = stick(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTY), 1);
    sample.left = SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ? 255 :
                  trigger(controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    sample.right = trigger(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    static const struct { SDL_GameControllerButton key; uint16_t flag; } buttons[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, ORRE_PAD_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, ORRE_PAD_RIGHT},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, ORRE_PAD_DOWN}, {SDL_CONTROLLER_BUTTON_DPAD_UP, ORRE_PAD_UP},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, ORRE_PAD_Z}, {SDL_CONTROLLER_BUTTON_START, ORRE_PAD_START},
        {SDL_CONTROLLER_BUTTON_A, ORRE_PAD_A}, {SDL_CONTROLLER_BUTTON_B, ORRE_PAD_B},
        {SDL_CONTROLLER_BUTTON_X, ORRE_PAD_X}, {SDL_CONTROLLER_BUTTON_Y, ORRE_PAD_Y},
    };
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; ++i)
        if (SDL_GameControllerGetButton(controller, buttons[i].key)) sample.buttons |= buttons[i].flag;
    if (sample.left >= 242) sample.buttons |= ORRE_PAD_L;
    if (sample.right >= 242) sample.buttons |= ORRE_PAD_R;
    if (sample.buttons & ORRE_PAD_A) sample.analog_a = 255;
    if (sample.buttons & ORRE_PAD_B) sample.analog_b = 255;
    return sample;
}

static void sample_keyboard(OrrePadSample *sample) {
    sample->connected = 1;
    if (!SDL_GetKeyboardFocus()) return;
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    static const struct { SDL_Scancode key; uint16_t flag; } buttons[] = {
        {SDL_SCANCODE_LEFT, ORRE_PAD_LEFT}, {SDL_SCANCODE_RIGHT, ORRE_PAD_RIGHT},
        {SDL_SCANCODE_DOWN, ORRE_PAD_DOWN}, {SDL_SCANCODE_UP, ORRE_PAD_UP},
        {SDL_SCANCODE_TAB, ORRE_PAD_Z}, {SDL_SCANCODE_RETURN, ORRE_PAD_START},
        {SDL_SCANCODE_SPACE, ORRE_PAD_A}, {SDL_SCANCODE_Z, ORRE_PAD_A},
        {SDL_SCANCODE_X, ORRE_PAD_B}, {SDL_SCANCODE_C, ORRE_PAD_X}, {SDL_SCANCODE_V, ORRE_PAD_Y},
        {SDL_SCANCODE_Q, ORRE_PAD_L}, {SDL_SCANCODE_E, ORRE_PAD_R},
    };
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; ++i)
        if (keys[buttons[i].key]) sample->buttons |= buttons[i].flag;
    int x = keys[SDL_SCANCODE_D] - keys[SDL_SCANCODE_A];
    int y = keys[SDL_SCANCODE_W] - keys[SDL_SCANCODE_S];
    if (x || y) {
        const int range = x && y ? 90 : 127;
        sample->stick_x = (int8_t)(x * range);
        sample->stick_y = (int8_t)(y * range);
    }
    if (sample->buttons & ORRE_PAD_L) sample->left = 255;
    if (sample->buttons & ORRE_PAD_R) sample->right = 255;
    if (sample->buttons & ORRE_PAD_A) sample->analog_a = 255;
    if (sample->buttons & ORRE_PAD_B) sample->analog_b = 255;
}

static void sync_controllers(SdlPad *pad, int detached[ORRE_PAD_PORTS]) {
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
        if (pad->controller[i] && !SDL_GameControllerGetAttached(pad->controller[i])) {
            SDL_GameControllerClose(pad->controller[i]);
            pad->controller[i] = NULL;
            pad->vibrating[i] = 0;
            detached[i] = 1;
        }
    }
    const int available = SDL_NumJoysticks();
    for (int n = 0; n < available; ++n) {
        if (!SDL_IsGameController(n)) continue;
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(n);
        if (id < 0) continue;
        unsigned free_port = ORRE_PAD_PORTS;
        int assigned = 0;
        for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
            if (pad->controller[i]) {
                SDL_Joystick *joy = SDL_GameControllerGetJoystick(pad->controller[i]);
                if (SDL_JoystickInstanceID(joy) == id) assigned = 1;
            } else if (free_port == ORRE_PAD_PORTS) free_port = i;
        }
        if (!assigned && free_port < ORRE_PAD_PORTS) pad->controller[free_port] = SDL_GameControllerOpen(n);
    }
}

void orre_xd_pad_sdl_update(void *backend_context) {
    SdlPad *pad = backend_context;
    if (!pad) return;
    int detached[ORRE_PAD_PORTS] = {0};
    sync_controllers(pad, detached);
    OrrePadSample samples[ORRE_PAD_PORTS];
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) samples[i] = controller_sample(pad->controller[i]);
    sample_keyboard(&samples[0]);

    int motors[ORRE_PAD_PORTS];
    SDL_LockMutex(pad->mutex);
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i)
        if (detached[i] || !pad->controller[i]) pad->motors[i] = 0;
    memcpy(pad->samples, samples, sizeof samples);
    memcpy(motors, pad->motors, sizeof motors);
    SDL_UnlockMutex(pad->mutex);

    const uint32_t now = SDL_GetTicks();
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
        if (!samples[i].rumble) continue;
        if (!motors[i] && pad->vibrating[i]) {
            SDL_GameControllerRumble(pad->controller[i], 0, 0, 0);
            pad->vibrating[i] = 0;
        } else if (motors[i] && (!pad->vibrating[i] || SDL_TICKS_PASSED(now, pad->rumble_due[i]))) {
            SDL_GameControllerRumble(pad->controller[i], 0xffff, 0xffff, 250);
            pad->vibrating[i] = 1;
            pad->rumble_due[i] = now + 150;
        }
    }
}

static void read_pad(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    (void)polling;
    SdlPad *pad = context;
    SDL_LockMutex(pad->mutex);
    memcpy(samples, pad->samples, sizeof pad->samples);
    SDL_UnlockMutex(pad->mutex);
}

static void set_motor(void *context, unsigned port, int enabled) {
    if (port >= ORRE_PAD_PORTS) return;
    SdlPad *pad = context;
    SDL_LockMutex(pad->mutex);
    pad->motors[port] = enabled;
    SDL_UnlockMutex(pad->mutex);
}

static void dispose_pad(void *context) {
    SdlPad *pad = context;
    for (unsigned i = 0; i < ORRE_PAD_PORTS; ++i) {
        if (!pad->controller[i]) continue;
        if (pad->vibrating[i]) SDL_GameControllerRumble(pad->controller[i], 0, 0, 0);
        SDL_GameControllerClose(pad->controller[i]);
    }
    SDL_DestroyMutex(pad->mutex);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    free(pad);
}

int orre_xd_pad_sdl_open(OrrePadBackend *output, char *error, size_t capacity) {
    SDL_ClearError();
    if (!output || output->context) return fail(error, capacity, "PADの出力先が不正です。");
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER))
        return fail(error, capacity, "SDL2のコントローラーを初期化できませんでした。");
    SdlPad *pad = calloc(1, sizeof *pad);
    if (pad) pad->mutex = SDL_CreateMutex();
    if (!pad || !pad->mutex) {
        fail(error, capacity, "PADの状態を確保できませんでした。");
        free(pad);
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        return 0;
    }
    orre_xd_pad_sdl_update(pad);
    *output = (OrrePadBackend){ .context = pad, .read = read_pad, .motor = set_motor, .dispose = dispose_pad };
    return 1;
}

enum {
    PCM_FRAME_BYTES = 2 * sizeof(int16_t),
    START_FRAMES = ORRE_AI_RATE * 60 / 1000,
    MAX_FRAMES = ORRE_AI_RATE * 160 / 1000,
};

typedef struct {
    SDL_AudioDeviceID device;
    uint64_t enqueued_frames, consumed_frames, first_nonzero;
    uint32_t returned, drained, dropped_frames, failures;
    int running, reported_pcm;
} SdlAudio;

/* SDLのキューから出たデータを計測する。デバイスでの可聴性は別途確認する。 */
static uint32_t observe_audio(SdlAudio *audio) {
    const uint32_t queued = SDL_GetQueuedAudioSize(audio->device) / PCM_FRAME_BYTES;
    const uint64_t consumed = audio->enqueued_frames - queued;
    audio->returned += (uint32_t)(consumed / ORRE_AI_BLOCK - audio->consumed_frames / ORRE_AI_BLOCK);
    audio->consumed_frames = consumed;
    if (audio->first_nonzero && consumed >= audio->first_nonzero && !audio->reported_pcm) {
        audio->reported_pcm = 1;
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_PLAYED_PCM);
    }
    if (audio->running && !queued) {
        SDL_PauseAudioDevice(audio->device, 1);
        audio->running = 0;
        ++audio->drained;
    }
    return queued;
}

static void drop_audio(SdlAudio *audio, size_t frames) {
    const uint32_t remaining = UINT32_MAX - audio->dropped_frames;
    audio->dropped_frames += frames < remaining ? (uint32_t)frames : remaining;
}

static void submit_audio(void *context, const int16_t *samples, size_t frames) {
    if (!samples || !frames) return;
    SdlAudio *audio = context;
    const uint32_t queued = observe_audio(audio);
    if (queued >= MAX_FRAMES || frames > MAX_FRAMES - queued) {
        drop_audio(audio, frames);
        return;
    }
    if (SDL_QueueAudio(audio->device, samples, (Uint32)(frames * PCM_FRAME_BYTES))) {
        ++audio->failures;
        drop_audio(audio, frames);
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        return;
    }
    if (!audio->first_nonzero) {
        for (size_t i = 0; i < frames * 2; ++i)
            if (samples[i]) {
                audio->first_nonzero = audio->enqueued_frames + i / 2 + 1;
                break;
            }
    }
    if (!audio->enqueued_frames) orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ENQUEUED);
    audio->enqueued_frames += frames;
    if (!audio->running && queued + frames >= START_FRAMES) {
        SDL_PauseAudioDevice(audio->device, 0);
        if (SDL_GetAudioDeviceStatus(audio->device) == SDL_AUDIO_PLAYING) {
            audio->running = 1;
            orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_STARTED);
        } else {
            ++audio->failures;
            orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        }
    }
}

static void audio_metrics(void *context, OrreAudioMetrics *summary) {
    SdlAudio *audio = context;
    const uint32_t queued = observe_audio(audio);
    summary->queued = (queued + ORRE_AI_BLOCK - 1) / ORRE_AI_BLOCK;
    summary->running = audio->running;
    summary->returned = audio->returned;
    summary->drained = audio->drained;
    summary->dropped_frames = audio->dropped_frames;
    summary->failures = audio->failures;
    audio->returned = audio->drained = audio->dropped_frames = audio->failures = 0;
}

static void stop_audio(void *context) {
    SdlAudio *audio = context;
    SDL_PauseAudioDevice(audio->device, 1);
    SDL_ClearQueuedAudio(audio->device);
    audio->running = audio->reported_pcm = 0;
    audio->enqueued_frames = audio->consumed_frames = audio->first_nonzero = 0;
}

static void dispose_audio(void *context) {
    SdlAudio *audio = context;
    SDL_CloseAudioDevice(audio->device);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    free(audio);
}

int orre_xd_audio_sdl_open(OrreAudioOutput *output, char *error, size_t capacity) {
    SDL_ClearError();
    if (!output || output->context) return fail(error, capacity, "音声の出力先が不正です。");
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) return fail(error, capacity, "SDL2の音声を初期化できませんでした。");
    SdlAudio *audio = calloc(1, sizeof *audio);
    const SDL_AudioSpec format = { .freq = ORRE_AI_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 512 };
    if (audio) audio->device = SDL_OpenAudioDevice(NULL, 0, &format, NULL, 0);
    if (!audio || !audio->device) {
        fail(error, capacity, "32 kHzステレオPCMの音声出力を開けませんでした。");
        free(audio);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return 0;
    }
    *output = (OrreAudioOutput){ .context = audio, .submit = submit_audio, .stop = stop_audio,
                                .dispose = dispose_audio, .metrics = audio_metrics };
    return 1;
}
