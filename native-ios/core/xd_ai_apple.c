#include "xd_ai.h"
#include "xd_ai_apple.h"
#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <pthread/qos.h>
#include <TargetConditionals.h>
#include <limits.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum {
    BUFFERS = 24, TARGET_BUFFERS = 6, BT_MAX_TARGET = 12, RATE_MASK = (1u << 20) - 1, OUTPUT_SHIFT = 25,
    BUFFERS_PER_SECOND = 50, CHANNELS = 2, FRAME_BYTES = CHANNELS * sizeof(int16_t),
    INPUT_EXHAUSTED = -64001, QUEUE_STATE_ALLOC_FAILED = -108,
    MAX_CLOCK_PPM = 1500, CLOCK_UNIT = 1000000, FADE_FRAMES = 64,
};
static const uint32_t session_playable = UINT32_C(1) << 31;
static const uint64_t retry_interval = UINT64_C(250000000);
static const uint64_t bt_shortfall_interval = UINT64_C(20000000);
static const uint64_t bt_raise_interval = UINT64_C(5000000000);
static const uint64_t bt_stable_interval = UINT64_C(90000000000);
static atomic_uint_fast64_t session_snapshot;
static atomic_uint_fast64_t session_timing;
static atomic_bool output_muted;

void orre_ai_apple_set_output_muted(int muted) {
    atomic_store_explicit(&output_muted, muted != 0, memory_order_release);
}

typedef struct {
    AudioQueueBufferRef buffers[BUFFERS];
    unsigned capacity, refill_floor;
    atomic_uint target;
    atomic_uint available, audible;
    atomic_uint_fast64_t played_frames;
    atomic_uint returned, drained, low_events, shallow_returns, min_depth, window_min_depth;
    atomic_bool accepting, played_pcm, monitor_drain;
    dispatch_semaphore_t wake;
} QueueCallbacks;

typedef struct {
    AudioQueueRef queue;
    AudioConverterRef converter;
    QueueCallbacks *callbacks;
    dispatch_semaphore_t wake;
    atomic_uint phases;
    int16_t *staged;
    int16_t conversion_input[2][(ORRE_AI_BLOCK + 1) * CHANNELS];
    int16_t clock_previous[CHANNELS], last_pcm[CHANNELS];
    int32_t clock_phase, clock_ppm, clock_error_samples, clock_observations, clock_pending, clock_last_error;
    bool have_clock_previous, fade_in;
    unsigned input_buffer;
    uint32_t device_rate, queue_frames, staged_frames;
    uint32_t queue_rebuilds, dropped_frames, failures, returned, drained;
    uint32_t pending_report_frames;
    uint32_t low_events, reported_low_events, recovered, silence_buffers, min_depth, window_min_depth;
    bool refilling, applied_mute;
    unsigned target, output;
    OrreAudioSilence route_silence[ORRE_AUDIO_ROUTE_COUNT];
    OrreAudioDelay route_delay[ORRE_AUDIO_ROUTE_COUNT];
    uint64_t bt_below_since, bt_stable_since, bt_last_raise;
    bool bt_shortfall_reported;
    uint64_t output_samples, output_rail_positive, output_rail_negative;
    uint64_t route_dispose_ns, queue_prepare_ns, queue_start_ns;
    uint64_t first_pcm_ns, play_ns, refill_first_ns;
    uint32_t refill_silence, shallow_returns, pcm_enqueued;
    uint64_t last_pcm_enqueue_ns, pcm_enqueue_max_gap_ns;
    uint64_t queue_input_frames, queue_played_frames, queue_padding_frames, clock_update_at;
    uint64_t refill_last_ns, starved_ns, starvation_started;
    int32_t queue_status;
    uint64_t route, retry_at, running_check_at;
    int started, primed, reported_pcm, prepared_before, measure_output, playback_ended;
} AppleAudio;

static uint32_t timing_units(double seconds) {
    if (!(seconds >= 0) || seconds >= 6.5535) return UINT16_MAX;
    return (uint32_t)(seconds * 10000 + 0.5);
}

uint32_t orre_ai_apple_session_changed(uint32_t rate, int playable, unsigned output, double latency, double io) {
    const uint64_t current = atomic_load_explicit(&session_snapshot, memory_order_relaxed);
    uint32_t generation = (uint32_t)(current >> 32) + 1;
    if (!generation) generation = 1;
    if (output >= ORRE_AUDIO_ROUTE_COUNT) output = ORRE_AUDIO_ROUTE_OTHER;
    uint32_t device = (rate & RATE_MASK) | (output << OUTPUT_SHIFT);
    if (playable && rate && rate <= RATE_MASK) device |= session_playable;
    atomic_store_explicit(&session_timing, (uint64_t)generation << 32 | timing_units(latency) << 16 | timing_units(io),
                          memory_order_release);
    atomic_store_explicit(&session_snapshot, (uint64_t)generation << 32 | device, memory_order_release);
    return generation;
}

static unsigned playback_refill_floor(unsigned output) {
    return output == ORRE_AUDIO_ROUTE_A2DP ? 4 : 3;
}

static void completed(void *context, AudioQueueRef queue, AudioQueueBufferRef buffer) {
    (void)queue;
    QueueCallbacks *callbacks = context;
    if (!atomic_load_explicit(&callbacks->accepting, memory_order_acquire)) return;
    for (unsigned i = 0; i < callbacks->capacity; ++i) {
        if (callbacks->buffers[i] == buffer) {
            const unsigned bit = 1u << i;
            const unsigned frames = buffer->mAudioDataByteSize / FRAME_BYTES;
            if (atomic_fetch_and_explicit(&callbacks->audible, ~bit, memory_order_relaxed) & bit)
                atomic_store_explicit(&callbacks->played_pcm, true, memory_order_release);
            const unsigned previous = atomic_fetch_or_explicit(&callbacks->available, bit, memory_order_release);
            if (!(previous & bit) && atomic_load_explicit(&callbacks->monitor_drain, memory_order_relaxed)) {
                atomic_fetch_add_explicit(&callbacks->played_frames, frames, memory_order_relaxed);
                const unsigned before = callbacks->capacity - (unsigned)__builtin_popcount(previous);
                const unsigned depth = before - 1;
                if (!depth) atomic_fetch_add_explicit(&callbacks->drained, 1, memory_order_relaxed);
                if (depth < callbacks->refill_floor)
                    atomic_fetch_add_explicit(&callbacks->shallow_returns, 1, memory_order_relaxed);
                if (before == atomic_load_explicit(&callbacks->target, memory_order_relaxed))
                    atomic_fetch_add_explicit(&callbacks->low_events, 1, memory_order_relaxed);
                unsigned minimum = atomic_load_explicit(&callbacks->min_depth, memory_order_relaxed);
                while (depth < minimum && !atomic_compare_exchange_weak_explicit(
                    &callbacks->min_depth, &minimum, depth, memory_order_relaxed, memory_order_relaxed)) {}
                minimum = atomic_load_explicit(&callbacks->window_min_depth, memory_order_relaxed);
                while (depth < minimum && !atomic_compare_exchange_weak_explicit(
                    &callbacks->window_min_depth, &minimum, depth, memory_order_relaxed, memory_order_relaxed)) {}
            }
            atomic_fetch_add_explicit(&callbacks->returned, 1, memory_order_relaxed);
            if (callbacks->wake) dispatch_semaphore_signal(callbacks->wake);
            return;
        }
    }
}

