#ifndef ORRE_XD_AI_APPLE_H
#define ORRE_XD_AI_APPLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void orre_ai_apple_set_output_muted(int muted);

/* iOS publishes session changes from main. The runtime owner consumes them before using its queue. */
uint32_t orre_ai_apple_session_changed(uint32_t rate, int playable, unsigned output, double latency_seconds, double io_seconds);

#ifdef __cplusplus
}
#endif

#endif
