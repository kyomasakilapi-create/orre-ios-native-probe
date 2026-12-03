#ifndef ORRE_XD_RENDER_DIAGNOSTICS_H
#define ORRE_XD_RENDER_DIAGNOSTICS_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    unsigned nonblack, total;
} OrreXdPixelCounts;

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
} OrreXdRenderSummary;

/* 呼び出しは既存のGX/VIの実行権内。画素は一時的に読み、件数のみを返す。 */
void orre_sms_gx_diagnostics_enable(int enable);
void orre_sms_gx_diagnostics_set_fatal(void (*report)(const char *, const void *));
int orre_sms_gx_diagnostics_take(const void *displayed, OrreXdRenderSummary *summary);
#ifdef __cplusplus
}
#endif
#endif
