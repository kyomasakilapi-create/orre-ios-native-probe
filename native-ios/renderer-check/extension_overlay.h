#ifndef ORRE_EXTENSION_OVERLAY_H
#define ORRE_EXTENSION_OVERLAY_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    ORRE_OVERLAY_NOTICE,
    ORRE_OVERLAY_STATUS,
    ORRE_OVERLAY_BANNER,
    ORRE_OVERLAY_BOARD,
    ORRE_OVERLAY_REPLAY,
    ORRE_OVERLAY_PANELS,
    ORRE_OVERLAY_TEXT_CAPACITY = 1024,
};

void GXPC_ExtOverlaySet(int panel, const char *text);
int orre_renderer_overlay_read(int panel, char text[ORRE_OVERLAY_TEXT_CAPACITY], uint64_t *revision);
void orre_renderer_overlay_clear(void);

#ifdef __cplusplus
}
#endif
#endif
