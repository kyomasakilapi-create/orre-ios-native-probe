#ifndef ORRE_XD_CARD_MEMORY_H
#define ORRE_XD_CARD_MEMORY_H
#include "xd_online_memory.h"

uint32_t orre_rules_card_call(uint32_t address, uint32_t channel, uint32_t result, uint32_t reserved_a, uint32_t reserved_b);
void orre_rules_card_defer(void (*function)(void *), void *argument);
void orre_rules_card_observe_read(void);
void orre_rules_card_observe_write(void);
char *orre_rules_card_getenv(const char *name);

#define colo_call orre_rules_card_call
#define colo_defer orre_rules_card_defer
#define getenv orre_rules_card_getenv
#endif
