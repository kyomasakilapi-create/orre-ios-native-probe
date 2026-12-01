#ifndef ORRE_EXTRA_IMAGE_H
#define ORRE_EXTRA_IMAGE_H
#include "guest_window.h"
#include <stddef.h>
#include <stdint.h>
typedef void (*OrreNativeFunction)(void);
typedef struct { uint32_t guest; OrreNativeFunction native; const char *word_signature; } OrreExtraFunction;
typedef struct {
    uint32_t base;
    const unsigned char *data;
    size_t size;
    const OrreExtraFunction *functions;
    size_t function_count;
    const OrreNativeFunction *constructors;
    size_t constructor_count;
} OrreExtraImage;
typedef struct {
    const OrreExtraImage *image;
    OrreGuestWindow *window;
    int phase; /* 0: 未配置、1: 配置済み、2: 初期化済み */
    uint64_t generation;
} OrreExtraState;

int orre_extra_load(OrreGuestWindow *window, const OrreExtraImage *image, OrreExtraState *state, char *error, size_t capacity);
/* DOL・OS・スタック等が整った後、明示的に1回だけ呼ぶ。loadでは初期化関数を実行しない。 */
int orre_extra_initialize(OrreExtraState *state, char *error, size_t capacity);
OrreNativeFunction orre_extra_lookup(const OrreExtraState *state, uint32_t guest);
const char *orre_extra_word_signature(const OrreExtraState *state, uint32_t guest);
int orre_extra_runtime_self_test(char *message, size_t capacity);
#endif
