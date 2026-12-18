#ifndef ORRE_XD_AI_H
#define ORRE_XD_AI_H
#include "runtime_core.h"

enum { ORRE_AI_RATE = 32000, ORRE_AI_BLOCK = 160 };
enum { ORRE_AUDIO_ROUTE_OTHER, ORRE_AUDIO_ROUTE_SPEAKER, ORRE_AUDIO_ROUTE_A2DP, ORRE_AUDIO_ROUTE_COUNT };
typedef struct { uint32_t count; uint64_t first_ns, last_ns; } OrreAudioSilence;
typedef struct {
    uint32_t generation, app_us, output_us, io_us, target;
    uint32_t target_misses, raised_for_miss, raised_for_silence, lowered;
    int timing_available;
} OrreAudioDelay;
enum { ORRE_AUDIO_RESUME_HISTORY = 16 };
enum { ORRE_AUDIO_RESUME_WATCHING, ORRE_AUDIO_RESUME_TRIMMED, ORRE_AUDIO_RESUME_ENDED };
typedef struct {
    uint32_t generation, before_us, after_us, discarded_us, elapsed_us, status;
} OrreAudioResume;
enum { ORRE_AUDIO_TRACE_MOVE, ORRE_AUDIO_TRACE_SILENCE, ORRE_AUDIO_TRACE_DMA,
       ORRE_AUDIO_TRACE_FX_REQUEST, ORRE_AUDIO_TRACE_FX_ALLOCATED, ORRE_AUDIO_TRACE_FX_FAILED,
       ORRE_AUDIO_TRACE_FX_PLAY, ORRE_AUDIO_TRACE_FX_STOP, ORRE_AUDIO_TRACE_CAPACITY = 64 };
enum { ORRE_AUDIO_SYNTH_DSP_PENDING = 1, ORRE_AUDIO_SYNTH_ACTIVE = 2,
       ORRE_AUDIO_DMA_STALE = 4, ORRE_AUDIO_DMA_NO_SYNTH = 8 };
enum { ORRE_FX_NO_SAMPLE = 1, ORRE_FX_NO_VOICE = 2, ORRE_FX_NO_WORK = 3, ORRE_FX_UNKNOWN = 4 };
enum { ORRE_MIX_PROBE_VOICES = 64, ORRE_MIX_PROBE_RADIUS = 8, ORRE_MIX_PROBE_POINTS = 17,
       ORRE_MIX_PROBE_LIMIT = 3, ORRE_MIX_PROBE_STAGES = 4 };
enum { ORRE_MIX_VOICE, ORRE_MIX_AUX, ORRE_MIX_SUM, ORRE_MIX_LIMITED };
enum { ORRE_MIX_PLAYING = 1, ORRE_MIX_LOOP = 2, ORRE_MIX_END = 4,
       ORRE_MIX_STEAL = 8, ORRE_MIX_FIRST = 16, ORRE_MIX_LOOPING = 32, ORRE_MIX_PAST_END = 64 };
typedef struct {
    uint32_t slot, voice, sample, format, kind, aram, pitch, since_start;
    uint32_t flags, to_end, sound, effect;
} OrreMixVoiceNote;
typedef struct {
    uint64_t time_ns;
    uint32_t frame_offset, stage, channel, valid, count, source_slot, move;
    int64_t points[ORRE_MIX_PROBE_STAGES][ORRE_MIX_PROBE_POINTS];
    OrreMixVoiceNote voices[ORRE_MIX_PROBE_VOICES];
} OrreMixJumpNote;
typedef struct {
    uint64_t first_ns, last_ns;
    uint32_t kind, value, detail, flags, thread, move, sequence, sound;
} OrreAudioTraceEvent;