static void remember_error(AppleAudio *audio, OSStatus error) {
    ++audio->failures;
    audio->queue_status = error;
}

static void phase(AppleAudio *audio, uint32_t value) {
    if (audio->wake)
        atomic_fetch_or_explicit(&audio->phases, 1u << (value - ORRE_XD_AUDIO_QUEUE_ENQUEUED), memory_order_release);
    else
        orre_xd_startup_checkpoint(value);
}

static void report_error(AppleAudio *audio, OSStatus error) {
    remember_error(audio, error);
    phase(audio, ORRE_XD_AUDIO_QUEUE_ERROR);
}

static void stop(void *context) {
    AppleAudio *audio = context;
    QueueCallbacks *callbacks = audio->callbacks;
    if (callbacks) atomic_store_explicit(&callbacks->accepting, false, memory_order_release);
    OSStatus disposal = 0;
    if (audio->queue) {
        // Immediate disposal also stops playback, with one synchronous framework call.
        disposal = AudioQueueDispose(audio->queue, true);
        if (disposal) remember_error(audio, disposal);
        audio->queue = NULL;
    }
    if (callbacks) {
        audio->queue_played_frames += atomic_load_explicit(&callbacks->played_frames, memory_order_relaxed);
        audio->returned += atomic_load_explicit(&callbacks->returned, memory_order_relaxed);
        audio->drained += atomic_load_explicit(&callbacks->drained, memory_order_relaxed);
        audio->low_events += atomic_load_explicit(&callbacks->low_events, memory_order_relaxed);
        audio->shallow_returns += atomic_load_explicit(&callbacks->shallow_returns, memory_order_relaxed);
        unsigned minimum = atomic_load_explicit(&callbacks->min_depth, memory_order_relaxed);
        if (minimum < audio->min_depth) audio->min_depth = minimum;
        minimum = atomic_load_explicit(&callbacks->window_min_depth, memory_order_relaxed);
        if (minimum < audio->window_min_depth) audio->window_min_depth = minimum;
        // A failed framework disposal does not prove that its user-data pointer was released.
        // Retire that callback state. It cannot mutate the next queue or reference the output.
        if (!disposal) {
            if (callbacks->wake) dispatch_release(callbacks->wake);
            free(callbacks);
        }
        audio->callbacks = NULL;
    }
    if (audio->converter) {
        AudioConverterDispose(audio->converter);
        audio->converter = NULL;
    }
    free(audio->staged);
    audio->staged = NULL;
    audio->dropped_frames += audio->staged_frames;
    audio->staged_frames = 0;
    audio->last_pcm_enqueue_ns = 0;
    audio->started = 0;
    audio->applied_mute = false;
    audio->refilling = false;
    audio->playback_ended = 0;
    audio->have_clock_previous = audio->fade_in = false;
    memset(audio->last_pcm, 0, sizeof audio->last_pcm);
    audio->clock_phase = audio->clock_ppm = audio->clock_error_samples = audio->clock_observations = 0;
    audio->clock_update_at = audio->starvation_started = 0;
    audio->clock_last_error = 0;
    audio->bt_stable_since = audio->bt_below_since = 0;
    audio->bt_shortfall_reported = false;
    audio->primed = 0;
    audio->retry_at = audio->running_check_at = 0;
    audio->reported_pcm = 0;
}

static void retry_queue(AppleAudio *audio, OSStatus error, uint64_t now) {
    stop(audio);
    report_error(audio, error);
    audio->retry_at = now + retry_interval;
}

static int sync_session(AppleAudio *audio) {
    const uint64_t route = atomic_load_explicit(&session_snapshot, memory_order_acquire);
    if (route != audio->route) {
        const uint64_t started = audio->measure_output && audio->queue ? orre_host_monotonic_ns(NULL) : 0;
        stop(audio);
        if (started) audio->route_dispose_ns += orre_host_monotonic_ns(NULL) - started;
        audio->route = route;
        audio->first_pcm_ns = audio->play_ns = 0;
        audio->device_rate = (uint32_t)route & RATE_MASK;
        audio->target = TARGET_BUFFERS;
        audio->bt_last_raise = 0;
        audio->output = ((uint32_t)route >> OUTPUT_SHIFT) & 3u;
    }
    // The macOS runner has no AVAudioSession and uses its existing 32 kHz stream.
    return !route || ((uint32_t)route & session_playable) != 0;
}

static AudioStreamBasicDescription pcm_format(uint32_t rate) {
    return (AudioStreamBasicDescription){
        .mSampleRate = rate, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
        .mBytesPerPacket = FRAME_BYTES, .mFramesPerPacket = 1, .mBytesPerFrame = FRAME_BYTES,
        .mChannelsPerFrame = CHANNELS, .mBitsPerChannel = 16,
    };
}

static OSStatus prepare_converter(AppleAudio *audio, const AudioStreamBasicDescription *output) {
    if (audio->device_rate == ORRE_AI_RATE) return 0;
    const AudioStreamBasicDescription input = pcm_format(ORRE_AI_RATE);
    const OSStatus error = AudioConverterNew(&input, output, &audio->converter);
    if (error) return error;
    UInt32 prime = kConverterPrimeMethod_None;
    // Some converters only support their default priming behavior.
    AudioConverterSetProperty(audio->converter, kAudioConverterPrimeMethod, sizeof prime, &prime);
    return 0;
}

