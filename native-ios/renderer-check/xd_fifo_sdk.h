#ifndef ORRE_XD_FIFO_SDK_H
#define ORRE_XD_FIFO_SDK_H
#include "xd_fifo.h"
#ifdef __cplusplus
extern "C" {
#endif
/* SDKの32bit出力を明示的にBEへ書く。bind/unbindは描画所有スレッドで行い、
 * 必ずFIFO closeより先にunbindする。全ゲーム関数表は別途接続する。 */
int orre_xd_fifo_sdk_bind(OrreXdFifo *state);
int orre_xd_fifo_sdk_unbind(void);
void orre_xd_GXInitFifoBase(void *object,void *base,uint32_t size);
void orre_xd_GXInitFifoPtrs(void *object,void *read,void *write);
void orre_xd_GXInitFifoLimits(void *object,uint32_t high,uint32_t low);
void orre_xd_GXSetCPUFifo(void *object);
void orre_xd_GXSetGPFifo(void *object);
void *orre_xd_GXGetCPUFifo(void);
void *orre_xd_GXGetGPFifo(void);
void orre_xd_GXGetFifoPtrs(void *object,void *read,void *write);
void *orre_xd_GXGetFifoBase(void *object);
uint32_t orre_xd_GXGetFifoSize(void *object);
void orre_xd_GXGetFifoLimits(void *object,void *high,void *low);
void orre_xd_GXGetGPStatus(void *high,void *low,void *readIdle,void *commandIdle,void *breakpoint);
void orre_xd_GXGetFifoStatus(void *object,void *high,void *low,void *count,void *cpu,void *gpu,void *wrap);
#ifdef __cplusplus
}
#endif
#endif
