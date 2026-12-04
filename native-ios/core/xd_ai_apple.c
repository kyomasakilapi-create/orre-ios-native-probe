#include "xd_ai.h"
#include <AudioToolbox/AudioToolbox.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

// Submit 20 ms per AudioQueue buffer and keep 60 ms ready before playback.
enum { QUEUE_FRAMES = 4 * ORRE_AI_BLOCK, BUFFERS = 8, START_BUFFERS = 3, ALL_BUFFERS = (1u << BUFFERS) - 1 };
typedef struct {
    AudioQueueRef queue;
    AudioQueueBufferRef buffers[BUFFERS];
    atomic_uint available, audible;
    atomic_uint returned, drained;
    atomic_bool played_pcm, monitor_drain;
    int16_t staged[QUEUE_FRAMES * 2];
    size_t staged_frames;
    uint64_t retry_start_at;
    uint64_t running_check_at;
    int started, primed, failed, reported_pcm;
    unsigned failures, dropped_frames;
} AppleAudio;

static void completed(void *context, AudioQueueRef queue, AudioQueueBufferRef buffer) {
    (void)queue;
    AppleAudio *audio = context;
    for (unsigned i = 0; i < BUFFERS; ++i) {
        if (audio->buffers[i] == buffer) {
            const unsigned bit = 1u << i;
            if (atomic_fetch_and_explicit(&audio->audible, ~bit, memory_order_relaxed) & bit)
                atomic_store_explicit(&audio->played_pcm, true, memory_order_release);
            const unsigned previous = atomic_fetch_or_explicit(&audio->available, bit, memory_order_release);
            if ((previous | bit) == ALL_BUFFERS && atomic_load_explicit(&audio->monitor_drain, memory_order_relaxed))
                atomic_fetch_add_explicit(&audio->drained, 1, memory_order_relaxed);
            atomic_fetch_add_explicit(&audio->returned, 1, memory_order_relaxed);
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
        if (AudioQueueAllocateBuffer(audio->queue, sizeof audio->staged, &audio->buffers[i])) {
            AudioQueueDispose(audio->queue, true);
            audio->queue = NULL;
            return 0;
        }
    }
    atomic_store(&audio->available, ALL_BUFFERS);
    return 1;
}

static void enqueue(AppleAudio *audio) {
    const unsigned mask = atomic_load_explicit(&audio->available, memory_order_acquire);
    if (!mask) {
        audio->dropped_frames += QUEUE_FRAMES;
        return;
    }
    const unsigned i = (unsigned)__builtin_ctz(mask);
    const unsigned bit = 1u << i;
    atomic_fetch_and_explicit(&audio->available, ~bit, memory_order_acq_rel);
    AudioQueueBufferRef buffer = audio->buffers[i];
    memcpy(buffer->mAudioData, audio->staged, sizeof audio->staged);
    buffer->mAudioDataByteSize = sizeof audio->staged;
    if (!audio->reported_pcm) {
        for (size_t sample = 0; sample < QUEUE_FRAMES * 2; ++sample) {
            if (!audio->staged[sample]) continue;
            atomic_fetch_or_explicit(&audio->audible, bit, memory_order_relaxed);
            break;
        }
    }
    if (AudioQueueEnqueueBuffer(audio->queue, buffer, 0, NULL)) {
        ++audio->failures;
        audio->dropped_frames += QUEUE_FRAMES;
        atomic_fetch_and_explicit(&audio->audible, ~bit, memory_order_relaxed);
        atomic_fetch_or_explicit(&audio->available, bit, memory_order_release);
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
    } else if (!audio->primed) {
        audio->primed = 1;
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ENQUEUED);
    }
}

