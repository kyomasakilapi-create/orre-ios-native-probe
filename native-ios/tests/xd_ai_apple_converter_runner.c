/* Exercise the production converter and output counters without opening an AudioQueue. */
#include <AudioToolbox/AudioToolbox.h>

static OSStatus mock_enqueue(AudioQueueRef queue, AudioQueueBufferRef buffer, UInt32 count,
                             const AudioStreamPacketDescription *descriptions) {
    (void)queue;
    (void)buffer;
    (void)count;
    (void)descriptions;
    return 0;
}

static Float32 gain;
static unsigned gain_calls;
static OSStatus mock_set_gain(AudioQueueRef queue, AudioQueueParameterID parameter, AudioQueueParameterValue value) {
    if (queue || parameter != kAudioQueueParam_Volume) return -1;
    gain = value;
    ++gain_calls;
    return 0;
}

#define AudioQueueSetParameter mock_set_gain
#define AudioQueueEnqueueBuffer mock_enqueue
#include "../core/xd_ai_apple.c"
#undef AudioQueueEnqueueBuffer
#undef AudioQueueSetParameter
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

enum { DEVICE_RATE = 48000, INPUT_FRAMES = 120 * ORRE_AI_BLOCK, BUFFER_FRAMES = 2 * INPUT_FRAMES };

static uint64_t mock_time_ns;
uint64_t orre_host_monotonic_ns(void *context) { (void)context; return mock_time_ns; }
void orre_xd_startup_checkpoint(uint32_t phase) { (void)phase; }
void orre_ai_trace_silence(unsigned output, unsigned count, uint64_t first, uint64_t last) {
    (void)output; (void)count; (void)first; (void)last;
}
OrreRuntime *orre_runtime_current(void) { return NULL; }

static int check_signal(OrreAudioMetrics *result, int square, uint32_t rate) {
    static const int16_t sine[] = {0, 16970, 24000, 16970, 0, -16970, -24000, -16970};
    AppleAudio audio = {.device_rate = rate, .queue_frames = BUFFER_FRAMES, .measure_output = 1};
    const AudioStreamBasicDescription output = pcm_format(rate);
    const OSStatus create = prepare_converter(&audio, &output);
    if (create) {
        fprintf(stderr, "AudioConverterNew: %" PRId32 "\n", (int32_t)create);
        stop(&audio);
        return 0;
    }
    audio.staged = malloc(BUFFER_FRAMES * FRAME_BYTES);
    if (!audio.staged) {
        stop(&audio);
        return 0;
    }
    for (uint32_t at = 0; at < INPUT_FRAMES; at += ORRE_AI_BLOCK) {
        int16_t input[ORRE_AI_BLOCK * CHANNELS];
        for (uint32_t i = 0; i < ORRE_AI_BLOCK; ++i) {
            const uint32_t phase = (at + i) % 8;
            const int16_t sample = square ? (phase < 4 ? 20000 : -20000) : sine[phase];
            input[i * CHANNELS] = sample;
            input[i * CHANNELS + 1] = -sample;
        }
        const OSStatus error = convert(&audio, input, ORRE_AI_BLOCK);
        if (error) {
            fprintf(stderr, "AudioConverterFillComplexBuffer: %" PRId32 "\n", (int32_t)error);
            stop(&audio);
            return 0;
        }
    }
    int peak = 0;
    for (uint32_t i = 0; i < audio.staged_frames * CHANNELS; ++i) {
        const int value = abs(audio.staged[i]);
        if (value > peak) peak = value;
    }
    metrics(&audio, result);
    stop(&audio);
    const uint64_t expected = INPUT_FRAMES * rate * (uint64_t)CHANNELS / ORRE_AI_RATE;
    return !result->output_rail_positive && !result->output_rail_negative &&
        result->output_samples <= expected && result->output_samples >= expected - 512 && peak >= 12000;
}

