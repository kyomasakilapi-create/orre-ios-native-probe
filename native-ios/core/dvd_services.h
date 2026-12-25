#ifndef ORRE_DVD_SERVICES_H
#define ORRE_DVD_SERVICES_H
#include "runtime_core.h"
#include "function_dispatch.h"
#define ORRE_DVD_HANDLES 64
typedef struct OrreDvd OrreDvd;
typedef struct OrreDvdOverlay OrreDvdOverlay;
typedef struct {
    OrreDvd *owner;
    uint32_t address, offset, size, serial, callback;
    int pending;
} OrreDvdHandle;
struct OrreDvd {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    OrreDiscReader *reader;
    uint64_t generation;
    uint64_t disc_size, next_overlay_offset;
    uint32_t disc_entries, next_entry;
    OrreDvdOverlay *overlays;
    OrreDvdHandle handles[ORRE_DVD_HANDLES];
    uint32_t serial, startup_trace;
    size_t pending;
    int initialized, auto_fatal;
};
/* reader/runtime/dispatchとそれらのcontextはunbindまで保持する。
 * 同期I/O後、非同期APIの完了通知だけをruntimeへ遅延する。別スレッドは作らない。 */
int orre_dvd_bind(OrreDvd *dvd, OrreRuntime *runtime, OrreDispatchState *dispatch, OrreDiscReader *reader);
int orre_dvd_unbind(OrreDvd *dvd);
/* 終了時にコールバックを抑止して全ハンドルを解除する。 */
int orre_dvd_shutdown(OrreDvd *dvd);
void DVDInit(void);
int32_t DVDConvertPathToEntrynum(const void *path);
int32_t DVDFastOpen(int32_t entry, void *info);
int32_t DVDOpen(const void *path, void *info);
int32_t DVDClose(void *info);
int32_t DVDReadPrio(void *info, void *buffer, int32_t length, int32_t offset, int32_t priority);
int32_t DVDReadAsyncPrio(void *info, void *buffer, int32_t length, int32_t offset, void *callback, int32_t priority);
int32_t DVDSeekAsyncPrio(void *info, int32_t offset, void *callback, int32_t priority);
int32_t DVDCancel(void *info);
int32_t DVDGetCommandBlockStatus(void *info);
int32_t DVDGetDriveStatus(void);
void *DVDGetCurrentDiskID(void);
void DVDSetAutoFatalMessaging(int32_t enabled);

uint32_t colo_fst_count(void);
const char *colo_fst_name(int32_t entry);
int32_t colo_fst_entry(int32_t entry, uint32_t *offset, uint32_t *size, int32_t *directory);
int32_t colo_fst_find(const char *path, uint32_t *offset, uint32_t *size);
int64_t colo_disc_read(void *destination, uint64_t offset, uint64_t length);
int32_t colo_disc_rebuild(int32_t entry, const uint8_t *head, uint32_t head_size, uint32_t from,
                          const uint8_t *tail, uint32_t tail_size);
int32_t colo_disc_overlay(int32_t entry, const uint8_t *head, uint32_t head_size,
                          const uint8_t *tail, uint32_t tail_size);
int32_t colo_disc_add_file(const char *name, const uint8_t *data, uint32_t size);
int32_t colo_disc_add_space(const char *name, uint32_t capacity);
int32_t colo_disc_fill(int32_t entry, const uint8_t *data, uint32_t size);
#endif
