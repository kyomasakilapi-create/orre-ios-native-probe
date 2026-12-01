#ifndef ORRE_XD_ONLINE_MEMORY_H
#define ORRE_XD_ONLINE_MEMORY_H
#include "xd_rules_memory.h"

void *orre_rules_online_memory(uint32_t address);
uint32_t orre_rules_low_alloc(uint32_t length);

#undef G
#define G(address) orre_rules_online_memory(address)
#define colo_low_alloc orre_rules_low_alloc

static inline void orre_rules_write_float(uint32_t address, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    orre_rules_write32(address, bits);
}
#define wrf32(address, value) orre_rules_write_float(address, value)
#endif
