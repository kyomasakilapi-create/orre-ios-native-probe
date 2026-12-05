#ifndef ORRE_XD_AI_H
#define ORRE_XD_AI_H
#include "runtime_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { ORRE_AI_RATE = 32000, ORRE_AI_BLOCK = 160 };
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
    OrreWorkMetrics work;
    uint32_t peak, queued, returned, failures;
    uint32_t dma_dispatches, dma_rebases, drained, dropped_frames;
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
void AIInit(void *stack);
void AIInitDMA(uint32_t address, uint32_t length);
void AIStartDMA(void);
void AIStopDMA(void);
#ifdef __cplusplus
}
#endif
#endif