static OSStatus prepare(AppleAudio *audio) {
    const AudioStreamBasicDescription output = pcm_format(audio->device_rate);
    OSStatus error = prepare_converter(audio, &output);
    if (error) return error;
    audio->queue_frames = (audio->device_rate + BUFFERS_PER_SECOND / 2) / BUFFERS_PER_SECOND;
    if (!audio->queue_frames) audio->queue_frames = 1;
    audio->staged = malloc(audio->queue_frames * FRAME_BYTES);
    if (!audio->staged) return QUEUE_STATE_ALLOC_FAILED;
    QueueCallbacks *callbacks = calloc(1, sizeof *callbacks);
    if (!callbacks) return QUEUE_STATE_ALLOC_FAILED;
    audio->callbacks = callbacks;
    atomic_init(&callbacks->target, audio->target);
    callbacks->capacity = audio->wake && audio->output == ORRE_AUDIO_ROUTE_A2DP ? BT_MAX_TARGET + 1 : audio->target + 2;
    callbacks->refill_floor = playback_refill_floor(audio->output);
    callbacks->wake = audio->wake;
    if (callbacks->wake) dispatch_retain(callbacks->wake);
    atomic_init(&callbacks->available, 0);
    atomic_init(&callbacks->audible, 0);
    atomic_init(&callbacks->played_frames, 0);
    atomic_init(&callbacks->returned, 0);
    atomic_init(&callbacks->drained, 0);
    atomic_init(&callbacks->low_events, 0);
    atomic_init(&callbacks->shallow_returns, 0);
    atomic_init(&callbacks->min_depth, BUFFERS + 1);
    atomic_init(&callbacks->window_min_depth, BUFFERS + 1);
    atomic_init(&callbacks->accepting, false);
    atomic_init(&callbacks->played_pcm, false);
    atomic_init(&callbacks->monitor_drain, false);
    error = AudioQueueNewOutput(&output, completed, callbacks, NULL, NULL, 0, &audio->queue);
    if (error) return error;
    for (unsigned i = 0; i < callbacks->capacity; ++i) {
        error = AudioQueueAllocateBuffer(audio->queue, audio->queue_frames * FRAME_BYTES, &audio->callbacks->buffers[i]);
        if (error) return error;
    }
    atomic_store(&audio->callbacks->available, (1u << callbacks->capacity) - 1);
    atomic_store_explicit(&audio->callbacks->accepting, true, memory_order_release);
    if (audio->prepared_before) ++audio->queue_rebuilds;
    audio->prepared_before = 1;
    return 0;
}

static bool enqueue(AppleAudio *audio, bool silence) {
    const unsigned mask = atomic_load_explicit(&audio->callbacks->available, memory_order_acquire);
    if (!mask) {
        if (!silence) audio->dropped_frames += audio->queue_frames;
        return false;
    }
    const unsigned i = (unsigned)__builtin_ctz(mask);
    const unsigned bit = 1u << i;
    atomic_fetch_and_explicit(&audio->callbacks->available, ~bit, memory_order_acq_rel);
    AudioQueueBufferRef buffer = audio->callbacks->buffers[i];
    const uint32_t bytes = audio->queue_frames * FRAME_BYTES;
    if (silence) {
        memset(buffer->mAudioData, 0, bytes);
        if (audio->wake) {
            int16_t *destination = buffer->mAudioData;
            const unsigned fade = audio->queue_frames < FADE_FRAMES ? audio->queue_frames : FADE_FRAMES;
            for (unsigned i = 0; i < fade; ++i)
                for (unsigned ch = 0; ch < CHANNELS; ++ch)
                    destination[i * CHANNELS + ch] = audio->last_pcm[ch] * (int)(fade - 1 - i) / (int)fade;
        }
    } else {
        memcpy(buffer->mAudioData, audio->staged, bytes);
        if (audio->fade_in) {
            int16_t *destination = buffer->mAudioData;
            const unsigned fade = audio->queue_frames < FADE_FRAMES ? audio->queue_frames : FADE_FRAMES;
            for (unsigned i = 0; i < fade; ++i)
                for (unsigned ch = 0; ch < CHANNELS; ++ch)
                    destination[i * CHANNELS + ch] = destination[i * CHANNELS + ch] * (int)(i + 1) / (int)fade;
        }
    }
    buffer->mAudioDataByteSize = bytes;
    if (!silence && !audio->reported_pcm) {
        for (uint32_t sample = 0; sample < audio->queue_frames * CHANNELS; ++sample) {
            if (!audio->staged[sample]) continue;
            atomic_fetch_or_explicit(&audio->callbacks->audible, bit, memory_order_relaxed);
            break;
        }
    }
    const OSStatus error = AudioQueueEnqueueBuffer(audio->queue, buffer, 0, NULL);
    if (error) {
        if (!silence) audio->dropped_frames += audio->queue_frames;
        atomic_fetch_and_explicit(&audio->callbacks->audible, ~bit, memory_order_relaxed);
        atomic_fetch_or_explicit(&audio->callbacks->available, bit, memory_order_release);
        report_error(audio, error);
        return false;
    }
    if (silence) {
        audio->queue_padding_frames += audio->queue_frames;
        memset(audio->last_pcm, 0, sizeof audio->last_pcm);
        audio->fade_in = audio->wake != NULL;
    } else {
        memcpy(audio->last_pcm, audio->staged + (audio->queue_frames - 1) * CHANNELS, sizeof audio->last_pcm);
        audio->fade_in = false;
        if (audio->starvation_started) {
            audio->starved_ns += orre_host_monotonic_ns(NULL) - audio->starvation_started;
            audio->starvation_started = 0;
        }
    }
    if (!silence && audio->measure_output) {
        const uint64_t now = orre_host_monotonic_ns(NULL);
        const uint64_t previous = audio->last_pcm_enqueue_ns;
        if (previous && now >= previous && now - previous > audio->pcm_enqueue_max_gap_ns)
            audio->pcm_enqueue_max_gap_ns = now - previous;
        audio->last_pcm_enqueue_ns = now;
        ++audio->pcm_enqueued;
    }
    if (!audio->primed && !silence) {
        audio->primed = 1;
        if (audio->measure_output) audio->first_pcm_ns = audio->last_pcm_enqueue_ns;
        phase(audio, ORRE_XD_AUDIO_QUEUE_ENQUEUED);
    }
    return true;
}

static void stage(AppleAudio *audio, uint32_t frames) {
    if (audio->measure_output) {
        const int16_t *pcm = audio->staged + audio->staged_frames * CHANNELS;
        const uint32_t samples = frames * CHANNELS;
        uint32_t positive = 0, negative = 0;
        for (uint32_t i = 0; i < samples; ++i) {
            positive += pcm[i] == INT16_MAX;
            negative += pcm[i] == INT16_MIN;
        }
        audio->output_samples += samples;
        audio->output_rail_positive += positive;
        audio->output_rail_negative += negative;
    }
    audio->staged_frames += frames;
    if (audio->staged_frames == audio->queue_frames) {
        enqueue(audio, false);
        audio->staged_frames = 0;
    }
}

typedef struct {
    const int16_t *samples;
    UInt32 frames;
} ConverterInput;