static int check_rails(void) {
    const int32_t simulated[] = {INT16_MAX - 1, INT16_MIN + 1, INT16_MAX + 500, INT16_MIN - 500, INT16_MAX, 0};
    int16_t staged[sizeof simulated / sizeof *simulated];
    for (size_t i = 0; i < sizeof simulated / sizeof *simulated; ++i) {
        int32_t sample = simulated[i];
        if (sample > INT16_MAX) sample = INT16_MAX;
        if (sample < INT16_MIN) sample = INT16_MIN;
        staged[i] = (int16_t)sample;
    }
    AppleAudio audio = {.device_rate = DEVICE_RATE, .queue_frames = 4, .staged = staged, .measure_output = 1};
    stage(&audio, 1);
    stage(&audio, 2);
    OrreAudioMetrics first = {0}, next = {0};
    metrics(&audio, &first);
    metrics(&audio, &next);
    return first.output_samples == 6 && first.output_rail_positive == 2 && first.output_rail_negative == 1 &&
        !next.output_samples && !next.output_rail_positive && !next.output_rail_negative;
}

static int check_queue_refill(void) {
    int16_t samples[TARGET_BUFFERS + 2][CHANNELS];
    enum { capacity = TARGET_BUFFERS + 2 };
    AudioQueueBuffer buffers[capacity] = {
        {.mAudioData = samples[0]}, {.mAudioData = samples[1]},
        {.mAudioData = samples[2]}, {.mAudioData = samples[3]},
        {.mAudioData = samples[4]}, {.mAudioData = samples[5]},
        {.mAudioData = samples[6]}, {.mAudioData = samples[7]},
    };
    QueueCallbacks callbacks = {.capacity = capacity, .target = TARGET_BUFFERS,
                                .refill_floor = playback_refill_floor(ORRE_AUDIO_ROUTE_A2DP)};
    atomic_store(&callbacks.available, (1u << capacity) - 1);
    atomic_store(&callbacks.accepting, true);
    atomic_store(&callbacks.min_depth, BUFFERS + 1);
    atomic_store(&callbacks.window_min_depth, BUFFERS + 1);
    for (unsigned i = 0; i < capacity; ++i) callbacks.buffers[i] = &buffers[i];

    int16_t staged[CHANNELS] = {23, -27};
    AppleAudio audio = {.queue_frames = 1, .staged = staged, .callbacks = &callbacks,
                        .min_depth = BUFFERS + 1, .window_min_depth = BUFFERS + 1,
                        .started = 1, .primed = 1, .target = TARGET_BUFFERS,
                        .output = ORRE_AUDIO_ROUTE_A2DP, .measure_output = 1};
    const uint64_t pcm_period = 20000000;
    mock_time_ns = pcm_period;
    for (unsigned i = 0; i < TARGET_BUFFERS; ++i) {
        if (!enqueue(&audio, false)) return 0;
        mock_time_ns += pcm_period;
    }
    if (queue_depth(&audio) != TARGET_BUFFERS || samples[0][0] != 23) return 0;
    OrreAudioMetrics steady = {0};
    metrics(&audio, &steady);
    if (steady.pcm_enqueued != TARGET_BUFFERS || steady.window_minimum_buffers != -1) return 0;
    atomic_store(&callbacks.monitor_drain, true);
    // The device reported 46–47 target crossings per second. Simulate 47 with steady PCM.
    for (unsigned i = 0; i < 47; ++i) {
        completed(&callbacks, NULL, &buffers[0]);
        refill(&audio);
        if (!enqueue(&audio, false)) return 0;
        mock_time_ns += pcm_period;
    }
    metrics(&audio, &steady);
    if (steady.window_target_crossings != 47 || steady.pcm_enqueued != 47 || steady.returned != 47 ||
        steady.pcm_enqueue_max_gap_ns != pcm_period || steady.window_minimum_buffers != TARGET_BUFFERS - 1 ||
        steady.window_shallow_returns || steady.drained || steady.refill_silence) return 0;

    completed(&callbacks, NULL, &buffers[0]);
    refill(&audio);
    if (queue_depth(&audio) != TARGET_BUFFERS - 1 || audio.silence_buffers) return 0;
    completed(&callbacks, NULL, &buffers[1]);
    refill(&audio);
    if (queue_depth(&audio) != 4 || audio.silence_buffers) return 0;
    for (unsigned i = 2; i < TARGET_BUFFERS; ++i) completed(&callbacks, NULL, &buffers[i]);
    refill(&audio);
    OrreAudioMetrics result = {0};
    metrics(&audio, &result);
    for (unsigned i = 0; i < 5; ++i)
        if (samples[i][0] || samples[i][1]) return 0;
    return queue_depth(&audio) == 5 && result.minimum_buffers == 0 &&
        result.low_events == 48 && result.window_target_crossings == 1 &&
        result.window_shallow_returns == 4 && result.drained == 1 && result.recoveries == 1 &&
        !result.pcm_enqueued && !result.pcm_enqueue_max_gap_ns && result.silence_buffers == 5 && result.route_silence[ORRE_AUDIO_ROUTE_A2DP].count == 5 && staged[0] == 23 && staged[1] == -27;
}

