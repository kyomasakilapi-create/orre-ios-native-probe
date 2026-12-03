#ifndef ORRE_XD_FIFO_SDK_H
#define ORRE_XD_FIFO_SDK_H
#include "xd_fifo.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "function_dispatch.h"
/* SDKの32bit出力を明示的にBEへ書く。bind/unbindは描画所有スレッドで行い、
 * 必ずFIFO closeより先にunbindする。全ゲーム関数表は別途接続する。 */
int orre_xd_fifo_sdk_bind(OrreXdFifo *state);
int orre_xd_fifo_sdk_unbind(void);
void orre_xd_report_renderer_fatal(const char *message, const void *caller);
int orre_xd_fifo_sdk_dispatch(const OrreDispatchState *dispatch);
/* static関数表と追加領域はSDK解除まで保持する。レンダラーは呼出側が準備する。 */
int orre_xd_fifo_sdk_bind_game(OrreXdFifo *state, void *init_object,
                              const OrreFunctionEntry *functions, size_t count,
                              const OrreExtraState *extra);
/* SDKとOS・DVD・VIで同じ関数表を借用する。SDK解除まで有効。 */
OrreDispatchState *orre_xd_fifo_sdk_game_dispatch(void);
/* --fifo-sdk付きの原作関数表に生成される。版照合・MEM1配置後、初期化関数の前に呼ぶ。 */
int orre_retail_bind_fifo(OrreXdFifo *state, const OrreDiscRevision *revision, const OrreExtraState *extra);
int orre_xd_fifo_sdk_init_object(void *object);
void *orre_xd_GXInit(void *base,uint32_t size);
void orre_xd_GXAbortFrame(void);
uint16_t orre_xd_mmio_read16(uint32_t address);
uint32_t orre_xd_mmio_read32(uint32_t address);
void orre_xd_wgpipe_i8(uint8_t value);
void orre_xd_wgpipe_i16(uint16_t value);
void orre_xd_wgpipe_i32(uint32_t value);
void orre_xd_GXInitFifoBase(void *object,void *base,uint32_t size);
void orre_xd_GXInitFifoPtrs(void *object,void *read,void *write);
void orre_xd_before_layer_fifo_free(void *buffer);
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
void orre_xd_GXSaveCPUFifo(void *object);
void orre_xd_GXSaveGPFifo(void *object);
void *orre_xd_GXSetBreakPtCallback(void *callback);
void orre_xd_GXEnableBreakPt(void *pointer);
void orre_xd_GXDisableBreakPt(void);
void orre_xd_GXFlush(void);
#ifdef __cplusplus
}
#endif
#endif
