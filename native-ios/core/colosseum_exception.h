#ifndef ORRE_COLOSSEUM_EXCEPTION_H
#define ORRE_COLOSSEUM_EXCEPTION_H
#include "runtime_core.h"

/* GC6E01で確認した、戻り値を使用しない登録呼出し。 */
void __OSSetExceptionHandler(uint32_t exception, const void *handler);
/* Decrementerを処理するゲスト実行スレッド上で、保存済みのゲストコンテキストを渡す。 */
int orre_gc6e01_dispatch_decrementer(OrreRuntime *runtime, const void *context);
#endif
