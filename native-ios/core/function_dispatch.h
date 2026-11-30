#ifndef ORRE_FUNCTION_DISPATCH_H
#define ORRE_FUNCTION_DISPATCH_H
#include "extra_image.h"

typedef struct {
    uint32_t address;
    OrreNativeFunction native;
    const char *name;
    const char *floating_parameters; /* NULLまたはi/f/d列。実際の呼出型は変換済み呼出側が保持する。 */
} OrreFunctionEntry;

typedef struct {
    OrreGuestWindow *window;
    uint64_t generation;
    const OrreFunctionEntry *functions;
    size_t count;
    const OrreExtraState *extra;
} OrreDispatchState;

int orre_dispatch_bind(OrreDispatchState *state, OrreGuestWindow *window,
                       const OrreFunctionEntry *functions, size_t count, const OrreExtraState *extra);
OrreNativeFunction orre_dispatch_lookup(const OrreDispatchState *state, uintptr_t pointer);
int orre_dispatch_set_current(OrreDispatchState *state);
void *colo_fn(void *pointer);
void *colo_fn_host(uint32_t address);
const char *colo_fn_name(uint32_t address);
const char *colo_fn_sig(uint32_t address);
#endif
