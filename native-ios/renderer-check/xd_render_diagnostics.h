#ifndef ORRE_XD_RENDER_DIAGNOSTICS_H
#define ORRE_XD_RENDER_DIAGNOSTICS_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    unsigned nonblack, total;
} OrreXdPixelCounts;

typedef enum {
    ORRE_GX_BEGIN, ORRE_FIFO_RECORDED_BYTES, ORRE_FIFO_PLAYED_BYTES,
    ORRE_LIST_API, ORRE_LIST_FIFO, ORRE_LIST_REJECT, ORRE_LIST_CACHED_RUN,
    ORRE_PRIMITIVE, ORRE_VERTICES_INPUT, ORRE_VERTICES_KEPT, ORRE_PRIMITIVE_EMPTY,
    ORRE_PRIMITIVE_NO_POSITION, ORRE_PRIMITIVE_INDICES,
    ORRE_FIFO_UNKNOWN, ORRE_FIFO_TRUNCATED,
    ORRE_DRAW_TEXTURED, ORRE_DRAW_COLOR_MASKED, ORRE_TEXTURE_BOUND, ORRE_TEXTURE_TRANSPARENT,
    ORRE_TEXTURE_BLACK, ORRE_TEXTURE_FROM_EFB, ORRE_TEXTURE_FALLBACK,
    ORRE_COPY_SETUP_NO_FLUSH,
    ORRE_METAL_DRAW, ORRE_METAL_COMMIT, ORRE_METAL_COMPLETE, ORRE_METAL_ERROR,
    ORRE_METAL_NO_PROGRAM, ORRE_METAL_LINK, ORRE_METAL_CULL, ORRE_METAL_TARGET,
    ORRE_METAL_PIPELINE, ORRE_METAL_SCISSOR, ORRE_METAL_VERTEX, ORRE_METAL_INDEX,
    ORRE_METAL_PRESENT, ORRE_FIFO_SYNC_TOKENS, ORRE_FIFO_SYNC_WAITS,
    ORRE_GX_STATE_CHANGES, ORRE_GX_STATE_SPLITS, ORRE_METAL_PIPELINE_BIND,
    ORRE_PIPELINE_CREATE, ORRE_TEXTURE_CONVERT, ORRE_TEXTURE_CACHE_HIT,
    ORRE_EFB_COPY_DISPLAY, ORRE_EFB_COPY_TEXTURE, ORRE_EFB_COPY_REUSE,
    ORRE_ORDERED_DEPTH_CALLS, ORRE_GX_RANGES, ORRE_GX_RANGES_MERGED,
    ORRE_GEOMETRY_CHECKED, ORRE_GEOMETRY_REPEAT,
    ORRE_XF_BATCH_SPLIT, ORRE_BP_BATCH_SPLIT, ORRE_ASYNC_XFB,
    ORRE_XF_UNUSED_WRITE, ORRE_BP_UNUSED_TEXTURE_WRITE, ORRE_TOKEN_BATCH_JOIN, ORRE_ARENA_PACKED,
    ORRE_FORMAT_BATCH_SPLIT, ORRE_METAL_DRAW_CALL, ORRE_TRACE_COUNT
} OrreXdRenderEvent;

typedef struct {
    unsigned sampled, nonblack, nonzero_alpha;
} OrreXdTexturePixels;

typedef enum {
    ORRE_RENDER_FIFO, ORRE_RENDER_VERTEX, ORRE_RENDER_TEV, ORRE_RENDER_TEXTURE,
    ORRE_RENDER_METAL, ORRE_RENDER_WAIT, ORRE_RENDER_AUDIO, ORRE_RENDER_SHADER, ORRE_RENDER_PIPELINE,
    ORRE_RENDER_EFB_COPY, ORRE_RENDER_STAGE_COUNT
} OrreRenderStage;

typedef struct {
    unsigned frames, draws, min_draws, max_draws;
    unsigned tev_writes, texture_loads, texture_unmapped, texture_uploads;
    uint32_t last_texture_physical;
    unsigned tev_stages;
    uint32_t tev_state_hash;
    unsigned copies_without_destination;
    uint32_t sampled_xfb, last_xfb;
    unsigned width, height;
    OrreXdPixelCounts efb, copied_xfb, displayed_xfb;
    int displayed_xfb_exists;
    uint64_t frame_from, frame_through, sampled_frame, displayed_frame;
    uint64_t first_draw_serial, last_draw_serial, last_committed_serial, last_completed_serial, last_error_serial;
    uint64_t completed_draw_from_frame, completed_draw_through_frame, completed_draws;
    uint32_t textured_blend, textured_depth, textured_alpha_test;
    uint32_t textured_scissor_tl, textured_scissor_br, textured_tev_order;
    unsigned last_texture_format, last_texture_width, last_texture_height;
    OrreXdTexturePixels texture_pixels;
    uint64_t events[ORRE_TRACE_COUNT], time_ns[ORRE_RENDER_STAGE_COUNT];
    unsigned shader_compiles;
    uint64_t texture_cache_ns[2], peak_frame_ns[ORRE_RENDER_STAGE_COUNT];
} OrreXdRenderSummary;

