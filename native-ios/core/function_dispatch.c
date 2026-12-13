#include "function_dispatch.h"
/* 不明なアドレスをデータ領域の実行や仮関数へ逃がさない。起動側で設定してから使う。 */
extern void abort(void) __attribute__((noreturn));
static OrreDispatchState *current;
static int claimed;

static int active(const OrreDispatchState *state) {
    return state && state->window && state->window->reservation && state->window->mem1 &&
        state->generation == state->window->generation &&
        orre_guest_base == (uint64_t)(uintptr_t)state->window->reservation;
}
static int logical(const OrreDispatchState *state, uintptr_t pointer, uint32_t *address) {
    if (!active(state)) return 0;
    if (pointer > UINT32_MAX && ((uint64_t)pointer >> 32) != (orre_guest_base >> 32)) return 0;
    *address = (uint32_t)pointer; return 1;
}
static const OrreFunctionEntry *entry(const OrreDispatchState *state, uint32_t address) {
    size_t low = 0, high = state->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (state->functions[mid].address < address) low = mid + 1; else high = mid;
    }
    if (low < state->count && state->functions[low].address == address) return state->functions + low;
    if (address < ORRE_MEM1_BASE + ORRE_MEM1_SIZE || !state->linked_entry) return NULL;
    const OrreFunctionEntry *linked = state->linked_entry(state->linked_context, address);
    return linked && linked->address == address ? linked : NULL;
}
int orre_dispatch_bind(OrreDispatchState *state, OrreGuestWindow *window,
                       const OrreFunctionEntry *functions, size_t count, const OrreExtraState *extra) {
    if (!state || !window || !window->reservation || !window->mem1 || !window->generation ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation || count > 0x40000 || (count && !functions)) return 0;
    if (extra && (extra->window != window || extra->generation != window->generation || extra->phase < 1)) return 0;
    for (size_t i = 0; i < count; ++i) {
        const OrreFunctionEntry *f = functions + i;
        if (!f->native || !f->name || f->address < 0x80003100 || f->address >= 0x81800000 || (f->address & 3) ||
            (i && functions[i - 1].address >= f->address)) return 0;
        if (f->floating_parameters) {
            size_t n = 0;
            for (; n < 64 && f->floating_parameters[n]; ++n)
                if (f->floating_parameters[n] != 'i' && f->floating_parameters[n] != 'f' && f->floating_parameters[n] != 'd') return 0;
            if (n == 64) return 0;
        }
    }
    state->window = window; state->generation = window->generation;
    state->functions = functions; state->count = count; state->extra = extra;
    state->failed_lookup = NULL;
    state->linked_entry = NULL;
    state->linked_context = NULL;
    return 1;
}
OrreNativeFunction orre_dispatch_lookup(const OrreDispatchState *state, uintptr_t pointer) {
    uint32_t address;
    if (!logical(state, pointer, &address)) return NULL;
    const OrreFunctionEntry *f = entry(state, address);
    return f ? f->native : (state->extra ? orre_extra_lookup(state->extra, address) : NULL);
}
OrreNativeFunction orre_dispatch_lookup_callback(const OrreDispatchState *state, uint32_t address) {
    const OrreFunctionEntry *f = active(state) ? entry(state, address) : NULL;
    return f && f->floating_parameters && !f->floating_parameters[0] ? f->native : NULL;
}
int orre_dispatch_set_current(OrreDispatchState *state) {
    if (claimed || (state && !active(state))) return 0;
    current = state; return 1;
}
const OrreDispatchState *orre_dispatch_current(void) {
    return active(current) ? current : NULL;
}
int orre_dispatch_claim_current(OrreDispatchState *state) {
    if (current || !active(state)) return 0;
    current = state;
    claimed = 1;
    return 1;
}
int orre_dispatch_release_current(const OrreDispatchState *state) {
    if (!claimed || current != state) return 0;
    current = NULL;
    claimed = 0;
    return 1;
}
int orre_dispatch_bind_linked_entries(OrreDispatchState *state, OrreLinkedEntryLookup lookup, const void *context) {
    if (!active(state) || state->linked_entry || !lookup || !context) return 0;
    state->linked_entry = lookup;
    state->linked_context = context;
    return 1;
}
int orre_dispatch_unbind_linked_entries(OrreDispatchState *state, const void *context) {
    if (!active(state) || !context || state->linked_context != context) return 0;
    state->linked_entry = NULL;
    state->linked_context = NULL;
    return 1;
}
void *colo_fn(void *pointer) {
    OrreNativeFunction f = orre_dispatch_lookup(current, (uintptr_t)pointer);
    if (!f) {
        if (active(current) && current->failed_lookup) {
            uint32_t address = 0;
            logical(current, (uintptr_t)pointer, &address);
            current->failed_lookup(address, __builtin_extract_return_addr(__builtin_return_address(0)));
        }
        abort();
    }
    return (void *)f;
}
void *colo_fn_host(uint32_t address) { return colo_fn((void *)(uintptr_t)address); }
const char *colo_fn_name(uint32_t address) {
    const OrreFunctionEntry *f = active(current) ? entry(current, address) : NULL;
    return f ? f->name : "?";
}
const char *colo_fn_sig(uint32_t address) {
    const OrreFunctionEntry *f = active(current) ? entry(current, address) : NULL;
    return f ? f->floating_parameters : NULL;
}
const char *orre_dispatch_word_signature(uint32_t address) {
    if (!active(current)) return NULL;
    const OrreFunctionEntry *f = entry(current, address);
    return f ? f->word_signature : orre_extra_word_signature(current->extra, address);
}
