#ifndef ORRE_XD_BOOTSTRAP_H
#define ORRE_XD_BOOTSTRAP_H
#ifdef __cplusplus
extern "C" {
#endif
#include "video.h"
#include "xd_ai.h"
#include "xd_card.h"
#include "xd_pad.h"

typedef enum {
    ORRE_XD_DISC_VERIFIED,
    ORRE_XD_SERVICES_READY,
    ORRE_XD_CONSTRUCTORS_DONE,
    ORRE_XD_ORIGINAL_ENTERED,
    ORRE_XD_ORIGINAL_RETURNED,
    ORRE_XD_HOST_STOPPED,
    ORRE_XD_STARTUP_FIRST = 100,
    ORRE_XD_FIRST_DRAW = 149,
    ORRE_XD_AUDIO_DRIVER_INIT = 169,
    ORRE_XD_AUDIO_SAMPLE_LOAD = 170,
    ORRE_XD_AUDIO_SAMPLE_WAIT = 171,
    ORRE_XD_AUDIO_SAMPLE_READY = 172,
    ORRE_XD_AUDIO_BGM = 177,
    ORRE_XD_AUDIO_SE = 178,
    ORRE_XD_AUDIO_STREAM = 179,
    ORRE_XD_TITLE = 194,
    ORRE_XD_TITLE_MENU,
    ORRE_XD_NEW_GAME,
    ORRE_XD_CONTINUE,
    ORRE_XD_PLAYER_UPDATE,
    ORRE_XD_CARD_READ = ORRE_XD_CARD_READ_STEP,
    ORRE_XD_CARD_WRITE = ORRE_XD_CARD_WRITE_STEP,
    ORRE_XD_STARTUP_LAST = ORRE_XD_CARD_WRITE,
} OrreXdBootPhase;

typedef struct {
    void *context;
    int (*start_renderer)(void *context);
    void (*stop_renderer)(void *context);
    OrreVideoPresent present;
    void (*milestone)(void *context, OrreXdBootPhase phase);
    void (*diagnostic)(void *context, const char *message);
    int diagnostic_mode;
    int (*take_warning_a)(void *context);
    int trace_frames;
    const OrrePadBackend *pad_backend;
    /* ホスト所有スレッドの原作入口・メインループ境界でだけ呼ぶ。非0で通常の復帰を要求する。 */
    int (*should_stop)(void *context);
    /* 描画開始後に開く。成功時に各出力を移譲する。失敗時はファクトリー側が後始末する。 */
    int (*open_pad)(void *context, OrrePadBackend *backend, char *error, size_t capacity);
    int (*open_audio)(void *context, OrreAudioOutput *output, char *error, size_t capacity);
} OrreXdBootHost;

enum { ORRE_XD_BOOT_FAILED = 0, ORRE_XD_BOOT_RETURNED = 1, ORRE_XD_BOOT_STOPPED = 2 };
/* 呼出側が保持するreaderから固定版のディスクを照合し、静的生成した原作の入口を実行する。 */
int orre_xd_boot_retail(OrreDiscReader *reader, const OrreXdBootHost *host, char *error, size_t capacity);
/* 変換された原作の最上位ループにだけ接続する。戻り値を条件に通常のreturnで復帰する。 */
int32_t orre_xd_should_stop(void);
#ifdef ORRE_XD_BOOT_SELFTEST
int orre_xd_boot_memory_selftest(void);
int orre_xd_boot_pad_selftest(void);
int orre_xd_boot_halt_copy_selftest(void);
int orre_xd_boot_perf_sync_selftest(void);
int orre_xd_boot_material_selftest(void);
int orre_xd_boot_warning_fade_selftest(void);
int orre_xd_boot_audio_selftest(void);
int orre_xd_boot_stream_selftest(void);
int orre_xd_boot_fifo_selftest(const OrreXdBootHost *host, int reject_active);
#endif
#ifdef __cplusplus
}
#endif
#endif
