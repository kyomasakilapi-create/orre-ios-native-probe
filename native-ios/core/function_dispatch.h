#ifndef ORRE_FUNCTION_DISPATCH_H
#define ORRE_FUNCTION_DISPATCH_H
#include "extra_image.h"

typedef struct {
    uint32_t address;
    OrreNativeFunction native;
    const char *name;
    const char *floating_parameters; /* NULL、i/f/d列、または確認済みvoid(void)を示す空文字列。 */
    /* ワードABI。vは戻り値のみ、pはゲストポインター、iは32ビット整数。
     * bは真偽値、c/Cはゼロ/符号拡張する8ビット整数、s/Sは16ビット整数。 */
    const char *word_signature;
} OrreFunctionEntry;

typedef const OrreFunctionEntry *(*OrreLinkedEntryLookup)(const void *context, uint32_t address);

typedef struct {
    OrreGuestWindow *window;
    uint64_t generation;
    const OrreFunctionEntry *functions;
    size_t count;
    const OrreExtraState *extra;
    void (*failed_lookup)(uint32_t address, const void *caller);
    OrreLinkedEntryLookup linked_entry;
    const void *linked_context;
} OrreDispatchState;

int orre_dispatch_bind(OrreDispatchState *state, OrreGuestWindow *window,
                       const OrreFunctionEntry *functions, size_t count, const OrreExtraState *extra);
OrreNativeFunction orre_dispatch_lookup(const OrreDispatchState *state, uintptr_t pointer);
OrreNativeFunction orre_dispatch_lookup_callback(const OrreDispatchState *state, uint32_t address);
int orre_dispatch_set_current(OrreDispatchState *state);
const OrreDispatchState *orre_dispatch_current(void);
/* FIFOと間接呼出しが同じ表を使い、所有者だけが解除できるようにする。 */
int orre_dispatch_claim_current(OrreDispatchState *state);
int orre_dispatch_release_current(const OrreDispatchState *state);
/* ゲームの実行権を持つスレッドで設定・解除・検索する。 */
int orre_dispatch_bind_linked_entries(OrreDispatchState *state, OrreLinkedEntryLookup lookup, const void *context);
int orre_dispatch_unbind_linked_entries(OrreDispatchState *state, const void *context);
void *colo_fn(void *pointer);
void *colo_fn_host(uint32_t address);
const char *colo_fn_name(uint32_t address);
const char *colo_fn_sig(uint32_t address);
const char *orre_dispatch_word_signature(uint32_t address);
#endif