static OSStatus converter_input(AudioConverterRef converter, UInt32 *packets, AudioBufferList *data,
                              AudioStreamPacketDescription **descriptions, void *context) {
    (void)converter;
    ConverterInput *input = context;
    if (descriptions) *descriptions = NULL;
    const UInt32 count = input->frames < *packets ? input->frames : *packets;
    *packets = count;
    data->mNumberBuffers = 1;
    data->mBuffers[0] = (AudioBuffer){CHANNELS, count * FRAME_BYTES, count ? (void *)input->samples : NULL};
    input->samples += count * CHANNELS;
    input->frames -= count;
    // A temporary empty input is not end-of-stream. Keep the converter history for the next DMA block.
    return count ? 0 : INPUT_EXHAUSTED;
}

static OSStatus convert(AppleAudio *audio, const int16_t *samples, UInt32 frames) {
    // Keep the previous callback's bytes alive until the converter has read the next buffer.
    audio->input_buffer ^= 1u;
    int16_t *stable = audio->conversion_input[audio->input_buffer];
    memcpy(stable, samples, frames * FRAME_BYTES);
    ConverterInput input = {stable, frames};
    for (;;) {
        UInt32 count = audio->queue_frames - audio->staged_frames;
        AudioBufferList output = {1, {{CHANNELS, count * FRAME_BYTES, audio->staged + audio->staged_frames * CHANNELS}}};
        const OSStatus error = AudioConverterFillComplexBuffer(audio->converter, converter_input, &input, &count, &output, NULL);
        if (error && error != INPUT_EXHAUSTED) return error;
        stage(audio, count);
        if (error == INPUT_EXHAUSTED || !count) return 0;
    }
}

static unsigned queue_depth(const AppleAudio *audio) {
    return audio->callbacks->capacity - (unsigned)__builtin_popcount(
        atomic_load_explicit(&audio->callbacks->available, memory_order_acquire));
}

static unsigned queue_limit(const AppleAudio *audio) {
    return audio->wake && audio->output == ORRE_AUDIO_ROUTE_A2DP ? audio->target + 1 : audio->callbacks->capacity;
}

static void set_queue_target(AppleAudio *audio, unsigned target) {
    audio->target = target;
    atomic_store_explicit(&audio->callbacks->target, target, memory_order_relaxed);
    audio->clock_error_samples = audio->clock_observations = 0;
    audio->clock_update_at = 0;
}

static void observe_bluetooth_depth(AppleAudio *audio, uint64_t now, bool padded) {
    if (!audio->wake || audio->output != ORRE_AUDIO_ROUTE_A2DP || !audio->started) return;
    OrreAudioDelay *delay = &audio->route_delay[ORRE_AUDIO_ROUTE_A2DP];
    if (!padded && queue_depth(audio) >= audio->target) {
        audio->bt_below_since = 0;
        audio->bt_shortfall_reported = false;
        if (!audio->bt_stable_since) audio->bt_stable_since = now;
        if (audio->target > TARGET_BUFFERS && now - audio->bt_stable_since >= bt_stable_interval) {
            set_queue_target(audio, audio->target - 1);
            audio->bt_stable_since = now;
            ++delay->lowered;
        }
        return;
    }
    if (!audio->bt_below_since) audio->bt_below_since = now;
    const bool sustained = now - audio->bt_below_since >= bt_shortfall_interval;
    if (!padded && (!sustained || audio->bt_shortfall_reported)) return;
    if (!audio->bt_shortfall_reported) ++delay->target_misses;
    audio->bt_shortfall_reported = true;
    audio->bt_stable_since = 0;
    // Change only the amount of real PCM admitted. Existing PCM stays in order.
    if (audio->target < BT_MAX_TARGET &&
        (!audio->bt_last_raise || now - audio->bt_last_raise >= bt_raise_interval)) {
        set_queue_target(audio, audio->target + 1);
        audio->bt_last_raise = now;
        if (padded) ++delay->raised_for_silence;
        else ++delay->raised_for_miss;
    }
}

// Slowly steer the guest PCM towards the hardware queue with headroom for the next return.
static void update_clock(AppleAudio *audio, uint64_t now) {
    if (!audio->wake || !audio->started) return;
    const int goal = audio->target + 1;
    const int queued_blocks = audio->clock_pending > 4 ? (audio->clock_pending - 4) / 4 : 0;
    audio->clock_error_samples += goal - (int)queue_depth(audio) - queued_blocks;
    ++audio->clock_observations;
    if (!audio->clock_update_at) audio->clock_update_at = now + UINT64_C(1000000000);
    if (now < audio->clock_update_at) return;
    const int adjustment = 350 * audio->clock_error_samples / audio->clock_observations;
    audio->clock_last_error = 1000 * audio->clock_error_samples / audio->clock_observations;
    // Positive values stretch PCM. Bleed the integral back towards zero at the target.
    int ppm = (audio->clock_ppm * 7) / 8 + adjustment;
    if (ppm > MAX_CLOCK_PPM) ppm = MAX_CLOCK_PPM;
    if (ppm < -MAX_CLOCK_PPM) ppm = -MAX_CLOCK_PPM;
    audio->clock_ppm = ppm;
    audio->clock_error_samples = audio->clock_observations = 0;
    audio->clock_update_at = now + UINT64_C(1000000000);
}

static unsigned steer_pcm(AppleAudio *audio, const int16_t *input, unsigned frames, int16_t *output) {
    unsigned count = 0;
    const int step = CLOCK_UNIT - audio->clock_ppm;
    for (unsigned i = 0; i < frames; ++i, input += CHANNELS) {
        if (!audio->have_clock_previous) {
            memcpy(audio->clock_previous, input, sizeof audio->clock_previous);
            audio->have_clock_previous = true;
            audio->clock_phase = CLOCK_UNIT;
        }
        for (; audio->clock_phase <= CLOCK_UNIT; audio->clock_phase += step) {
            const int64_t fraction = audio->clock_phase;
            for (unsigned ch = 0; ch < CHANNELS; ++ch)
                output[count * CHANNELS + ch] = (int16_t)(
                    (audio->clock_previous[ch] * (CLOCK_UNIT - fraction) + input[ch] * fraction) / CLOCK_UNIT);
            ++count;
        }
        audio->clock_phase -= CLOCK_UNIT;
        memcpy(audio->clock_previous, input, sizeof audio->clock_previous);
    }
    return count;
}

