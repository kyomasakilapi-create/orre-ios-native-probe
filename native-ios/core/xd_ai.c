#include "xd_ai.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    OrreRuntime *runtime;
    OrreAudioOutput output;
    uint64_t due, last_dma, window_start;
    uint32_t address, length, callback;
    int running, heard_pcm;
    OrreAudioMetrics metrics;
} AudioInterface;

int colo_volume_master(void);

// 40 ms at the 40.5 MHz guest timer rate.
enum { MAX_RECOVERY_DELAY_TICKS = 1620000 };

static uint64_t next_dma(void *context) {
    const AudioInterface *ai = context;
    return ai->running ? ai->due : UINT64_MAX;
}

static void submit_pcm(AudioInterface *ai, const unsigned char *bytes, size_t frames) {
    if (!ai->output.submit) return;
    const int volume = colo_volume_master();
    int16_t host[ORRE_AI_BLOCK * 2];
    while (frames) {
        size_t n = frames < ORRE_AI_BLOCK ? frames : ORRE_AI_BLOCK;
        for (size_t i = 0; i < n * 2; ++i) {
            int16_t pcm = bytes ? (int16_t)((uint16_t)bytes[i*2] << 8 | bytes[i*2+1]) : 0;
            const int sample = (int16_t)((int)pcm * volume >> 8);
            const unsigned magnitude = (unsigned)(sample < 0 ? -sample : sample);
            host[i] = (int16_t)sample;
            ai->metrics.nonzero += sample != 0;
            ai->metrics.squares += (uint64_t)magnitude * magnitude;
            if (magnitude > ai->metrics.peak) ai->metrics.peak = magnitude;
        }
        ai->metrics.samples += n * 2;
        if (!ai->heard_pcm) {
            for (size_t i = 0; i < n * 2; ++i) {
                if (!host[i]) continue;
                ai->heard_pcm = 1;
                orre_xd_startup_checkpoint(ORRE_XD_AUDIO_NONZERO_PCM);
                break;
            }
        }
        ai->output.submit(ai->output.context, host, n);
        if (bytes) bytes += n * 4;
        frames -= n;
    }
}

static size_t dma_completed(void *context, uint64_t now) {
    AudioInterface *ai = context;
    if (!ai->running || now < ai->due) return 0;
    size_t frames = ai->length ? ai->length / 4 : ORRE_AI_BLOCK;
    const uint64_t lateness = now - ai->due;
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
    const uint64_t submit_start = measure ? orre_runtime_ticks(ai->runtime) : 0;
    submit_pcm(ai, pcm, frames);
    if (measure) ai->metrics.dma_submit_ticks += orre_runtime_ticks(ai->runtime) - submit_start;
    const uint64_t period = (uint64_t)frames * 10125 / 8;
    // 後続のpollで原作の通知を挟みながら短い遅れを取り戻す。
    // 長い中断のあとには取り戻せない分を再生せず、現時刻から続ける。
    if (lateness > MAX_RECOVERY_DELAY_TICKS) {
        ai->due = now + period;
        ++ai->metrics.dma_rebases;
    } else {
        ai->due += period;
    }
    if (ai->callback) {
        const uint64_t callback_start = measure ? orre_runtime_ticks(ai->runtime) : 0;
        ((void (*)(void))colo_fn_host(ai->callback))();
        if (measure) ai->metrics.dma_callback_ticks += orre_runtime_ticks(ai->runtime) - callback_start;
    }
    return 1;
}

static void dispose(void *context) {
    AudioInterface *ai = context;
    if (ai->output.dispose) ai->output.dispose(ai->output.context);
    free(ai);
}

int orre_ai_bind(OrreRuntime *runtime, const OrreAudioOutput *output) {
    if (!orre_runtime_active(runtime) || runtime->audio.context || !output) return 0;
    AudioInterface *ai = calloc(1, sizeof *ai);
    if (!ai) return 0;
    ai->runtime = runtime;
    ai->output = *output;
    if (runtime->xd_diagnostic_mode) ai->window_start = orre_runtime_ticks(runtime);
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
#if defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
        const OrreAudioOutput output = {0};
#else
        const char *audio = getenv("COLO_AUDIO");
        int muted = (audio && !strcmp(audio, "0")) || getenv("SMS_HEADLESS") != NULL;
        const OrreAudioOutput output = muted ? (OrreAudioOutput){0} : orre_ai_apple_output();
#endif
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
    if (ai->output.stop) ai->output.stop(ai->output.context);
}
