#include "xd_ai.h"
#include "function_dispatch.h"
#include "os_threads.h"
#include <stdlib.h>
#include <string.h>

typedef struct OrreMixProbe OrreMixProbe;
enum { MUSYX_RING_BLOCKS = 4, PCM_FADE_FRAMES = 32 };
typedef struct {
    OrreRuntime *runtime;
    OrreAudioOutput output;
    uint64_t due, last_dma, window_start, mix_gain;
    uint32_t address, length, callback, ring_base, ring_ready, ring_priming, synth_blocked;
    int16_t last_output[2];
    int concealment;
    int running, heard_pcm;
    int16_t previous_pcm[2];
    int have_previous_pcm, resume_suppressed;
    OrreMixProbe *probe;
    uint32_t diagnostic_move, diagnostic_sequence;
    uint64_t dma_trace_second;
    unsigned dma_trace_count;
    uint32_t fx_failure;
    uint64_t fx_trace_second;
    unsigned fx_trace_count;
    uint64_t diagnostic_move_at;
    OrreAudioMetrics metrics;
} AudioInterface;

static OrreAudioMetrics *trace_metrics(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->xd_diagnostic_mode || !runtime->audio.context) return NULL;
    AudioInterface *ai = runtime->audio.context;
    return &ai->metrics;
}

void orre_xd_audio_synth_callback(void) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (metrics) ++metrics->synth_callbacks;
}

void orre_xd_audio_synth_blocked(uint32_t reason) {
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime && runtime->xd_diagnostic_mode && runtime->audio.context)
        ((AudioInterface *)runtime->audio.context)->synth_blocked |= reason;
}

void orre_xd_audio_musyx_ring(void *base) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->audio.context) return;
    AudioInterface *ai = runtime->audio.context;
    if (!orre_guest_checked(runtime->window, base, MUSYX_RING_BLOCKS * ORRE_AI_BLOCK * 4, &ai->ring_base)) abort();
    ai->ring_ready = ai->ring_priming = 0;
}

static unsigned ring_bit(const AudioInterface *ai, uint32_t address) {
    const uint32_t offset = address - ai->ring_base;
    const unsigned bytes = ORRE_AI_BLOCK * 4;
    return ai->ring_base && offset < MUSYX_RING_BLOCKS * bytes && offset % bytes == 0
        ? 1u << (offset / bytes) : 0;
}

void orre_xd_audio_bgm_refill_wait(uint32_t late_samples) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (!metrics) return;
    ++metrics->bgm_wait_checks;
    if (late_samples > metrics->bgm_max_late_samples) metrics->bgm_max_late_samples = late_samples;
}

void orre_xd_audio_bgm_position(uint32_t position, uint32_t half, uint32_t rate, uint32_t waiting) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (!metrics) return;
    metrics->bgm_half_samples = half;
    if (position > metrics->bgm_position_samples) metrics->bgm_position_samples = position;
    if (waiting && rate && position >= half) {
        const double late_ms = 1000.0 * (position - half) / rate;
        if (late_ms > metrics->bgm_max_late_ms) metrics->bgm_max_late_ms = late_ms;
    }
}

void orre_xd_audio_stream_backlog(uint32_t before, uint32_t after, uint32_t size, uint32_t rate) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (!metrics || !size || before >= size || after >= size) return;
    ++metrics->stream_checks;
    metrics->stream_short_checks += after != 0;
    if (before > metrics->stream_max_gap) metrics->stream_max_gap = before;
    if (after > metrics->stream_max_short) metrics->stream_max_short = after;
    const double ms = rate ? 1000.0 * after / rate : 0;
    if (ms > metrics->stream_max_short_ms) metrics->stream_max_short_ms = ms;
}

static void trace_event(OrreAudioMetrics *metrics, OrreAudioTraceEvent event) {
    if (!metrics) return;
    if (metrics->trace_count == ORRE_AUDIO_TRACE_CAPACITY) ++metrics->trace_dropped;
    else metrics->trace[metrics->trace_count++] = event;
}