static void refill(AppleAudio *audio) {
    if (!audio->started && !audio->refilling) return;
    // A temporarily shallow queue still has real PCM to play. Pad only near starvation.
    const unsigned playing_minimum = playback_refill_floor(audio->output);
    const unsigned minimum = audio->started ? playing_minimum : audio->target;
    const unsigned recovery = audio->started ? minimum + 1 : audio->target;
    if (audio->wake) {
        // A shallow queue is still playable. The worker only pads a fully drained queue.
        if (!audio->started || queue_depth(audio) != 0 || audio->starvation_started) return;
        if (!enqueue(audio, true)) return;
        const uint64_t now = orre_host_monotonic_ns(NULL);
        observe_bluetooth_depth(audio, now, true);
        if (!audio->starvation_started) audio->starvation_started = now;
        if (!audio->refill_first_ns) audio->refill_first_ns = now;
        audio->refill_last_ns = now;
        ++audio->refill_silence;
        ++audio->silence_buffers;
        OrreAudioSilence *route = &audio->route_silence[audio->output];
        if (!route->count) route->first_ns = now;
        route->last_ns = now;
        ++route->count;
        return;
    }
    if (queue_depth(audio) >= minimum) return;
    audio->refilling = true;
    unsigned inserted = 0;
    uint64_t first_ns = 0, last_ns = 0;
    // The consumer can return a buffer during refill. Limit work per DMA call.
    while (inserted < recovery && queue_depth(audio) < recovery && enqueue(audio, true)) {
        last_ns = orre_host_monotonic_ns(NULL);
        if (!inserted) first_ns = last_ns;
        ++inserted;
    }
    if (inserted) {
        audio->silence_buffers += inserted;
        if (!audio->refill_first_ns) audio->refill_first_ns = first_ns;
        audio->refill_silence += inserted;
        OrreAudioSilence *route = &audio->route_silence[audio->output];
        if (!route->count) route->first_ns = first_ns;
        route->last_ns = last_ns;
        route->count += inserted;
        orre_ai_trace_silence(audio->output, inserted, first_ns, last_ns);
    }
    if (queue_depth(audio) >= recovery) {
        audio->refilling = false;
        ++audio->recovered;
    }
}

static bool update_output_gain(AppleAudio *audio) {
    const bool mute = atomic_load_explicit(&output_muted, memory_order_acquire);
    if (mute == audio->applied_mute) return true;
    // This gain also applies to PCM enqueued before the notification.
    const OSStatus error = AudioQueueSetParameter(audio->queue, kAudioQueueParam_Volume, mute ? 0.0f : 1.0f);
    if (!error) audio->applied_mute = mute;
    else if (audio->queue_status != error) report_error(audio, error);
    return !error;
}

static void submit(void *context, const int16_t *samples, size_t frames) {
    AppleAudio *audio = context;
    if (!frames || frames > ORRE_AI_BLOCK || !sync_session(audio)) return;
    const uint64_t now = orre_host_monotonic_ns(NULL);
    if (!audio->queue) {
        if (now < audio->retry_at) return;
        const OSStatus error = prepare(audio);
        if (audio->measure_output) audio->queue_prepare_ns += orre_host_monotonic_ns(NULL) - now;
        if (error) {
            retry_queue(audio, error, now);
            return;
        }
    }
    const bool mute_ready = update_output_gain(audio);
    if (!audio->reported_pcm && atomic_load_explicit(&audio->callbacks->played_pcm, memory_order_acquire)) {
        audio->reported_pcm = 1;
        phase(audio, ORRE_XD_AUDIO_QUEUE_PLAYED_PCM);
    }
    if (audio->started && now >= audio->running_check_at) {
        UInt32 running = 0, size = sizeof running;
        audio->running_check_at = now + retry_interval;
        const OSStatus error = AudioQueueGetProperty(audio->queue, kAudioQueueProperty_IsRunning, &running, &size);
        if (error) {
            retry_queue(audio, error, now);
            return;
        }
        if (!running) {
            audio->refilling = true;
            audio->started = 0;
            audio->playback_ended = 1;
            audio->bt_stable_since = audio->bt_below_since = 0;
            audio->bt_shortfall_reported = false;
            atomic_store_explicit(&audio->callbacks->monitor_drain, false, memory_order_relaxed);
        }
    }

    if (audio->wake) audio->queue_input_frames += frames;
    int16_t steered[(ORRE_AI_BLOCK + 1) * CHANNELS];
    if (audio->wake) {
        update_clock(audio, now);
        frames = steer_pcm(audio, samples, (unsigned)frames, steered);
        samples = steered;
    }
    if (audio->converter) {
        const OSStatus error = convert(audio, samples, (UInt32)frames);
        if (error) {
            retry_queue(audio, error, now);
            return;
        }
    } else {
        while (frames) {
            size_t count = audio->queue_frames - audio->staged_frames;
            if (count > frames) count = frames;
            memcpy(audio->staged + audio->staged_frames * CHANNELS, samples, count * FRAME_BYTES);
            stage(audio, (uint32_t)count);
            samples += count * CHANNELS;
            frames -= count;
        }
    }

    if (!audio->wake) refill(audio);
    const unsigned prime = audio->wake ? queue_limit(audio) : audio->target;
    if (!audio->started && mute_ready &&
        queue_depth(audio) >= prime && now >= audio->retry_at) {
        const uint64_t started = audio->measure_output ? orre_host_monotonic_ns(NULL) : 0;
        atomic_store_explicit(&audio->callbacks->monitor_drain, true, memory_order_relaxed);
        const OSStatus error = AudioQueueStart(audio->queue, NULL);
        if (started) audio->queue_start_ns += orre_host_monotonic_ns(NULL) - started;
        if (error) {
            retry_queue(audio, error, now);
        } else {
            audio->started = 1;
            if (audio->measure_output) audio->play_ns = orre_host_monotonic_ns(NULL);
            audio->running_check_at = now + retry_interval;
            if (audio->playback_ended) {
                ++audio->recovered;
                audio->playback_ended = 0;
            }
            phase(audio, ORRE_XD_AUDIO_QUEUE_STARTED);
        }
    }
}

static uint32_t device_held_us(const AppleAudio *audio, unsigned queued) {
    if (!audio->device_rate) return 0;
    // The callback only reports whole returned buffers. This counts a playing buffer in full.
    const uint64_t frames = (uint64_t)queued * audio->queue_frames + audio->staged_frames;
    return (uint32_t)(frames * CLOCK_UNIT / audio->device_rate);
}

static uint32_t pcm_us(unsigned frames) {
    return (uint32_t)((uint64_t)frames * CLOCK_UNIT / ORRE_AI_RATE);
}

static void measure_queue_delay(AppleAudio *audio, unsigned queued) {
    if (!audio->queue || !audio->device_rate) return;
    OrreAudioDelay *delay = &audio->route_delay[audio->output];
    const uint32_t generation = (uint32_t)(audio->route >> 32);
    if (delay->generation != generation) delay->timing_available = 0;
    delay->generation = generation;
    delay->target = audio->target;
    delay->app_us = device_held_us(audio, queued) + pcm_us(audio->pending_report_frames);
    const uint64_t timing = atomic_load_explicit(&session_timing, memory_order_acquire);
    const uint32_t output = (timing >> 16) & UINT16_MAX, io = timing & UINT16_MAX;
    if (generation && (timing >> 32) == generation && output != UINT16_MAX && io != UINT16_MAX) {
        delay->output_us = output * 100;
        delay->io_us = io * 100;
        delay->timing_available = 1;
    }
}

