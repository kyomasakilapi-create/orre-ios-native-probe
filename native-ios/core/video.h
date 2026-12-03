#ifndef ORRE_VIDEO_H
#define ORRE_VIDEO_H
#include "runtime_core.h"
#include "function_dispatch.h"
typedef struct OrreVideo OrreVideo;
typedef struct {
    const unsigned char *yuyv;
    size_t size;
    uint32_t width,height,stride,retrace;
    int black;
    uint32_t xfb_guest;
} OrreVideoFrame;
typedef void (*OrreVideoPresent)(void *context,const OrreVideoFrame *frame);
/* 公称NTSC/MPAL/EURGB60は60000/1001Hz、PALは50Hz。iPhoneの物理走査線を再現しない。
 * queueは8バイト、interrupt_contextは0x2c8バイトを呼出側が保持する。
 * presentのframeとyuyvは呼出し中のみ有効。同じ実行権の中で処理し、必要ならコピーする。 */
OrreVideo *orre_video_bind(OrreRuntime *runtime,OrreDispatchState *dispatch,void *queue,void *interrupt_context,
                            int dtv,OrreVideoPresent present,void *context,char *error,size_t capacity);
/* VIWaitForRetraceのフレームが残る間は終了を拒否。停止時は先にSDK待機中の子を終了する。 */
int orre_video_shutdown(OrreVideo *video);
void VIInit(void);
void VIConfigure(const void *mode);
void VISetNextFrameBuffer(void *buffer);
void *VIGetNextFrameBuffer(void);
void *VIGetCurrentFrameBuffer(void);
void VISetBlack(int32_t black);
void VIFlush(void);
uint32_t VIGetRetraceCount(void);
uint32_t VIGetNextField(void);
uint32_t VIGetTvFormat(void);
uint32_t VIGetDTVStatus(void);
uint32_t VIGetScanMode(void);
void *VISetPreRetraceCallback(void *callback);
void *VISetPostRetraceCallback(void *callback);
void VIWaitForRetrace(void);
int32_t colo_fps(void);
int32_t colo_vi_is_half_tick(void);
#endif