static int check_disposed_queue_window(void) {
    QueueCallbacks *callbacks = calloc(1, sizeof *callbacks);
    if (!callbacks) return 0;
    AudioQueueBuffer buffer = {0};
    callbacks->capacity = 1;
    callbacks->target = 1;
    callbacks->refill_floor = playback_refill_floor(ORRE_AUDIO_ROUTE_SPEAKER);
    callbacks->buffers[0] = &buffer;
    atomic_init(&callbacks->available, 0);
    atomic_init(&callbacks->audible, 0);
    atomic_init(&callbacks->accepting, true);
    atomic_init(&callbacks->monitor_drain, true);
    atomic_init(&callbacks->returned, 0);
    atomic_init(&callbacks->drained, 0);
    atomic_init(&callbacks->low_events, 0);
    atomic_init(&callbacks->shallow_returns, 0);
    atomic_init(&callbacks->min_depth, BUFFERS + 1);
    atomic_init(&callbacks->window_min_depth, BUFFERS + 1);
    AppleAudio audio = {.callbacks = callbacks, .min_depth = BUFFERS + 1, .window_min_depth = BUFFERS + 1,
                        .last_pcm_enqueue_ns = 100};
    completed(callbacks, NULL, &buffer);
    stop(&audio); // Route teardown comes before the next report.
    OrreAudioMetrics first = {0}, next = {0};
    metrics(&audio, &first);
    metrics(&audio, &next);
    return !audio.last_pcm_enqueue_ns && first.window_minimum_buffers == 0 &&
        first.window_target_crossings == 1 && first.window_shallow_returns == 1 && first.drained == 1 &&
        next.window_minimum_buffers == -1 && !next.window_target_crossings && !next.window_shallow_returns &&
        !next.drained && next.low_events == 1;
}

static int check_secondary_audio_gain(void) {
    QueueCallbacks callbacks = {.capacity = 8};
    atomic_store(&callbacks.available, 3);
    AppleAudio audio = {.callbacks = &callbacks, .started = 1, .target = 6, .staged_frames = 30};
    const uint64_t before = atomic_load(&session_snapshot);
    orre_ai_apple_set_output_muted(1);
    if (!update_output_gain(&audio) || !audio.applied_mute || gain != 0 || gain_calls != 1) return 0;
    if (!update_output_gain(&audio) || gain_calls != 1) return 0;
    orre_ai_apple_set_output_muted(0);
    return update_output_gain(&audio) && !audio.applied_mute && gain == 1 && gain_calls == 2 &&
        queue_depth(&audio) == 6 && audio.staged_frames == 30 && audio.started && !audio.queue_rebuilds &&
        atomic_load(&session_snapshot) == before;
}

