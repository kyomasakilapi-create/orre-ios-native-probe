#ifndef ORRE_DVD_SERVICES_H
#define ORRE_DVD_SERVICES_H
#include "runtime_core.h"
#include "function_dispatch.h"
#define ORRE_DVD_HANDLES 64
typedef struct OrreDvd OrreDvd;
typedef struct {
    OrreDvd *owner;
    uint32_t address, entry, serial, callback;
    int pending;
} OrreDvdHandle;
struct OrreDvd {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    OrreDiscReader *reader;
    uint64_t generation;
    OrreDvdHandle handles[ORRE_DVD_HANDLES];
    uint32_t serial;
    size_t pending;
    int initialized, auto_fatal;
};
/* reader/runtime/dispatchとそれらのcontextはunbindまで保持する。
 * 同期I/O後、非同期APIの完了通知だけをruntimeへ遅延する。別スレッドは作らない。 */
int orre_dvd_bind(OrreDvd *dvd, OrreRuntime *runtime, OrreDispatchState *dispatch, OrreDiscReader *reader);
int orre_dvd_unbind(OrreDvd *dvd);
/* 検証終了時の後始末。SDKのDVDCancel実装ではない。完了通知を取り消してunbindする。 */
int orre_dvd_shutdown(OrreDvd *dvd);
void DVDInit(void);
int32_t DVDConvertPathToEntrynum(const void *path);
int32_t DVDFastOpen(int32_t entry, void *info);
int32_t DVDOpen(const void *path, void *info);
int32_t DVDClose(void *info);
int32_t DVDReadPrio(void *info, void *buffer, int32_t length, int32_t offset, int32_t priority);
int32_t DVDReadAsyncPrio(void *info, void *buffer, int32_t length, int32_t offset, void *callback, int32_t priority);
int32_t DVDSeekAsyncPrio(void *info, int32_t offset, void *callback, int32_t priority);
int32_t DVDGetCommandBlockStatus(void *info);
int32_t DVDGetDriveStatus(void);
void *DVDGetCurrentDiskID(void);
void DVDSetAutoFatalMessaging(int32_t enabled);
#endif
