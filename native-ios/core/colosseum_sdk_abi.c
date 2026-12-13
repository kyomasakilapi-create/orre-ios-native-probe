#include "runtime_core.h"

/* 固定版の3単位では返値を受け取らない宣言が使われている。割り込み処理本体は共有する。 */
void orre_gc6e01_OSRestoreInterrupts_void(int32_t interrupts) {
    (void)OSRestoreInterrupts(interrupts);
}