void orre_xd_audio_move(unsigned move, unsigned sequence) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (!metrics) return;
    const uint64_t now = orre_host_monotonic_ns(NULL);
    AudioInterface *ai = orre_runtime_current()->audio.context;
    ai->diagnostic_move = move;
    ai->diagnostic_sequence = sequence;
    ai->diagnostic_move_at = now;
    trace_event(metrics, (OrreAudioTraceEvent){.first_ns=now, .last_ns=now, .kind=ORRE_AUDIO_TRACE_MOVE, .value=move, .detail=sequence});
}

void orre_ai_trace_silence(unsigned output, unsigned count, uint64_t first_ns, uint64_t last_ns) {
    trace_event(trace_metrics(), (OrreAudioTraceEvent){.first_ns=first_ns, .last_ns=last_ns, .kind=ORRE_AUDIO_TRACE_SILENCE, .value=output, .detail=count});
}

void orre_xd_musyx_voices(unsigned music, unsigned effects) {
    OrreAudioMetrics *metrics = trace_metrics();
    if (!metrics) return;
    const unsigned total = music + effects;
    if (!metrics->voice_samples || total < metrics->voices_min) metrics->voices_min = total;
    if (total > metrics->voices_max) metrics->voices_max = total;
    if (!metrics->voice_samples || music < metrics->music_min) metrics->music_min = music;
    if (music > metrics->music_max) metrics->music_max = music;
    if (!metrics->voice_samples || effects < metrics->effects_min) metrics->effects_min = effects;
    if (effects > metrics->effects_max) metrics->effects_max = effects;
    ++metrics->voice_samples;
}

int colo_volume_master(void);

// 40 ms at the 40.5 MHz guest timer rate.
enum { MAX_RECOVERY_DELAY_TICKS = 1620000 };

// Keep 1 dB below full scale before sending PCM to the output sample-rate converter.
enum { MUSYX_PEAK_LIMIT = 29204 };
#define UNITY_GAIN (UINT64_C(1) << 32)
#define HEADROOM_GAIN (MUSYX_PEAK_LIMIT * UNITY_GAIN / 32768)
#define LIMIT_GAIN_STEP (HEADROOM_GAIN / 96)

static int64_t read_mix_sample(const unsigned char *bytes) {
    const uint32_t high = orre_read_be32(bytes);
    const int64_t signed_high = high <= INT32_MAX ? high : (int64_t)high - (INT64_C(1) << 32);
    return signed_high * INT64_C(4294967296) + orre_read_be32(bytes + 4);
}

static uint64_t sample_magnitude(int64_t sample) {
    return sample < 0 ? UINT64_C(0) - (uint64_t)sample : (uint64_t)sample;
}

static uint64_t limit_magnitude(uint64_t magnitude, uint64_t gain) {
    // Split the fixed-point product so both halves fit even at the input type's limit.
    return (magnitude >> 32) * gain + ((magnitude & UINT32_MAX) * gain >> 32);
}

#include "xd_ai_trace.inc"