/* 呼び出しは既存のGX/VIの実行権内。画素は一時的に読み、件数のみを返す。 */
typedef uint64_t (*OrreRenderAudioService)(void *context);
void orre_sms_gx_set_audio_service(OrreRenderAudioService service, void *context);
uint64_t orre_sms_gx_service_audio(void);
void orre_sms_gx_set_wait_checkpoint(void (*checkpoint)(void *, const char *), void *context);
void orre_sms_gx_wait_checkpoint(const char *function);
void orre_sms_gx_begin_fifo_sync_batch(void);
void orre_sms_gx_end_fifo_sync_batch(void);
static inline void orre_sms_gx_wait_with_audio(int (*wait)(void *, uint64_t), void *context) {
    uint64_t timeout;
    while ((timeout = orre_sms_gx_service_audio()) && !wait(context, timeout)) {}
}
/* 独立した診断スレッドから読める。戻り値は現在処理中の区分+1、0はFIFO外。 */
unsigned orre_sms_gx_active_stage(uint64_t *elapsed_ms);
int orre_sms_gx_begin_stage(OrreRenderStage stage);
void orre_sms_gx_end_stage(int previous);
void orre_sms_gx_set_resume_fast(int (*active)(void));
void orre_sms_gx_set_optimization(int enabled);
int orre_sms_gx_optimization(void);
void orre_sms_gx_set_profile(int enabled);
uint64_t orre_sms_gx_texture_begin(void);
void orre_sms_gx_texture_end(uint64_t start, int converted);
typedef struct {
    int scale, anisotropy, msaa, efb_width, efb_height;
} OrreXdRenderQuality;
enum {
    ORRE_MAG_NEAREST = 1u << 0, ORRE_MAG_LINEAR = 1u << 1,
    ORRE_MIN_NEAREST = 1u << 2, ORRE_MIN_LINEAR = 1u << 3,
    ORRE_MIP_NONE = 1u << 4, ORRE_MIP_NEAREST = 1u << 5, ORRE_MIP_LINEAR = 1u << 6,
    ORRE_MIP_EFFECT = 1u << 7
};
// Configure before the first frame, with the renderer bound to the calling thread.
int orre_sms_gx_configure_quality(int scale, int anisotropy, int msaa, OrreXdRenderQuality *actual);
void orre_sms_gx_request_scale(int scale);
int orre_sms_gx_take_scale_result(OrreXdRenderQuality *actual);
static inline int orre_gx_scale_for_cadence(int scale, int ceiling, unsigned low, unsigned stable) {
    if (scale > 1 && low >= 3) return scale - 1;
    if (scale < ceiling && stable >= 30) return scale + 1;
    return scale;
}
int orre_sms_gx_queue_xfb(const void *address, int *width, int *height);
int orre_sms_gx_async_xfb_ready(void);
int orre_sms_gx_take_xfb(void *pixels, size_t bytes);
void orre_sms_gx_cancel_xfb(void);
unsigned orre_sms_gx_quality_filters(void);
void orre_sms_gx_diagnostics_enable(int enable);
void orre_sms_gx_diagnostics_set_fatal(void (*report)(const char *, const void *));
int orre_sms_gx_diagnostics_take(const void *displayed, OrreXdRenderSummary *summary);
uint64_t orre_sms_gx_displayed_frame(const void *displayed);
void orre_sms_gx_render_event(OrreXdRenderEvent event, uint32_t amount, uint64_t serial);
int orre_sms_gx_render_measuring(void);
void orre_sms_gx_texture_probe(unsigned format, unsigned width, unsigned height, const OrreXdTexturePixels *pixels);
#ifdef __cplusplus
}

class OrreRenderTimer {
    int previous_;
public:
    explicit OrreRenderTimer(OrreRenderStage stage) : previous_(orre_sms_gx_begin_stage(stage)) {}
    ~OrreRenderTimer() { orre_sms_gx_end_stage(previous_); }
    OrreRenderTimer(const OrreRenderTimer &) = delete;
    OrreRenderTimer &operator=(const OrreRenderTimer &) = delete;
};
#endif
#endif
