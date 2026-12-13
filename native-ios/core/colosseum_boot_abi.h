#ifndef ORRE_COLOSSEUM_BOOT_ABI_H
#define ORRE_COLOSSEUM_BOOT_ABI_H
#include "runtime_core.h"

/* 固定版GC6E01が使うアリーナとREL専用領域を、原作呼出し前に検査する。 */
int orre_gc6e01_arena_ready(const OrreRuntime *runtime);
uint32_t orre_gc6e01_gsmem_extra(void);
uint32_t orre_gc6e01_ARInit(void *allocation_stack, uint32_t stack_count);
void *orre_gc6e01_clear_startup_block(void *destination, int32_t value, uint32_t length);
#endif