static void metrics(void *context, OrreAudioMetrics *summary) {
    AppleAudio *audio = context;
    // Collecting a report must not stop or dispose a queue on the render path.
    const uint64_t route = audio->queue ? audio->route :
        atomic_load_explicit(&session_snapshot, memory_order_acquire);
    summary->queued = audio->queue ?
        queue_depth(audio) : 0;
    summary->target_buffers = audio->target ? audio->target : TARGET_BUFFERS;
    memcpy(summary->route_silence, audio->route_silence, sizeof summary->route_silence);
    measure_queue_delay(audio, summary->queued);
    memcpy(summary->route_delay, audio->route_delay, sizeof summary->route_delay);
    summary->low_events = audio->low_events;
    unsigned minimum = audio->min_depth;
    if (audio->callbacks) {
        summary->low_events += atomic_load_explicit(&audio->callbacks->low_events, memory_order_relaxed);
        unsigned current = atomic_load_explicit(&audio->callbacks->min_depth, memory_order_relaxed);
        if (current < minimum) minimum = current;
    }
    summary->minimum_buffers = minimum <= BUFFERS ? (int32_t)minimum : -1;
    summary->recoveries = audio->recovered;
    summary->silence_buffers = audio->silence_buffers;
    summary->window_target_crossings = summary->low_events - audio->reported_low_events;
    audio->reported_low_events = summary->low_events;
    unsigned window_minimum = audio->window_min_depth;
    if (audio->callbacks) {
        const unsigned current = atomic_exchange_explicit(
            &audio->callbacks->window_min_depth, BUFFERS + 1, memory_order_relaxed);
        if (current < window_minimum) window_minimum = current;
    }
    audio->window_min_depth = BUFFERS + 1;
    summary->window_minimum_buffers = window_minimum <= BUFFERS ? (int32_t)window_minimum : -1;
    summary->queue_first_pcm_ns = audio->first_pcm_ns;
    summary->queue_play_ns = audio->play_ns;
    summary->refill_first_ns = audio->refill_first_ns;
    summary->refill_silence = audio->refill_silence;
    summary->refilling = audio->refilling;
    audio->refill_first_ns = 0;
    audio->refill_silence = 0;
    summary->pcm_enqueued = audio->pcm_enqueued;
    summary->pcm_enqueue_max_gap_ns = audio->pcm_enqueue_max_gap_ns;
    audio->pcm_enqueued = 0;
    audio->pcm_enqueue_max_gap_ns = 0;
    summary->returned = audio->returned;
    summary->drained = audio->drained;
    summary->window_shallow_returns = audio->shallow_returns;
    if (audio->callbacks) {
        summary->returned += atomic_exchange_explicit(&audio->callbacks->returned, 0, memory_order_relaxed);
        summary->drained += atomic_exchange_explicit(&audio->callbacks->drained, 0, memory_order_relaxed);
        summary->window_shallow_returns += atomic_exchange_explicit(
            &audio->callbacks->shallow_returns, 0, memory_order_relaxed);
    }
    audio->returned = audio->drained = audio->shallow_returns = 0;
    summary->dropped_frames = audio->dropped_frames;
    summary->failures = audio->failures;
    summary->running = audio->started;
    summary->device_rate = route ? (uint32_t)route & RATE_MASK : ORRE_AI_RATE;
    summary->queue_rebuilds = audio->queue_rebuilds;
    summary->session_generation = (uint32_t)(route >> 32);
    summary->queue_status = audio->queue_status;
    summary->output_path = !audio->queue ? ORRE_AUDIO_OUTPUT_UNAVAILABLE :
        audio->converter ? ORRE_AUDIO_OUTPUT_CONVERTED : ORRE_AUDIO_OUTPUT_DIRECT;
    summary->output_samples = audio->output_samples;
    summary->queue_input_frames = audio->queue_input_frames;
    summary->queue_played_frames = audio->queue_played_frames;
    if (audio->callbacks) summary->queue_played_frames += atomic_exchange_explicit(
        &audio->callbacks->played_frames, 0, memory_order_relaxed);
    summary->queue_padding_frames = audio->queue_padding_frames;
    summary->queue_starved_ns = audio->starved_ns;
    if (audio->starvation_started) {
        const uint64_t now = orre_host_monotonic_ns(NULL);
        summary->queue_starved_ns += now - audio->starvation_started;
        audio->starvation_started = now;
    }
    summary->output_clock_ppm = audio->clock_ppm;
    summary->output_clock_limit_ppm = audio->wake ? MAX_CLOCK_PPM : 0;
    summary->output_clock_error_millibuffers = audio->clock_last_error;
    summary->output_rail_positive = audio->output_rail_positive;
    summary->output_rail_negative = audio->output_rail_negative;
    summary->route_dispose_ns = audio->route_dispose_ns;
    summary->queue_prepare_ns = audio->queue_prepare_ns;
    summary->queue_start_ns = audio->queue_start_ns;
    audio->route_dispose_ns = audio->queue_prepare_ns = audio->queue_start_ns = 0;
    audio->output_samples = audio->output_rail_positive = audio->output_rail_negative = 0;
    audio->queue_input_frames = audio->queue_played_frames = audio->queue_padding_frames = audio->starved_ns = 0;
    audio->failures = 0;
    audio->dropped_frames = 0;
    audio->queue_rebuilds = 0;
}

static void dispose(void *context) {
    AppleAudio *audio = context;
    stop(audio);
    free(audio);
}

enum {
    PCM_RING_BLOCKS = 32, RESUME_FADE_FRAMES = ORRE_AI_RATE * 8 / 1000,
    RESUME_SEARCH_FRAMES = ORRE_AI_BLOCK, RESUME_MAX_US = 150000,
};
static const uint64_t resume_excess_time = UINT64_C(2000000000);
static const uint64_t resume_window = UINT64_C(5000000000);
typedef struct {
    int16_t samples[ORRE_AI_BLOCK * CHANNELS];
    size_t frames;
} PcmBlock;

typedef struct {
    AppleAudio sink;
    pthread_t thread;
    pthread_mutex_t input, device;
    PcmBlock ring[PCM_RING_BLOCKS];
    unsigned head, count, overflows;
    uint32_t resume_generation, resume_count, resume_omitted;
    uint64_t resume_at, resume_excess_at;
    OrreAudioResume resume[ORRE_AUDIO_RESUME_HISTORY];
    bool reset, quit;
    OrreAudioMetrics recent; // Accessed only by the guest's metrics reader.
} AppleOutput;

// The caller holds input. Only the output worker can consume or splice these samples.
static unsigned input_frames(const AppleOutput *output) {
    unsigned frames = 0;
    for (unsigned i = 0; i < output->count; ++i)
        frames += output->ring[(output->head + i) % PCM_RING_BLOCKS].frames;
    return frames;
}