static int check_clock_steering(int ppm) {
    AppleAudio audio = {.clock_ppm = ppm};
    int16_t input[ORRE_AI_BLOCK * CHANNELS], output[(ORRE_AI_BLOCK + 1) * CHANNELS];
    uint64_t total = 0;
    const unsigned blocks = 300 * ORRE_AI_RATE / ORRE_AI_BLOCK;
    for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i) {
        input[i * CHANNELS] = 763;
        input[i * CHANNELS + 1] = -305;
    }
    for (unsigned block = 0; block < blocks; ++block) {
        const unsigned count = steer_pcm(&audio, input, ORRE_AI_BLOCK, output);
        if (count < ORRE_AI_BLOCK - 1 || count > ORRE_AI_BLOCK + 1) return 0;
        for (unsigned i = 0; i < count; ++i)
            if (output[i * CHANNELS] != 763 || output[i * CHANNELS + 1] != -305) return 0;
        total += count;
    }
    const uint64_t expected = (uint64_t)blocks * ORRE_AI_BLOCK * CLOCK_UNIT / (CLOCK_UNIT - ppm);
    return total + 1 >= expected && total <= expected + 1;
}

static void set_mock_depth(QueueCallbacks *callbacks, unsigned depth) {
    atomic_store(&callbacks->available, (1u << (callbacks->capacity - depth)) - 1);
}

static int check_bluetooth_delay(void) {
    dispatch_semaphore_t wake = dispatch_semaphore_create(0);
    if (!wake) return 0;
    QueueCallbacks callbacks = {.capacity = BT_MAX_TARGET + 1, .target = TARGET_BUFFERS};
    AppleAudio audio = {.wake = wake, .callbacks = &callbacks, .output = ORRE_AUDIO_ROUTE_A2DP,
                        .target = TARGET_BUFFERS, .started = 1};
    OrreAudioDelay *delay = &audio.route_delay[ORRE_AUDIO_ROUTE_A2DP];
    uint64_t now = 1000000000;
    int ok = queue_limit(&audio) == 7;
    for (unsigned i = 0; i < 300 * BUFFERS_PER_SECOND; ++i) {
        set_mock_depth(&callbacks, 5);
        observe_bluetooth_depth(&audio, now, false);
        set_mock_depth(&callbacks, 7);
        observe_bluetooth_depth(&audio, now + 5000000, false);
        now += bt_shortfall_interval;
    }
    ok &= audio.target == 6 && !delay->target_misses && !delay->raised_for_miss;
    set_mock_depth(&callbacks, 5);
    observe_bluetooth_depth(&audio, now, false);
    observe_bluetooth_depth(&audio, now + bt_shortfall_interval, false);
    observe_bluetooth_depth(&audio, now + 2 * bt_shortfall_interval, false);
    ok &= audio.target == 7 && queue_limit(&audio) == 8 && delay->target_misses == 1 && delay->raised_for_miss == 1;
    set_mock_depth(&callbacks, 7);
    now += bt_raise_interval + bt_shortfall_interval;
    observe_bluetooth_depth(&audio, now, false);
    set_mock_depth(&callbacks, 1);
    observe_bluetooth_depth(&audio, ++now, true);
    ok &= audio.target == 8 && delay->target_misses == 2 && delay->raised_for_silence == 1;
    set_mock_depth(&callbacks, 8);
    observe_bluetooth_depth(&audio, ++now, false);
    observe_bluetooth_depth(&audio, now += bt_stable_interval, false);
    observe_bluetooth_depth(&audio, now + bt_stable_interval, false);
    ok &= audio.target == 6 && queue_limit(&audio) == 7 && delay->lowered == 2;

    const uint32_t generation = orre_ai_apple_session_changed(44100, 1, ORRE_AUDIO_ROUTE_A2DP, 0.2, 0.010);
    audio.route = atomic_load(&session_snapshot);
    audio.queue = (AudioQueueRef)(uintptr_t)1; // Delay snapshot only. No AudioQueue calls.
    audio.device_rate = 44100;
    audio.queue_frames = 882;
    audio.staged_frames = 220;
    audio.pending_report_frames = ORRE_AI_BLOCK;
    measure_queue_delay(&audio, 7);
    ok &= delay->generation == generation && delay->timing_available && delay->output_us == 200000 &&
        delay->io_us == 10000 && delay->app_us == 149988;
    audio.queue = NULL;
    audio.callbacks = NULL;
    orre_ai_apple_session_changed(48000, 1, ORRE_AUDIO_ROUTE_SPEAKER, 0.01, 0.005);
    ok &= sync_session(&audio) && audio.target == TARGET_BUFFERS && audio.output == ORRE_AUDIO_ROUTE_SPEAKER &&
        delay->target_misses == 2 && !audio.bt_last_raise;
    dispatch_release(wake);
    return ok;
}

