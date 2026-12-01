#ifndef ORRE_XD_BOOTSTRAP_H
#define ORRE_XD_BOOTSTRAP_H
#ifdef __cplusplus
extern "C" {
#endif
#include "video.h"

typedef enum {
    ORRE_XD_DISC_VERIFIED,
    ORRE_XD_SERVICES_READY,
    ORRE_XD_CONSTRUCTORS_DONE,
    ORRE_XD_ORIGINAL_ENTERED,
    ORRE_XD_ORIGINAL_RETURNED,
} OrreXdBootPhase;

typedef struct {
    void *context;
    int (*start_renderer)(void *context);
    void (*stop_renderer)(void *context);
    OrreVideoPresent present;
    void (*milestone)(void *context, OrreXdBootPhase phase);
} OrreXdBootHost;

/* 呼出側が保持するreaderから固定版のディスクを照合し、静的生成した原作の入口を実行する。 */
int orre_xd_boot_retail(OrreDiscReader *reader, const OrreXdBootHost *host, char *error, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
