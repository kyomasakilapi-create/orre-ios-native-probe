#ifndef ORRE_COLOSSEUM_BOOT_ABI_H
#define ORRE_COLOSSEUM_BOOT_ABI_H
#ifdef __cplusplus
extern "C" {
#endif
#include "runtime_core.h"

/* 固定版GC6E01が使うアリーナとREL専用領域を、原作呼出し前に検査する。 */
int orre_gc6e01_arena_ready(const OrreRuntime *runtime);
int orre_gc6e01_prepare_runtime(OrreRuntime *runtime, OrreGuestWindow *window, const OrreDiscBoot *boot,
                                OrreClockNanoseconds clock, void *context);
void orre_gc6e01_set_boot_trace(void (*sink)(const char *));
void orre_gc6e01_boot_trace(const char *message);
void orre_gc6e01_init_unmounted_card(void);
uint32_t orre_gc6e01_gsmem_extra(void);
uint32_t orre_gc6e01_ARInit(void *allocation_stack, uint32_t stack_count);
void *orre_gc6e01_clear_startup_block(void *destination, int32_t value, uint32_t length);
#ifdef __cplusplus
}
#endif
#endif
