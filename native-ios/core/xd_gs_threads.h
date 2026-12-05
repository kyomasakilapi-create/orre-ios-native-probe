#ifndef ORRE_XD_GS_THREADS_H
#define ORRE_XD_GS_THREADS_H
#include <stdint.h>

uint32_t orre_game_call_words(uint32_t entry, const uint32_t *words, const char *route,
                             const void *caller, int require_void);
#endif
