#ifndef ORRE_OS_THREADS_H
#define ORRE_OS_THREADS_H
#include "runtime_core.h"
#include "function_dispatch.h"
typedef struct OrreThreads OrreThreads;
/* Apple ARM64とWindows x64実行ビルド用の協調スケジューラー。ゲームコードの実行権は常に一つ。
 * main_threadは呼出側で確保した0x318バイトのゲストTCB。idle_contextは別の0x2c8バイト。
 * 両方をshutdownまで保持し、bind/shutdownは同じスレッドで行う。
 * タイマー通知は安全な地点で受ける。非協調の割り込み、OSCancelThread、優先度継承は未実装。 */
OrreThreads *orre_threads_bind(OrreRuntime *runtime,OrreDispatchState *dispatch,void *main_thread,
                               void *idle_context,char *error,size_t capacity);
/* 実行権を持つゲストスレッドからだけ真を返す。ctxはbindが返したスケジューラー。 */
int orre_threads_has_execution(const void *ctx);
/* ホスト側終了専用。SDK待機中の子を停止してjoinする。実行中の子を外から止めるAPIではない。 */
int orre_threads_shutdown(OrreThreads *threads,char *error,size_t capacity);
int32_t OSCreateThread(void *thread,void *entry,void *parameter,void *stack,uint32_t size,int32_t priority,uint16_t attribute);
int32_t OSResumeThread(void *thread);
int32_t OSSuspendThread(void *thread);
void *OSGetCurrentThread(void);
void OSYieldThread(void);
void OSInitThreadQueue(void *queue);
void OSSleepThread(void *queue);
/* 待機中に終了するときだけ、スケジューラーのロックを解放してから後始末を呼ぶ。 */
void orre_threads_sleep_scoped(void *queue, void (*cancel)(void *), void *context);
void OSWakeupThread(void *queue);
int32_t OSSetThreadPriority(void *thread,int32_t priority);
int32_t OSGetThreadPriority(void *thread);
int32_t OSJoinThread(void *thread,void *value);
void OSDetachThread(void *thread);
void *OSSetIdleFunction(void *entry, void *parameter, void *stack, uint32_t size);
#endif
