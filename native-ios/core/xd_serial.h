#ifndef ORRE_XD_SERIAL_H
#define ORRE_XD_SERIAL_H
#include "runtime_core.h"

enum {
    ORRE_SI_OVERRUN = 1,
    ORRE_SI_UNDERRUN = 2,
    ORRE_SI_COLLISION = 4,
    ORRE_SI_NO_RESPONSE = 8,
};

typedef struct {
    void *context;
    /* 0ならこのポートのアクセサリーなし。 */
    uint32_t (*probe)(void *context, unsigned channel);
    /* 成功時は指定した長さだけ返信に書き込み、0を返す。 */
    uint32_t (*transfer)(void *context, unsigned channel, const uint8_t *request, size_t request_size,
                         uint8_t *reply, size_t reply_size);
    void (*dispose)(void *context);
} OrreSerialBackend;

int orre_serial_bind(OrreRuntime *runtime, const OrreSerialBackend *backend);
int32_t SITransfer(int32_t channel, const void *request, uint32_t request_size, void *reply, uint32_t reply_size,
                   void *callback, int64_t delay);
void SISetSamplingRate(uint32_t milliseconds);
#endif
