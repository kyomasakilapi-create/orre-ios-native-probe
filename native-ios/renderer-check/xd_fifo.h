#ifndef ORRE_XD_FIFO_H
#define ORRE_XD_FIFO_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "runtime_core.h"
typedef struct OrreXdFifo OrreXdFifo;
typedef struct {
    uint32_t base,size,read,write,count,high,low;
    int cpu,gpu,wrapped,breakpoint;
} OrreXdFifoInfo;
/* 描画所有スレッド専用。runtimeとMEM1はcloseまで保持する。
 * SDKのFIFOオブジェクト配置を使う接続基盤。全ゲームのSDK登録表は別途接続する。
 * 表示リストはゲストMEM1で範囲を検査し、外側のFIFOを進めずに記録する。
 * faultが立った後はcloseし、GXを再初期化してから再開する。 */
OrreXdFifo *orre_xd_fifo_open(OrreRuntime *runtime);
int orre_xd_fifo_close(OrreXdFifo *state);
int orre_xd_fifo_retain(OrreXdFifo *state);
int orre_xd_fifo_release(OrreXdFifo *state);
int orre_xd_fifo_save(OrreXdFifo *state,void *object,int gpu);
int orre_xd_fifo_cancel_breakpoint(OrreXdFifo *state);
int orre_xd_fifo_discard_gp(OrreXdFifo *state);
int orre_xd_fifo_init(OrreXdFifo *state,void *object,void *buffer,uint32_t size);
int orre_xd_fifo_reinitialize(OrreXdFifo *state,void *object,void *buffer,uint32_t size);
int orre_xd_fifo_release_layer_ring(OrreXdFifo *state,void *buffer);
int orre_xd_fifo_pointers(OrreXdFifo *state,void *object,void *read,void *write);
int orre_xd_fifo_limits(OrreXdFifo *state,void *object,uint32_t high,uint32_t low);
int orre_xd_fifo_info(OrreXdFifo *state,void *object,OrreXdFifoInfo *info);
void *orre_xd_fifo_bound(OrreXdFifo *state,int gpu);
OrreGuestWindow *orre_xd_fifo_window(OrreXdFifo *state);
int orre_xd_fifo_cpu(OrreXdFifo *state,void *object);
int orre_xd_fifo_gpu(OrreXdFifo *state,void *object);
/* 原作はGP接続で直ちに読取りを始める。CPUと同じリングの確定済み区間も同期実行する。 */
int orre_xd_fifo_submit(OrreXdFifo *state,void *object);
int orre_xd_fifo_submit_frame(OrreXdFifo *state, void *object, int allow_audio);
int orre_xd_fifo_flush(OrreXdFifo *state);
int orre_xd_fifo_breakpoint(OrreXdFifo *state,void *pointer,OrreEventFunction callback,void *context,uint32_t token);
int orre_xd_fifo_run(OrreXdFifo *state);
uint32_t orre_xd_fifo_pi_write(const OrreXdFifo *state);
int orre_xd_fifo_fault(const OrreXdFifo *state);
const char *orre_xd_fifo_error(const OrreXdFifo *state);
#ifdef __cplusplus
}
#endif
#endif
