#ifndef ORRE_XD_RULES_MEMORY_H
#define ORRE_XD_RULES_MEMORY_H
#include "colo.h"

void orre_rules_write32(uint32_t address, uint32_t value);
void orre_rules_write16(uint32_t address, uint16_t value);
void orre_rules_write8(uint32_t address, uint8_t value);
uint32_t orre_rules_read32(uint32_t address);
uint16_t orre_rules_read16(uint32_t address);
uint8_t orre_rules_read8(uint32_t address);
void *orre_rules_item_row_buffer(uint32_t address);

/* 固定版の戦闘行を、実行時に確保したゲストページへ書く。 */
#define wr32(address, value) orre_rules_write32(address, value)
#define wr16(address, value) orre_rules_write16(address, value)
#define wr8(address, value) orre_rules_write8(address, value)
#define rd32(address) orre_rules_read32(address)
#define rd16(address) orre_rules_read16(address)
#define rd8(address) orre_rules_read8(address)
/* 接続済みの範囲で G を使うのは、アイテム行の40バイトコピーだけ。 */
#define G(address) orre_rules_item_row_buffer(address)
#endif
