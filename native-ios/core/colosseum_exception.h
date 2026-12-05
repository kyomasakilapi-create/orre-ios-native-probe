#ifndef ORRE_COLOSSEUM_EXCEPTION_H
#define ORRE_COLOSSEUM_EXCEPTION_H
#include "runtime_core.h"

/* GC6E01で確認した、戻り値を使用しない登録呼出し。 */
void __OSSetExceptionHandler(uint32_t exception, const void *handler);
/* DOL関数表を外す前に、この起動で登録したDecrementerハンドラーを解除する。 */
void orre_gc6e01_clear_exception_handler(OrreRuntime *runtime);
#endif
