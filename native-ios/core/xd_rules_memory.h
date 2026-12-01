#ifndef ORRE_XD_RULES_MEMORY_H
#define ORRE_XD_RULES_MEMORY_H
#include "colo.h"

void orre_rules_write32(uint32_t address, uint32_t value);

/* 固定版の戦闘行を、実行時に確保したゲストページへ書く。 */
#define wr32(address, value) orre_rules_write32(address, value)
#endif
