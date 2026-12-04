#include "runtime_core.h"
#include <stdatomic.h>
#include <stdlib.h>

enum { MI_READ_WRITE = 3, MI_PAGE_SHIFT = 10, MI_CHANNELS = 4 };
#define MI_OS_CHANNEL_BITS UINT32_C(0xf0000000)
#define MI_OS_ADDRESS_BIT UINT32_C(0x08000000)

/* GC6E01の起動経路が渡す値は、ホストポインターではなく32ビットのアドレス語。 */
void OSProtectRange(uint32_t channel, uint32_t address, uint32_t length, uint32_t control) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || control != MI_READ_WRITE ||
        !((channel == 0 && address == 0 && length == UINT32_C(0x80000000)) ||
          (channel == 1 && address == UINT32_C(0x81800000) && length == UINT32_C(0x01800000)))) abort();

    unsigned char *boot = orre_guest_mem1(runtime->window, ORRE_MEM1_BASE, 0xcc);
    if (!boot || orre_read_be32(boot) != UINT32_C(0x47433645) ||
        orre_read_be32(boot + 4) != UINT32_C(0x30310000)) abort();

    /* どちらの範囲も実機24 MiBのキャッシュされた範囲とは重ならない。
     * ネイティブ移植がRELに使う上側の領域も含めてメモリーをたどらず、同期境界だけを保つ。 */
    atomic_thread_fence(memory_order_seq_cst);
    const int32_t saved_interrupts = OSDisableInterrupts();
    OrreGc6e01Mi *mi = &runtime->gc6e01_mi;
    uint32_t global = orre_read_be32(boot + 0xc4);
    const uint32_t local = orre_read_be32(boot + 0xc8);
    if (!mi->initialized) {
        /* __OSInitMemoryProtectionの初期状態。4領域は読み書き可能で、アドレスIRQを許可する。 */
        mi->protection = 0x00ff;
        global = (global | MI_OS_CHANNEL_BITS) & ~MI_OS_ADDRESS_BIT;
        mi->initialized = 1;
    }
    global |= UINT32_C(0x80000000) >> channel;
    orre_write_be32(boot + 0xc4, global);

    /* MIの開始・終了レジスターは、アドレスのビット10〜25を保持する。 */
    mi->first_page[channel] = (uint16_t)(address >> MI_PAGE_SHIFT);
    mi->end_page[channel] = (uint16_t)((address + length) >> MI_PAGE_SHIFT);
    const unsigned protection_shift = 2u * channel;
    const uint16_t protection_mask = (uint16_t)(3u << protection_shift);
    mi->protection = (uint16_t)((mi->protection & ~protection_mask) | (control << protection_shift));
    mi->irq_enable = 0;
    for (unsigned i = 0; i <= MI_CHANNELS; ++i) {
        if (!((global | local) & (UINT32_C(0x80000000) >> i))) mi->irq_enable |= (uint16_t)(1u << i);
    }
    OSRestoreInterrupts(saved_interrupts);
}