void orre_xd_musyx_output(void *destination, const void *left, const void *right) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    uint32_t address;
    unsigned char *pcm = orre_guest_checked(runtime->window, destination, ORRE_AI_BLOCK * 4, &address);
    const unsigned char *left_bytes = orre_guest_checked(runtime->window, left, ORRE_AI_BLOCK * 8, NULL);
    const unsigned char *right_bytes = orre_guest_checked(runtime->window, right, ORRE_AI_BLOCK * 8, NULL);
    if (!pcm || !left_bytes || !right_bytes) abort();

    AudioInterface *ai = runtime->audio.context;
    int64_t samples[ORRE_AI_BLOCK * 2];
    uint64_t peak = 0;
    uint64_t overrange = 0;
    for (size_t i = 0; i < ORRE_AI_BLOCK; ++i) {
        samples[i * 2] = read_mix_sample(left_bytes + i * 8);
        samples[i * 2 + 1] = read_mix_sample(right_bytes + i * 8);
    }
    for (size_t i = 0; i < ORRE_AI_BLOCK * 2; ++i) {
        const uint64_t magnitude = sample_magnitude(samples[i]);
        if (magnitude > peak) peak = magnitude;
        overrange += samples[i] < INT16_MIN || samples[i] > INT16_MAX;
    }
    // Keep fixed converter headroom for signals inside the PCM range. Look ahead within
    // this block for real overloads so both stereo channels share a single smooth envelope.
    uint64_t gain_cap[ORRE_AI_BLOCK];
    uint64_t cap = HEADROOM_GAIN;
    if (overrange) {
        for (size_t end = ORRE_AI_BLOCK; end > 0; --end) {
            const size_t i = 2 * (end - 1);
            const uint64_t left = sample_magnitude(samples[i]);
            const uint64_t right = sample_magnitude(samples[i + 1]);
            const uint64_t maximum = left > right ? left : right;
            const uint64_t required = maximum > 32768 ? MUSYX_PEAK_LIMIT * UNITY_GAIN / maximum : HEADROOM_GAIN;
            const uint64_t approach = cap + LIMIT_GAIN_STEP;
            cap = required < approach ? required : approach;
            gain_cap[end - 1] = cap;
        }
    }
    uint64_t gain = ai ? ai->mix_gain : HEADROOM_GAIN;
    int limited = 0;
    uint64_t clipped = 0;
    int16_t *probe_output = ai && ai->probe && ai->probe->capture ? ai->probe->limited : NULL;
    for (size_t i = 0; i < ORRE_AI_BLOCK * 2; ++i) {
        if (!(i & 1)) {
            const uint64_t target = overrange ? gain_cap[i / 2] : HEADROOM_GAIN;
            const uint64_t recovering = gain + LIMIT_GAIN_STEP;
            gain = recovering < target ? recovering : target;
            limited |= gain < HEADROOM_GAIN;
        }
        const uint64_t scaled = limit_magnitude(sample_magnitude(samples[i]), gain);
        int64_t sample = samples[i] < 0 ? -(int64_t)scaled : (int64_t)scaled;
        if (sample < INT16_MIN || sample > INT16_MAX) {
            ++clipped;
            sample = sample < INT16_MIN ? INT16_MIN : INT16_MAX;
        }
        const uint16_t word = (uint16_t)sample;
        pcm[i * 2] = (unsigned char)(word >> 8);
        pcm[i * 2 + 1] = (unsigned char)word;
        if (probe_output) probe_output[i] = (int16_t)sample;
    }
    if (ai) {
        OrreAudioMetrics *metrics = &ai->metrics;
        if (probe_output) {
            for (size_t i = 0; i < ORRE_AI_BLOCK * 2; ++i) {
                const double input = (double)samples[i];
                const int32_t output = probe_output[i];
                metrics->mix_input_squares += input * input;
                metrics->mix_output_squares += (uint32_t)(output * output);
                const uint32_t magnitude = output < 0 ? (uint32_t)-output : (uint32_t)output;
                if (magnitude > metrics->mix_output_peak) metrics->mix_output_peak = magnitude;
            }
            metrics->mix_level_samples += ORRE_AI_BLOCK * 2;
            finish_mix_probe(ai, samples);
        }
        ai->ring_ready |= ring_bit(ai, address);
        ai->mix_gain = gain;
        ++metrics->mix_blocks;
        metrics->mix_limited_blocks += limited;
        metrics->mix_overrange_samples += overrange;
        metrics->mix_clipped_samples += clipped;
        if (peak > metrics->mix_peak) metrics->mix_peak = peak;
    }
}

static uint64_t next_dma(void *context) {
    const AudioInterface *ai = context;
    return ai->running ? ai->due : UINT64_MAX;
}

