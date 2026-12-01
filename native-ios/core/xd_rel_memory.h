#ifndef ORRE_XD_REL_MEMORY_H
#define ORRE_XD_REL_MEMORY_H
#include "xd_online_memory.h"

uint32_t orre_rules_rel_instruction(uint32_t address);
uint32_t orre_rules_rel_branch(uint32_t address, const uint32_t *arguments);

// 固定版のrdf32は固定仮想ベースを使うため、リロケーション済みのゲスト領域から読む。
static inline float orre_rel_read_float(uint32_t address) {
    uint32_t bits = orre_rules_read32(address);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}
#define rdf32(address) orre_rel_read_float(address)
#endif