static void submit(void *context, const int16_t *samples, size_t frames) {
    AppleAudio *audio = context;
    if (audio->failed || !frames || frames > ORRE_AI_BLOCK) return;
    if (!audio->queue && !prepare(audio)) {
        audio->failed = 1;
        ++audio->failures;
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        return;
    }
    if (!audio->reported_pcm && atomic_load_explicit(&audio->played_pcm, memory_order_acquire)) {
        audio->reported_pcm = 1;
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_PLAYED_PCM);
    }
    const uint64_t now = orre_host_monotonic_ns(NULL);
    if (audio->started && now >= audio->running_check_at) {
        UInt32 running = 0, size = sizeof running;
        audio->running_check_at = now + UINT64_C(250000000);
        if (!AudioQueueGetProperty(audio->queue, kAudioQueueProperty_IsRunning, &running, &size) && !running) {
            audio->started = 0;
            atomic_store_explicit(&audio->monitor_drain, false, memory_order_relaxed);
        }
    }

    while (frames) {
        size_t count = QUEUE_FRAMES - audio->staged_frames;
        if (count > frames) count = frames;
        memcpy(audio->staged + audio->staged_frames * 2, samples, count * 2 * sizeof *samples);
        audio->staged_frames += count;
        samples += count * 2;
        frames -= count;
        if (audio->staged_frames == QUEUE_FRAMES) {
            enqueue(audio);
            audio->staged_frames = 0;
        }
    }
    // Prefill the first buffers before starting or restarting an underrun queue.
    const unsigned queued = BUFFERS - (unsigned)__builtin_popcount(atomic_load_explicit(&audio->available, memory_order_acquire));
    if (!audio->started && queued >= START_BUFFERS && now >= audio->retry_start_at) {
        if (AudioQueueStart(audio->queue, NULL)) {
            ++audio->failures;
            audio->retry_start_at = now + UINT64_C(250000000);
            orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        } else {
            audio->started = 1;
            atomic_store_explicit(&audio->monitor_drain, true, memory_order_relaxed);
            audio->running_check_at = now + UINT64_C(250000000);
            orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_STARTED);
        }
    }
}

static void metrics(void *context, OrreAudioMetrics *summary) {
    AppleAudio *audio = context;
    summary->queued = audio->queue ?
        BUFFERS - (unsigned)__builtin_popcount(atomic_load_explicit(&audio->available, memory_order_acquire)) : 0;
    summary->returned = atomic_exchange_explicit(&audio->returned, 0, memory_order_relaxed);
    summary->drained = atomic_exchange_explicit(&audio->drained, 0, memory_order_relaxed);
    summary->dropped_frames = audio->dropped_frames;
    summary->failures = audio->failures;
    summary->running = audio->started;
    audio->failures = 0;
    audio->dropped_frames = 0;
}

static void stop(void *context) {
    AppleAudio *audio = context;
    atomic_store_explicit(&audio->monitor_drain, false, memory_order_relaxed);
    if (audio->queue) AudioQueueDispose(audio->queue, true);
    audio->queue = NULL;
    atomic_store(&audio->available, 0);
    atomic_store(&audio->audible, 0);
    atomic_store(&audio->played_pcm, false);
    audio->staged_frames = 0;
    audio->started = 0;
    audio->primed = 0;
    audio->failed = 0;
    audio->retry_start_at = audio->running_check_at = 0;
    audio->reported_pcm = 0;
}

static void dispose(void *context) {
    AppleAudio *audio = context;
    stop(audio);
    free(audio);
}

OrreAudioOutput orre_ai_apple_output(void) {
    AppleAudio *audio = calloc(1, sizeof *audio);
    if (!audio) {
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        return (OrreAudioOutput){0};
    }
    atomic_init(&audio->available, 0);
    atomic_init(&audio->audible, 0);
    atomic_init(&audio->returned, 0);
    atomic_init(&audio->drained, 0);
    atomic_init(&audio->played_pcm, false);
    atomic_init(&audio->monitor_drain, false);
    return (OrreAudioOutput){audio, submit, stop, dispose, metrics};
}
