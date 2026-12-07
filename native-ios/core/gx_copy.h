#ifndef ORRE_GX_COPY_H
#define ORRE_GX_COPY_H
#include "runtime_core.h"
#include "function_dispatch.h"
typedef struct OrreGXCopy OrreGXCopy;
/* 最初のEFBバックエンド。RGBA8の色と24bit深度を所有する。単一のゲーム実行権で使う。
 * 今回は等倍・非AA・ガンマ1.0・プログレッシブのみ。未対応のコピーを成功扱いにしない。
 * 原作の頂点/FIFO/TEV描画は、このバックエンドへまだ接続していない。 */
OrreGXCopy *orre_gx_copy_bind(OrreRuntime *runtime,OrreDispatchState *dispatch,uint32_t width,uint32_t height,
                             void *interrupt_context,char *error,size_t capacity);
void orre_gx_copy_set_sync_backend(OrreGXCopy *gx, void (*emit)(uint16_t));
void orre_gx_copy_gpu_sync(uint16_t token);
int orre_gx_copy_shutdown(OrreGXCopy *gx);
int orre_gx_copy_upload(OrreGXCopy *gx,const unsigned char *rgba,size_t stride,size_t size);
int orre_gx_copy_display(OrreGXCopy *gx,void *destination,int clear,char *error,size_t capacity);
/* RGBAを一つのBE論理値0xRRGGBBAAで受ける、移植側の明示的な接続点。 */
void colo_GXSetCopyClear(uint32_t rgba,uint32_t depth);
void GXSetDispCopySrc(uint16_t left,uint16_t top,uint16_t width,uint16_t height);
void GXSetDispCopyDst(uint16_t width,uint16_t height);
uint32_t GXSetDispCopyYScale(float scale);
void GXSetDispCopyGamma(uint32_t gamma);
void GXSetDispCopyFrame2Field(uint32_t mode);
void GXSetCopyClamp(uint32_t clamp);
void GXSetCopyFilter(uint8_t aa,const void *samples,uint8_t vertical,const void *filter);
void GXCopyDisp(void *destination,uint8_t clear);
void GXPokeARGB(uint16_t x,uint16_t y,uint32_t argb);
void GXPeekARGB(uint16_t x,uint16_t y,void *argb);
void GXPokeZ(uint16_t x,uint16_t y,uint32_t depth);
void GXPeekZ(uint16_t x,uint16_t y,void *depth);
void *GXSetDrawDoneCallback(void *callback);
void *GXSetDrawSyncCallback(void *callback);
void GXSetDrawDone(void);
void GXDrawDone(void);
void GXSetDrawSync(uint16_t token);
uint16_t GXReadDrawSync(void);
void GXFlush(void);
void GXPixModeSync(void);
#endif
