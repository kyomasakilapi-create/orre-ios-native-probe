#ifndef ORRE_OS_CONTEXT_H
#define ORRE_OS_CONTEXT_H
#include "runtime_core.h"
#define ORRE_CONTEXT_SIZE 0x2c8u
/* 互換レイアウトと現在の文脈情報。PowerPCの機械レジスターを再現する実装ではない。 */
void orre_context_switch(OrreRuntime *runtime,uint32_t address);
void *OSGetCurrentContext(void);
void OSSetCurrentContext(void *context);
void OSClearContext(void *context);
#endif
