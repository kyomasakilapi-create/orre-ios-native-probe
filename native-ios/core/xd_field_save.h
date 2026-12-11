#ifndef ORRE_XD_FIELD_SAVE_H
#define ORRE_XD_FIELD_SAVE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { ORRE_XD_FIELD_SAVE_BYTES = 0x27fd0, ORRE_XD_FIELD_SAVE_SLOTS = 3 };
enum { ORRE_FIELD_INVALID = 2, ORRE_FIELD_RESTORED };
typedef struct {
    void *context;
    uint32_t (*ready)(void *context);
    void (*captured)(void *context, const void *data, uint32_t floor, uint32_t seed);
    uint32_t (*load)(void *context, void *data);
    uint32_t (*seed)(void *context);
    void (*status)(void *context, uint32_t status);
} OrreXdFieldSave;

uint32_t orre_xd_field_ready(void);
void orre_xd_field_captured(const void *data, uint32_t floor, uint32_t seed);
uint32_t orre_xd_field_load(void *data);
uint32_t orre_xd_field_seed(void);
void orre_xd_field_status(uint32_t status);

#ifdef __cplusplus
}
#endif
#endif
