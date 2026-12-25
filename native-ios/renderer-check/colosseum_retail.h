#ifndef ORRE_COLOSSEUM_RETAIL_H
#define ORRE_COLOSSEUM_RETAIL_H

#include "runtime_core.h"
#include "video.h"
#include "xd_pad.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    int (*start_renderer)(void *context);
    void (*stop_renderer)(void *context);
    OrreVideoPresent present;
    void (*stage)(void *context, const char *message);
    const OrrePadBackend *pad;
    void (*call_failure)(void *context, const char *message);
} OrreGc6e01RetailHost;

/* Called on the game thread after the disc check, DOL load and arena preparation.
 * The caller keeps the disc, runtime and host alive and unbinds the runtime on return. */
int orre_gc6e01_retail_enter(OrreRuntime *runtime, OrreDiscReader *reader, const OrreDiscDolMap *dol,
                             const OrreGc6e01RetailHost *host, int32_t *exit_code, char *error, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