static unsigned splice_pending_pcm(AppleOutput *output, unsigned frames, unsigned required) {
    int16_t pcm[PCM_RING_BLOCKS * ORRE_AI_BLOCK * CHANNELS];
    unsigned copied = 0;
    for (unsigned i = 0; i < output->count; ++i) {
        const PcmBlock *block = &output->ring[(output->head + i) % PCM_RING_BLOCKS];
        memcpy(pcm + copied * CHANNELS, block->samples, block->frames * FRAME_BYTES);
        copied += block->frames;
    }
    unsigned cut = required;
    unsigned best = UINT_MAX;
    for (unsigned offset = required; offset < required + RESUME_SEARCH_FRAMES &&
                         offset + RESUME_FADE_FRAMES <= frames; ++offset) {
        unsigned score = 0;
        // Favor quiet PCM throughout the start of the incoming overlap, in both channels.
        for (unsigned i = 0; i < RESUME_FADE_FRAMES; i += 8)
            for (unsigned channel = 0; channel < CHANNELS; ++channel)
                score += abs(pcm[(offset + i) * CHANNELS + channel]);
        if (score < best) {
            best = score;
            cut = offset;
        }
    }
    const int ramp = RESUME_FADE_FRAMES - 1;
    for (int i = ramp; i >= 0; --i) {
        for (unsigned channel = 0; channel < CHANNELS; ++channel) {
            const unsigned incoming = (cut + i) * CHANNELS + channel;
            const int mixed = pcm[i * CHANNELS + channel] * (ramp - i) + pcm[incoming] * i;
            pcm[incoming] = (int16_t)(mixed / ramp);
        }
    }
    output->head = output->count = 0;
    for (unsigned i = cut; i < frames; i += ORRE_AI_BLOCK) {
        PcmBlock *block = &output->ring[output->count++];
        block->frames = frames - i < ORRE_AI_BLOCK ? frames - i : ORRE_AI_BLOCK;
        memcpy(block->samples, pcm + i * CHANNELS, block->frames * FRAME_BYTES);
    }
    return cut;
}

static void observe_bluetooth_resume(AppleOutput *output, bool playable, uint64_t now) {
    const AppleAudio *sink = &output->sink;
    const uint32_t generation = (uint32_t)(sink->route >> 32);
    OrreAudioResume *record = output->resume_count ? &output->resume[output->resume_count - 1] : NULL;
    const bool changed = generation != output->resume_generation;
    if (changed) {
        if (record && record->status == ORRE_AUDIO_RESUME_WATCHING) record->status = ORRE_AUDIO_RESUME_ENDED;
        const bool had_session = output->resume_generation != 0;
        output->resume_generation = generation;
        output->resume_at = output->resume_excess_at = 0;
        if (!had_session || !playable || sink->output != ORRE_AUDIO_ROUTE_A2DP) return;
        if (output->resume_count == ORRE_AUDIO_RESUME_HISTORY) {
            memmove(output->resume, output->resume + 1, sizeof output->resume - sizeof *record);
            --output->resume_count;
            ++output->resume_omitted;
        }
        record = &output->resume[output->resume_count++];
        *record = (OrreAudioResume){.generation = generation};
        output->resume_at = now;
    }
    if (!output->resume_at || record->status != ORRE_AUDIO_RESUME_WATCHING) return;
    const unsigned frames = input_frames(output);
    const uint32_t device_us = device_held_us(sink, sink->queue ? queue_depth(sink) : 0);
    const uint32_t held_us = device_us + pcm_us(frames);
    if (changed) record->before_us = held_us;
    record->after_us = held_us;
    record->elapsed_us = (uint32_t)((now - output->resume_at) / 1000);
    if (now - output->resume_at >= resume_window) {
        record->status = ORRE_AUDIO_RESUME_ENDED;
        return;
    }
    const uint32_t target_us = sink->target * (CLOCK_UNIT / BUFFERS_PER_SECOND);
    if (!sink->started || held_us <= target_us) {
        output->resume_excess_at = 0;
        return;
    }
    if (!output->resume_excess_at) output->resume_excess_at = now;
    if (now - output->resume_excess_at < resume_excess_time) return;

    // Queued AudioQueue PCM is already committed. Preserve enough pending PCM for an 8 ms crossfade.
    const uint32_t minimum_us = device_us + pcm_us(RESUME_FADE_FRAMES);
    if (minimum_us > RESUME_MAX_US) return;
    uint32_t budget = target_us > RESUME_MAX_US ? RESUME_MAX_US : target_us;
    if (budget < minimum_us) budget = minimum_us;
    const unsigned keep = (uint64_t)(budget - device_us) * ORRE_AI_RATE / CLOCK_UNIT;
    if (frames < keep + ORRE_AI_BLOCK) return;

    const unsigned discarded = splice_pending_pcm(output, frames, frames - keep);
    record->before_us = held_us;
    record->after_us = device_us + pcm_us(frames - discarded);
    record->discarded_us = pcm_us(discarded);
    record->status = ORRE_AUDIO_RESUME_TRIMMED;
}

static void init_audio(AppleAudio *audio, int measure) {
    audio->device_rate = ORRE_AI_RATE;
    audio->target = TARGET_BUFFERS;
    audio->min_depth = audio->window_min_depth = BUFFERS + 1;
    audio->measure_output = measure;
    atomic_init(&audio->phases, 0);
}

static void relay_phases(AppleAudio *audio) {
    unsigned pending = atomic_exchange_explicit(&audio->phases, 0, memory_order_acquire);
    for (; pending; pending &= pending - 1)
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ENQUEUED + (unsigned)__builtin_ctz(pending));
}

static void *output_worker(void *context) {
    AppleOutput *output = context;
    AppleAudio *sink = &output->sink;
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    for (;;) {
        // Hardware returns wake the worker even when the original is in a GPU wait.
        dispatch_semaphore_wait(sink->wake, dispatch_time(DISPATCH_TIME_NOW, 20000000));
        for (;;) {
            PcmBlock block;
            pthread_mutex_lock(&output->device);
            pthread_mutex_lock(&output->input);
            const bool reset = output->reset, quit = output->quit;
            output->reset = false;
            pthread_mutex_unlock(&output->input);
            if (reset || quit) stop(sink);
            if (quit) {
                pthread_mutex_unlock(&output->device);
                return NULL;
            }
            const bool playable = sync_session(sink);
            const bool space = !sink->callbacks || queue_depth(sink) < queue_limit(sink);
            pthread_mutex_lock(&output->input);
            if (!output->reset) observe_bluetooth_resume(output, playable, orre_host_monotonic_ns(NULL));
            const bool have_pcm = space && !output->reset && output->count > 0;
            if (have_pcm) {
                block = output->ring[output->head];
                output->head = (output->head + 1) % PCM_RING_BLOCKS;
                --output->count;
            }
            sink->clock_pending = output->count;
            pthread_mutex_unlock(&output->input);
            if (have_pcm && playable) submit(sink, block.samples, block.frames);
            else if (sink->queue) {
                update_output_gain(sink);
                refill(sink);
            }
            if (sink->started && sink->output == ORRE_AUDIO_ROUTE_A2DP)
                observe_bluetooth_depth(sink, orre_host_monotonic_ns(NULL), false);
            pthread_mutex_unlock(&output->device);
            if (!have_pcm) break;
        }
    }
}

