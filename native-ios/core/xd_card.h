#ifndef ORRE_XD_CARD_H
#define ORRE_XD_CARD_H
#include "runtime_core.h"

enum { ORRE_XD_CARD_READ_STEP = 199, ORRE_XD_CARD_WRITE_STEP = 200 };

/* ゲストの実行権を持つスレッドで、他のゲストスレッドの終了後に呼ぶ。 */
int orre_xd_card_shutdown(OrreRuntime *runtime);
#endif