static int check_output_worker(void) {
    AppleOutput *output = calloc(1, sizeof *output);
    if (!output) return 0;
    // The inactive route exercises the worker hand-off without requiring an audio device.
    orre_ai_apple_session_changed(48000, 0, ORRE_AUDIO_ROUTE_SPEAKER, 0, 0);
    if (!start_worker(output, 1)) {
        free(output);
        return 0;
    }
    int16_t input[ORRE_AI_BLOCK * CHANNELS] = {0};
    for (int i = 0; i < 8; ++i) worker_submit(output, input, ORRE_AI_BLOCK);
    unsigned count = 8;
    for (int i = 0; count && i < 100; ++i) {
        const struct timespec delay = {0, 2000000};
        nanosleep(&delay, NULL);
        pthread_mutex_lock(&output->input);
        count = output->count;
        pthread_mutex_unlock(&output->input);
    }
    worker_stop(output);
    worker_dispose(output);
    return count == 0;
}

static int check_bluetooth_resume(void) {
    AppleOutput *output = calloc(1, sizeof *output);
    if (!output) return 0;
    QueueCallbacks callbacks = {.capacity = BT_MAX_TARGET + 1, .target = TARGET_BUFFERS};
    output->sink = (AppleAudio){
        .device_rate = 44100, .queue_frames = 882, .target = TARGET_BUFFERS, .started = 1,
        .output = ORRE_AUDIO_ROUTE_A2DP, .queue = (AudioQueueRef)(uintptr_t)1, .callbacks = &callbacks,
        .clock_ppm = -MAX_CLOCK_PPM, .staged_frames = 220,
    };
    output->head = 27;
    output->count = 27;
    for (unsigned i = 0; i < output->count; ++i) {
        PcmBlock *block = &output->ring[(output->head + i) % PCM_RING_BLOCKS];
        block->frames = ORRE_AI_BLOCK;
        for (unsigned frame = 0; frame < ORRE_AI_BLOCK; ++frame) {
            const int16_t sample = 8000 - (int)(i * ORRE_AI_BLOCK + frame);
            block->samples[frame * CHANNELS] = sample;
            block->samples[frame * CHANNELS + 1] = -sample;
        }
    }
    uint64_t now = UINT64_C(1000000000);
    set_mock_depth(&callbacks, 7);
    output->sink.route = UINT64_C(1) << 32;
    observe_bluetooth_resume(output, true, now);
    observe_bluetooth_resume(output, true, now + resume_excess_time);
    int ok = !output->resume_count && output->count == 27;
    output->sink.route = UINT64_C(2) << 32;
    observe_bluetooth_resume(output, false, now += resume_excess_time);
    output->sink.route = UINT64_C(3) << 32;
    observe_bluetooth_resume(output, true, ++now);
    observe_bluetooth_resume(output, true, now + resume_excess_time - 1);
    OrreAudioResume *record = output->resume;
    ok &= output->resume_count == 1 && record->before_us == 279988 && !record->discarded_us;

    // An AudioQueue return allows keeping the 8 ms overlap under 150 ms.
    set_mock_depth(&callbacks, 6);
    observe_bluetooth_resume(output, true, now + resume_excess_time);
    const unsigned kept = input_frames(output);
    const unsigned discarded = 27 * ORRE_AI_BLOCK - kept;
    ok &= record->status == ORRE_AUDIO_RESUME_TRIMMED && record->elapsed_us == 2000000 &&
        record->before_us == 259988 && record->after_us <= 150000 && record->discarded_us == pcm_us(discarded) &&
        kept >= RESUME_FADE_FRAMES && queue_depth(&output->sink) == 6 &&
        output->sink.clock_ppm == -MAX_CLOCK_PPM && !output->sink.silence_buffers;
    if (kept >= RESUME_FADE_FRAMES) {
        const unsigned end = RESUME_FADE_FRAMES - 1;
        ok &= output->ring[0].samples[0] == 8000 && output->ring[0].samples[1] == -8000 &&
            output->ring[end / ORRE_AI_BLOCK].samples[(end % ORRE_AI_BLOCK) * CHANNELS] == 8000 - (int)(discarded + end);
    }
    observe_bluetooth_resume(output, true, now += resume_excess_time + 100000);
    ok &= input_frames(output) == kept;
    output->sink.output = ORRE_AUDIO_ROUTE_SPEAKER;
    output->sink.route = UINT64_C(4) << 32;
    observe_bluetooth_resume(output, true, now);
    observe_bluetooth_resume(output, true, now + resume_excess_time);
    ok &= output->resume_count == 1 && input_frames(output) == kept;

    // The production observer never trims beyond the bounded recovery window.
    output->sink.output = ORRE_AUDIO_ROUTE_A2DP;
    output->sink.route = UINT64_C(5) << 32;
    observe_bluetooth_resume(output, true, now);
    observe_bluetooth_resume(output, true, now + resume_window);
    ok &= output->resume_count == 2 && output->resume[1].status == ORRE_AUDIO_RESUME_ENDED &&
        !output->resume[1].discarded_us && input_frames(output) == kept;
    free(output);
    return ok;
}