static void submit_pcm(AudioInterface *ai, const unsigned char *bytes, size_t frames, int missing) {
    if (!ai->output.submit) return;
    if (orre_xd_resume_fast_active()) {
        if (!ai->resume_suppressed && ai->output.stop) ai->output.stop(ai->output.context);
        ai->resume_suppressed = 1;
        ai->have_previous_pcm = 0;
        ai->last_output[0] = ai->last_output[1] = 0;
        ai->concealment = 0;
        return;
    }
    ai->resume_suppressed = 0;
    const int configured_volume = colo_volume_master();
    const int volume = configured_volume < 0 ? 0 : configured_volume > 256 ? 256 : configured_volume;
    int16_t host[ORRE_AI_BLOCK * 2];
    const int fade_in = !missing && ai->concealment;
    const int fade_out = missing && !ai->concealment;
    while (frames) {
        size_t n = frames < ORRE_AI_BLOCK ? frames : ORRE_AI_BLOCK;
        for (size_t i = 0; i < n * 2; ++i) {
            const unsigned word = bytes ? (unsigned)bytes[i*2] << 8 | bytes[i*2+1] : 0;
            const int pcm = word < 32768 ? (int)word : (int)word - 65536;
            const int product = pcm * volume;
            int sample = product / 256 - (product < 0 && product % 256);
            if (i / 2 < PCM_FADE_FRAMES) {
                const int frame = (int)(i / 2);
                if (fade_out) sample = ai->last_output[i % 2] * (PCM_FADE_FRAMES - 1 - frame) / (PCM_FADE_FRAMES - 1);
                if (fade_in) sample = sample * frame / (PCM_FADE_FRAMES - 1);
            }
            const unsigned magnitude = (unsigned)(sample < 0 ? -sample : sample);
            host[i] = (int16_t)sample;
            ai->metrics.dma_rail_samples += pcm == INT16_MIN || pcm == INT16_MAX;
            ai->metrics.nonzero += sample != 0;
            ai->metrics.squares += (uint64_t)magnitude * magnitude;
            if (magnitude > ai->metrics.peak) ai->metrics.peak = magnitude;
        }
        ai->metrics.samples += n * 2;
        if (ai->runtime->xd_diagnostic_mode) {
            for (size_t i = 0; i < n; ++i) {
                const int l = host[2 * i], r = host[2 * i + 1];
                // A half-scale adjacent-frame step is a candidate, including across DMA blocks.
                const int jump = ai->have_previous_pcm &&
                    (abs(l - ai->previous_pcm[0]) >= 16384 || abs(r - ai->previous_pcm[1]) >= 16384);
                ai->metrics.pcm_jumps += jump;
                ai->metrics.pcm_boundary_jumps += jump && i == 0;
                ai->previous_pcm[0] = l;
                ai->previous_pcm[1] = r;
                ai->have_previous_pcm = 1;
            }
        }
        if (!ai->heard_pcm) {
            for (size_t i = 0; i < n * 2; ++i) {
                if (!host[i]) continue;
                ai->heard_pcm = 1;
                orre_xd_startup_checkpoint(ORRE_XD_AUDIO_NONZERO_PCM);
                break;
            }
        }
        ai->last_output[0] = host[2 * (n - 1)];
        ai->last_output[1] = host[2 * (n - 1) + 1];
        ai->output.submit(ai->output.context, host, n);
        if (bytes) bytes += n * 4;
        frames -= n;
    }
    ai->concealment = missing;
}

