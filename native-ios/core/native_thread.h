#ifndef ORRE_NATIVE_THREAD_H
#define ORRE_NATIVE_THREAD_H
#include "thread_stack.h"
typedef void *(*OrreThreadEntry)(void *context);
typedef struct OrreNativeThread OrreNativeThread;
/* Apple ARM64用の開始・終了待ちの基盤。ゲーム用OSThreadの優先度・待機制御ではない。
 * 入力の所有者がstart/joinを直列化し、contextと呼出先をjoin成功まで保持する。
 * ゲーム処理の同時実行は許可しない。後段のOSスケジューラーで実行権を制御する。 */
int orre_native_thread_start(OrreGuestWindow *window,OrreThreadEntry entry,void *context,
                             OrreNativeThread **thread,char *error,size_t capacity);
int orre_native_thread_join(OrreNativeThread **thread,void **result,char *error,size_t capacity);
int orre_native_thread_stack(const OrreNativeThread *thread,uint32_t *address,size_t *size);
#endif
