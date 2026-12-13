#ifndef ORRE_XD_FIELD_SAVE_H
#define ORRE_XD_FIELD_SAVE_H
#include <stdint.h>
#include "xd_resume_stages.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { ORRE_XD_FIELD_SAVE_BYTES = 0x27fd0, ORRE_XD_FIELD_SAVE_SLOTS = 3 };
enum { ORRE_FIELD_INVALID = 2, ORRE_FIELD_RESTORED };
enum { ORRE_FIELD_TITLE = 1, ORRE_FIELD_CARD, ORRE_FIELD_MENU, ORRE_FIELD_HANDOFF, ORRE_FIELD_ENTRY };
typedef struct {
    uint64_t advanced_ns, pressed_ns;
    uint32_t stage, attempts;
    int awaiting_accept, manual;
} OrreXdResumeAuto;
enum { ORRE_FIELD_MAP = 1, ORRE_FIELD_POSITION = 2, ORRE_FIELD_YAW = 4, ORRE_FIELD_PARTY = 8,
       ORRE_FIELD_ITEMS = 16, ORRE_FIELD_FLAGS = 32, ORRE_FIELD_RNG = 64, ORRE_FIELD_MONEY = 128 };
typedef struct {
    uint32_t floor, seed, party, items, flags;
    float x, y, z, yaw;
    uint32_t money;
} OrreXdFieldState;
typedef struct {
    void *context;
    uint32_t (*ready)(void *context);
    void (*captured)(void *context, const void *data, const OrreXdFieldState *state);
    uint32_t (*load)(void *context, void *data);
    const OrreXdFieldState *(*expected)(void *context);
    void (*status)(void *context, uint32_t status);
    void (*verified)(void *context, const OrreXdFieldState *actual);
    void (*progress)(void *context, uint32_t phase);
    uint32_t (*automatic)(void *context, uint32_t event, uint32_t stage);
} OrreXdFieldSave;

uint32_t orre_xd_field_ready(void);
void orre_xd_field_observe(const void *snapshot, const void *live, uint32_t floor, uint32_t seed,
                           uint32_t party, float x, float y, float z, float yaw);
uint32_t orre_xd_field_load(void *data);
uint32_t orre_xd_resume_auto_event(OrreXdResumeAuto *state, uint32_t event, uint32_t stage, uint64_t now_ns);
int orre_xd_resume_auto_expire(OrreXdResumeAuto *state, uint64_t now_ns);
uint32_t orre_xd_field_money(const void *data);
uint32_t orre_xd_field_seed(void);
float orre_xd_field_pose(uint32_t axis);
void orre_xd_field_status(uint32_t status);
uint32_t orre_xd_field_differences(const OrreXdFieldState *saved, const OrreXdFieldState *actual);

#ifdef __cplusplus
}
#endif
#endif