static size_t dma_completed(void *context, uint64_t now) {
    AudioInterface *ai = context;
    if (!ai->running || now < ai->due) return 0;
    size_t frames = ai->length ? ai->length / 4 : ORRE_AI_BLOCK;
    const uint64_t deadline = ai->due;
    const uint64_t lateness = now - deadline;
    const int measure = ai->runtime->xd_diagnostic_mode;
    if (measure) {
        ++ai->metrics.dma_dispatches;
        ai->metrics.dma_frames += frames;
        if (lateness > ai->metrics.dma_max_late_ticks) ai->metrics.dma_max_late_ticks = lateness;
        const uint64_t gap = ai->last_dma ? now - ai->last_dma : 0;
        if (gap > ai->metrics.dma_max_gap_ticks) ai->metrics.dma_max_gap_ticks = gap;
        ai->last_dma = now;
    }
    const unsigned char *pcm = NULL;
    if (ai->address && ai->length) {
        pcm = orre_guest_pointer(ai->runtime->window, ai->address, ai->length);
        if (!pcm) abort();
    }
    const unsigned slot = frames == ORRE_AI_BLOCK ? ring_bit(ai, ai->address) : 0;
    const int fresh = (slot & ai->ring_ready) != 0;
    const int priming = slot && ai->ring_priming < MUSYX_RING_BLOCKS - 1;
    const int missing = slot && !priming && !fresh;
    if (priming) ++ai->ring_priming;
    ai->ring_ready &= ~slot;
    ai->metrics.dma_fresh += fresh;
    ai->metrics.dma_priming += priming && !fresh;
    ai->metrics.dma_stale += missing;
    const uint64_t submit_start = measure ? orre_runtime_ticks(ai->runtime) : 0;
    submit_pcm(ai, missing ? NULL : pcm, frames, missing);
    if (measure) ai->metrics.dma_submit_ticks += orre_runtime_ticks(ai->runtime) - submit_start;
    const uint64_t period = (uint64_t)frames * 10125 / 8;
    // 後続のpollで原作の通知を挟みながら短い遅れを取り戻す。
    // 長い中断のあとには取り戻せない分を再生せず、現時刻から続ける。
    if (lateness > MAX_RECOVERY_DELAY_TICKS) {
        ai->due = now + period;
        ++ai->metrics.dma_rebases;
        ai->have_previous_pcm = 0;
    } else {
        ai->due += period;
    }
    if (ai->callback) {
        const uint32_t before = ai->metrics.synth_callbacks;
        ai->synth_blocked = 0;
        const uint64_t callback_start = measure ? orre_runtime_ticks(ai->runtime) : 0;
        ((void (*)(void))colo_fn_host(ai->callback))();
        if (measure) {
            ai->metrics.dma_callback_ticks += orre_runtime_ticks(ai->runtime) - callback_start;
            const int missed = slot && before == ai->metrics.synth_callbacks;
            ai->metrics.dma_synth_missed += missed;
            if (missed || missing) {
                const uint64_t at = orre_host_monotonic_ns(NULL);
                const uint64_t second = at / UINT64_C(1000000000);
                if (ai->dma_trace_second != second) {
                    ai->dma_trace_second = second;
                    ai->dma_trace_count = 0;
                }
                if (ai->dma_trace_count++ < 3) {
                    unsigned work = 0;
                    for (unsigned kind = 0; kind < ORRE_WORK_COUNT; ++kind)
                        work |= (ai->runtime->work_started[kind] || ai->runtime->work_ended[kind] >= deadline) << kind;
                    const unsigned flags = ai->synth_blocked | (missed ? ORRE_AUDIO_DMA_NO_SYNTH : 0) |
                        (missing ? ORRE_AUDIO_DMA_STALE : 0);
                    trace_event(&ai->metrics, (OrreAudioTraceEvent){.first_ns=at, .last_ns=at,
                        .kind=ORRE_AUDIO_TRACE_DMA, .value=work, .detail=ai->runtime->pending,
                        .flags=flags, .thread=(uint32_t)(uintptr_t)OSGetCurrentThread()});
                } else ++ai->metrics.trace_dropped;
            }
        }
    }
    return 1;
}

static void dispose(void *context) {
    AudioInterface *ai = context;
    if (ai->output.dispose) ai->output.dispose(ai->output.context);
    free(ai->probe);
    free(ai);
}