int main(void) {
    OrreAudioMetrics sine = {0}, square = {0};
    OrreAudioMetrics bluetooth = {0};
    const int bluetooth_ok = check_signal(&bluetooth, 0, 44100) && check_bluetooth_delay();
    const int resume_ok = check_bluetooth_resume();
    const int sine_ok = check_signal(&sine, 0, DEVICE_RATE);
    const int square_ok = check_signal(&square, 1, DEVICE_RATE);
    const int rails_ok = check_rails();
    const int refill_ok = check_queue_refill();
    const int gain_ok = check_secondary_audio_gain();
    const int disposed_window_ok = check_disposed_queue_window();
    const int clock_ok = check_clock_steering(0) && check_clock_steering(MAX_CLOCK_PPM) && check_clock_steering(-MAX_CLOCK_PPM);
    const int worker_ok = check_output_worker();
    if (!clock_ok || !worker_ok) fprintf(stderr, "PCM clock or worker hand-off failed\n");
    if (!gain_ok) fprintf(stderr, "AudioQueue secondary audio gain failed\n");
    if (!refill_ok || !disposed_window_ok) fprintf(stderr, "AudioQueue refill pressure counters failed\n");
    if (!bluetooth_ok) fprintf(stderr, "Bluetooth pressure adaptation or latency accounting failed\n");
    if (!resume_ok) fprintf(stderr, "Bluetooth post-resume PCM splice failed\n");
    printf("{\"input_hz\":32000,\"output_hz\":48000,\"signed_rail_check\":%s,\"queue_pressure_check\":%s,"
           "\"clock_5min\":%s,\"worker_handoff\":%s,\"bluetooth_delay\":%s,\"bluetooth_resume\":%s,"
           "\"sine\":{\"samples\":%" PRIu64 ",\"positive\":%" PRIu64 ",\"negative\":%" PRIu64 "},"
           "\"square\":{\"samples\":%" PRIu64 ",\"positive\":%" PRIu64 ",\"negative\":%" PRIu64 "}}\n",
           rails_ok ? "true" : "false", refill_ok && disposed_window_ok ? "true" : "false",
           clock_ok ? "true" : "false", worker_ok ? "true" : "false", bluetooth_ok ? "true" : "false", resume_ok ? "true" : "false",
           sine.output_samples, sine.output_rail_positive, sine.output_rail_negative,
           square.output_samples, square.output_rail_positive, square.output_rail_negative);
    return !(sine_ok && square_ok && rails_ok && refill_ok && disposed_window_ok && gain_ok && bluetooth_ok &&
             resume_ok && clock_ok && worker_ok);
}
