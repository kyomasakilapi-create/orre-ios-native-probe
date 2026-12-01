#include "xd_ai.h"
#include <AudioToolbox/AudioToolbox.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { BUFFERS = 6 };
typedef struct {
    AudioQueueRef queue;
    AudioQueueBufferRef buffers[BUFFERS];
    atomic_uint available;
    int started, failed;
} AppleAudio;

static void completed(void *context, AudioQueueRef queue, AudioQueueBufferRef buffer) {
    (void)queue;
    AppleAudio *audio = context;
    for (unsigned i = 0; i < BUFFERS; ++i) {
        if (audio->buffers[i] == buffer) {
            atomic_fetch_or_explicit(&audio->available, 1u << i, memory_order_release);
            return;
        }
    }
}

static int prepare(AppleAudio *audio) {
    const AudioStreamBasicDescription format = {
        .mSampleRate=ORRE_AI_RATE, .mFormatID=kAudioFormatLinearPCM,
        .mFormatFlags=kLinearPCMFormatFlagIsSignedInteger|kLinearPCMFormatFlagIsPacked,
        .mBytesPerPacket=4, .mFramesPerPacket=1, .mBytesPerFrame=4, .mChannelsPerFrame=2, .mBitsPerChannel=16,
    };
    if (AudioQueueNewOutput(&format, completed, audio, NULL, NULL, 0, &audio->queue)) return 0;
    for (unsigned i = 0; i < BUFFERS; ++i) {
        if (AudioQueueAllocateBuffer(audio->queue, ORRE_AI_BLOCK * 4, &audio->buffers[i])) {
            AudioQueueDispose(audio->queue, true);
            audio->queue = NULL;
            return 0;
        }
    }
    atomic_store(&audio->available, (1u << BUFFERS) - 1);
    return 1;
}

static void submit(void *context, const int16_t *samples, size_t frames) {
    AppleAudio *audio = context;
    if (audio->failed || frames > ORRE_AI_BLOCK) return;
    if (!audio->queue && !prepare(audio)) {
        audio->failed = 1;
        return;
    }
    unsigned mask = atomic_load_explicit(&audio->available, memory_order_acquire);
    if (!mask) return;
    unsigned i = (unsigned)__builtin_ctz(mask);
    atomic_fetch_and_explicit(&audio->available, ~(1u << i), memory_order_acquire);
    AudioQueueBufferRef buffer = audio->buffers[i];
    memcpy(buffer->mAudioData, samples, frames * 4);
    buffer->mAudioDataByteSize = (UInt32)(frames * 4);
    if (AudioQueueEnqueueBuffer(audio->queue, buffer, 0, NULL)) {
        atomic_fetch_or(&audio->available, 1u << i);
        return;
    }
    if (!audio->started && !AudioQueueStart(audio->queue, NULL)) audio->started = 1;
}

static void stop(void *context) {
    AppleAudio *audio = context;
    if (!audio->queue) return;
    AudioQueueDispose(audio->queue, true);
    audio->queue = NULL;
    atomic_store(&audio->available, 0);
    audio->started = 0;
}

static void dispose(void *context) {
    AppleAudio *audio = context;
    if (audio->queue) AudioQueueDispose(audio->queue, true);
    free(audio);
}

OrreAudioOutput orre_ai_apple_output(void) {
    AppleAudio *audio = calloc(1, sizeof *audio);
    if (!audio) return (OrreAudioOutput){0};
    atomic_init(&audio->available, 0);
    return (OrreAudioOutput){audio, submit, stop, dispose};
}