enum { ORRE_AUDIO_OUTPUT_UNAVAILABLE, ORRE_AUDIO_OUTPUT_DIRECT, ORRE_AUDIO_OUTPUT_CONVERTED };
enum {
    ORRE_XD_AUDIO_AI_INIT = 181,
    ORRE_XD_AUDIO_DMA_START,
    ORRE_XD_AUDIO_NONZERO_PCM,
    ORRE_XD_AUDIO_QUEUE_ENQUEUED,
    ORRE_XD_AUDIO_QUEUE_STARTED,
    ORRE_XD_AUDIO_QUEUE_ERROR,
    ORRE_XD_AUDIO_QUEUE_PLAYED_PCM,
    ORRE_XD_AUDIO_STREAM_STATUS,
    ORRE_XD_AUDIO_STREAM_STATUS_DONE,
    ORRE_XD_AUDIO_STREAM_REQUEST,
    ORRE_XD_AUDIO_STREAM_REQUEST_DONE,
    ORRE_XD_AUDIO_STREAM_TRANSFER,
    ORRE_XD_AUDIO_STREAM_TRANSFER_DONE,
};
typedef struct {
    uint64_t samples, nonzero, squares;
    // 時刻と処理時間は40.5 MHzのゲスト時計。PCMフレームは左右一組。
    uint64_t window_ticks, dma_frames, dma_max_late_ticks, dma_max_gap_ticks;
    uint64_t dma_submit_ticks, dma_callback_ticks;
    uint64_t mix_peak, mix_overrange_samples, mix_clipped_samples, dma_rail_samples;
    uint64_t output_samples, output_rail_positive, output_rail_negative;
    uint64_t route_dispose_ns, queue_prepare_ns, queue_start_ns;
    OrreWorkMetrics work;
    OrreAudioSilence route_silence[ORRE_AUDIO_ROUTE_COUNT];
    OrreAudioDelay route_delay[ORRE_AUDIO_ROUTE_COUNT];
    OrreAudioResume resume[ORRE_AUDIO_RESUME_HISTORY];
    uint32_t resume_count, resume_omitted;
    OrreAudioTraceEvent trace[ORRE_AUDIO_TRACE_CAPACITY];
    uint32_t trace_count, trace_dropped;
    double mix_input_squares, mix_output_squares;
    uint64_t mix_level_samples;
    uint32_t mix_output_peak, mix_jump_count, mix_jump_omitted;
    OrreMixJumpNote mix_jumps[ORRE_MIX_PROBE_LIMIT];
    uint32_t voice_samples, voices_min, voices_max, music_min, music_max, effects_min, effects_max;
    uint32_t peak, queued, returned, failures;
    uint32_t target_buffers, low_events, recoveries, silence_buffers;
    uint64_t queue_first_pcm_ns, queue_play_ns, refill_first_ns, pcm_enqueue_max_gap_ns;
    uint32_t refill_silence, refilling, window_target_crossings, window_shallow_returns, pcm_enqueued;
    int32_t window_minimum_buffers;
    uint32_t dma_dispatches, dma_rebases, drained, dropped_frames;
    uint32_t mix_blocks, mix_limited_blocks;
    uint32_t synth_callbacks, pcm_jumps, pcm_boundary_jumps;
    uint32_t dma_synth_missed, dma_fresh, dma_stale, dma_priming;
    uint32_t fx_requested, fx_failed, fx_played, fx_stopped;
    uint32_t stream_checks, stream_short_checks, stream_max_gap, stream_max_short;
    uint32_t bgm_wait_checks, bgm_max_late_samples;
    uint32_t bgm_half_samples, bgm_position_samples;
    double stream_max_short_ms, bgm_max_late_ms;
    uint64_t queue_input_frames, queue_played_frames, queue_padding_frames, queue_starved_ns;
    uint32_t pcm_ring_depth, pcm_ring_overflows;
    int32_t output_clock_ppm, output_clock_error_millibuffers, output_clock_limit_ppm;
    int queue_metrics_deferred;
    uint32_t device_rate, queue_rebuilds, session_generation, output_path;
    int32_t queue_status, minimum_buffers;
    int running, dma_active;
} OrreAudioMetrics;

typedef struct {
    void *context;
    void (*submit)(void *context, const int16_t *samples, size_t frames);
    void (*stop)(void *context);
    void (*dispose)(void *context);
    void (*metrics)(void *context, OrreAudioMetrics *summary);
} OrreAudioOutput;

int orre_ai_bind(OrreRuntime *runtime, const OrreAudioOutput *output);
OrreAudioOutput orre_ai_apple_output(void);
int orre_ai_take_metrics(OrreAudioMetrics *summary);
void orre_ai_trace_silence(unsigned output, unsigned count, uint64_t first_ns, uint64_t last_ns);
void orre_xd_audio_move(unsigned move, unsigned sequence);
void orre_xd_audio_synth_callback(void);
void orre_xd_audio_synth_blocked(uint32_t reason);
void orre_xd_audio_musyx_ring(void *base);
void orre_xd_audio_fx_request(uint32_t sound, uint32_t effect);
void orre_xd_audio_fx_fail(uint32_t effect, uint32_t reason);
int orre_xd_audio_fx_load_begin(void);
void orre_xd_audio_fx_load_end(int measured);
void orre_xd_musyx_voices(unsigned music, unsigned effects);
void orre_xd_musyx_output(void *destination, const void *left, const void *right);
int orre_xd_mix_probe_begin(void);
void orre_xd_mix_probe_voice(uint32_t slot, uint32_t voice, uint32_t sample, uint32_t format,
                            uint32_t kind, uint32_t end, uint32_t vid, const void *frames);
void orre_xd_mix_probe_aux(const void *bus);
void orre_xd_mix_probe_cue(uint32_t vid, uint32_t sound, uint32_t effect);
void orre_xd_mix_probe_cry(uint32_t sound);
void AIInit(void *stack);
void AIInitDMA(uint32_t address, uint32_t length);
void *AIRegisterDMACallback(void *callback);
void AIStartDMA(void);
void AIStopDMA(void);
#endif
