#ifndef ORRE_XD_AI_H
#define ORRE_XD_AI_H
#include "runtime_core.h"

enum { ORRE_AI_RATE = 32000, ORRE_AI_BLOCK = 160 };
typedef struct {
    void *context;
    void (*submit)(void *context, const int16_t *samples, size_t frames);
    void (*stop)(void *context);
    void (*dispose)(void *context);
} OrreAudioOutput;

int orre_ai_bind(OrreRuntime *runtime, const OrreAudioOutput *output);
OrreAudioOutput orre_ai_apple_output(void);
#endif