static void worker_submit(void *context, const int16_t *samples, size_t frames) {
    AppleOutput *output = context;
    if (!frames || frames > ORRE_AI_BLOCK) return;
    relay_phases(&output->sink);
    pthread_mutex_lock(&output->input);
    const bool full = output->count == PCM_RING_BLOCKS;
    const bool needs_wakeup = output->count == 0;
    if (full) ++output->overflows;
    else {
        PcmBlock *block = &output->ring[(output->head + output->count) % PCM_RING_BLOCKS];
        block->frames = frames;
        memcpy(block->samples, samples, frames * FRAME_BYTES);
        ++output->count;
    }
    pthread_mutex_unlock(&output->input);
    if (needs_wakeup) dispatch_semaphore_signal(output->sink.wake);
}

static void worker_stop(void *context) {
    AppleOutput *output = context;
    pthread_mutex_lock(&output->input);
    output->head = output->count = 0;
    output->reset = true;
    pthread_mutex_unlock(&output->input);
    dispatch_semaphore_signal(output->sink.wake);
}

static uint32_t input_metrics(AppleOutput *output, OrreAudioMetrics *summary) {
    pthread_mutex_lock(&output->input);
    const uint32_t frames = input_frames(output);
    summary->pcm_ring_depth = output->count;
    summary->pcm_ring_overflows = output->overflows;
    output->overflows = 0;
    pthread_mutex_unlock(&output->input);
    return frames;
}

static void worker_metrics(void *context, OrreAudioMetrics *summary) {
    AppleOutput *output = context;
    AppleAudio *sink = &output->sink;
    relay_phases(sink);
    if (!pthread_mutex_trylock(&output->device)) {
        const unsigned output_route = sink->output;
        const uint64_t last_silence = sink->refill_last_ns;
        sink->pending_report_frames = input_metrics(output, summary);
        metrics(sink, summary);
        summary->resume_count = output->resume_count;
        summary->resume_omitted = output->resume_omitted;
        memcpy(summary->resume, output->resume, sizeof summary->resume);
        pthread_mutex_unlock(&output->device);
        if (summary->refill_silence && summary->trace_count < ORRE_AUDIO_TRACE_CAPACITY)
            summary->trace[summary->trace_count++] = (OrreAudioTraceEvent){
                .first_ns=summary->refill_first_ns, .last_ns=last_silence, .kind=ORRE_AUDIO_TRACE_SILENCE,
                .value=output_route, .detail=summary->refill_silence};
        output->recent.queued = summary->queued;
        output->recent.target_buffers = summary->target_buffers;
        output->recent.low_events = summary->low_events;
        output->recent.output_clock_ppm = summary->output_clock_ppm;
        output->recent.device_rate = summary->device_rate;
        output->recent.running = summary->running;
        output->recent.silence_buffers = summary->silence_buffers;
        output->recent.recoveries = summary->recoveries;
        memcpy(output->recent.route_silence, summary->route_silence, sizeof summary->route_silence);
        memcpy(output->recent.route_delay, summary->route_delay, sizeof summary->route_delay);
        output->recent.resume_count = summary->resume_count;
        output->recent.resume_omitted = summary->resume_omitted;
        memcpy(output->recent.resume, summary->resume, sizeof summary->resume);
    } else {
        summary->queued = output->recent.queued;
        summary->target_buffers = output->recent.target_buffers;
        summary->low_events = output->recent.low_events;
        summary->output_clock_ppm = output->recent.output_clock_ppm;
        summary->device_rate = output->recent.device_rate;
        summary->running = output->recent.running;
        summary->silence_buffers = output->recent.silence_buffers;
        summary->recoveries = output->recent.recoveries;
        summary->minimum_buffers = summary->window_minimum_buffers = -1;
        summary->queue_metrics_deferred = 1;
        memcpy(summary->route_silence, output->recent.route_silence, sizeof summary->route_silence);
        memcpy(summary->route_delay, output->recent.route_delay, sizeof summary->route_delay);
        summary->resume_count = output->recent.resume_count;
        summary->resume_omitted = output->recent.resume_omitted;
        memcpy(summary->resume, output->recent.resume, sizeof summary->resume);
        input_metrics(output, summary);
    }
}

static void worker_dispose(void *context) {
    AppleOutput *output = context;
    pthread_mutex_lock(&output->input);
    output->quit = true;
    pthread_mutex_unlock(&output->input);
    dispatch_semaphore_signal(output->sink.wake);
    pthread_join(output->thread, NULL);
    pthread_mutex_destroy(&output->device);
    pthread_mutex_destroy(&output->input);
    dispatch_release(output->sink.wake);
    free(output);
}

static int start_worker(AppleOutput *output, int measure) {
    init_audio(&output->sink, measure);
    if (pthread_mutex_init(&output->input, NULL)) return 0;
    if (pthread_mutex_init(&output->device, NULL)) {
        pthread_mutex_destroy(&output->input);
        return 0;
    }
    output->sink.wake = dispatch_semaphore_create(0);
    if (output->sink.wake && !pthread_create(&output->thread, NULL, output_worker, output)) return 1;
    if (output->sink.wake) dispatch_release(output->sink.wake);
    pthread_mutex_destroy(&output->device);
    pthread_mutex_destroy(&output->input);
    return 0;
}

OrreAudioOutput orre_ai_apple_output(void) {
    const OrreRuntime *runtime = orre_runtime_current();
    const int measure = runtime && runtime->xd_diagnostic_mode;
    if (TARGET_OS_IPHONE) {
        AppleOutput *output = calloc(1, sizeof *output);
        if (output && start_worker(output, measure))
            return (OrreAudioOutput){output, worker_submit, worker_stop, worker_dispose, worker_metrics};
        free(output);
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
    }
    AppleAudio *audio = calloc(1, sizeof *audio);
    if (!audio) {
        orre_xd_startup_checkpoint(ORRE_XD_AUDIO_QUEUE_ERROR);
        return (OrreAudioOutput){0};
    }
    init_audio(audio, measure);
    return (OrreAudioOutput){audio, submit, stop, dispose, metrics};
}