int orre_ai_bind(OrreRuntime *runtime, const OrreAudioOutput *output) {
    if (!orre_runtime_active(runtime) || runtime->audio.context || !output) return 0;
    AudioInterface *ai = calloc(1, sizeof *ai);
    if (!ai) return 0;
    ai->runtime = runtime;
    ai->output = *output;
    ai->mix_gain = HEADROOM_GAIN;
    if (runtime->xd_diagnostic_mode) {
        ai->window_start = orre_runtime_ticks(runtime);
        ai->probe = calloc(1, sizeof *ai->probe);
    }
    runtime->audio = (OrreRuntimeSource){ai, next_dma, dma_completed};
    runtime->audio_dispose = dispose;
    return 1;
}

int orre_ai_take_metrics(OrreAudioMetrics *summary) {
    OrreRuntime *runtime = orre_runtime_current();
    AudioInterface *ai = runtime ? runtime->audio.context : NULL;
    if (!summary || !ai) return 0;
    *summary = ai->metrics;
    summary->dma_active = ai->running;
    ai->metrics = (OrreAudioMetrics){0};
    if (runtime->xd_diagnostic_mode) {
        const uint64_t now = orre_runtime_ticks(runtime);
        if (ai->window_start) summary->window_ticks = now - ai->window_start;
        ai->window_start = now;
        orre_runtime_work_take(runtime, now, &summary->work);
    }
    if (ai->output.metrics) ai->output.metrics(ai->output.context, summary);
    return 1;
}

static AudioInterface *interface(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    if (!runtime->audio.context) {
        const char *audio = getenv("COLO_AUDIO");
        int muted = (audio && !strcmp(audio, "0")) || getenv("SMS_HEADLESS") != NULL;
        const OrreAudioOutput output = muted ? (OrreAudioOutput){0} : orre_ai_apple_output();
        if (!orre_ai_bind(runtime, &output)) abort();
    }
    return runtime->audio.context;
}

void AIInit(void *stack) {
    AudioInterface *ai = interface();
    if (stack && !orre_guest_checked(ai->runtime->window, stack, 0, NULL)) abort();
    orre_xd_startup_checkpoint(ORRE_XD_AUDIO_AI_INIT);
}

void AIInitDMA(uint32_t address, uint32_t length) {
    AudioInterface *ai = interface();
    if (length & 31) abort();
    uint32_t guest_address = address ? address | ORRE_MEM1_BASE : 0;
    if (guest_address && !orre_guest_pointer(ai->runtime->window, guest_address, length)) abort();
    ai->address = guest_address;
    ai->length = length;
}

void *AIRegisterDMACallback(void *callback) {
    AudioInterface *ai = interface();
    uint32_t selected;
    if (!orre_guest_logical(ai->runtime->window, callback, &selected)) abort();
    if (selected) (void)colo_fn_host(selected);
    uint32_t old = ai->callback;
    ai->callback = selected;
    return old ? (unsigned char *)ai->runtime->window->reservation + old : NULL;
}

void AIStartDMA(void) {
    AudioInterface *ai = interface();
    if (ai->running) return;
    ai->running = 1;
    ai->due = orre_runtime_ticks(ai->runtime);
    ai->last_dma = 0;
    orre_xd_startup_checkpoint(ORRE_XD_AUDIO_DMA_START);
}

void AIStopDMA(void) {
    AudioInterface *ai = interface();
    if (!ai->running) return;
    ai->running = 0;
    ai->ring_ready = ai->ring_priming = 0;
    ai->concealment = 0;
    ai->last_output[0] = ai->last_output[1] = 0;
    ai->have_previous_pcm = 0;
    if (ai->probe) {
        for (unsigned i = 0; i < ai->probe->pending_count; ++i)
            publish_mix_jump(ai, &ai->probe->pending[i]);
        ai->probe->pending_count = 0;
        ai->probe->have_tail = ai->probe->capture = 0;
        for (unsigned slot = 0; slot < ORRE_MIX_PROBE_VOICES; ++slot) ai->probe->voices[slot].present = 0;
    }
    ai->mix_gain = HEADROOM_GAIN;
    if (ai->output.stop) ai->output.stop(ai->output.context);
}
