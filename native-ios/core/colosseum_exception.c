#include "colosseum_exception.h"
#include "function_dispatch.h"
#include "os_context.h"
#include <stdlib.h>
#include <string.h>

enum { DECREMENTER_EXCEPTION = 8 };
#define DECREMENTER_SLOT (UINT32_C(0x80003000) + DECREMENTER_EXCEPTION * 4)
#define DECREMENTER_HANDLER UINT32_C(0x800064a0)

static const OrreDispatchState *exception_dispatch(const OrreRuntime *runtime) {
    const OrreDispatchState *dispatch = orre_dispatch_current();
    return runtime && dispatch && dispatch->window == runtime->window &&
        dispatch->generation == runtime->generation ? dispatch : NULL;
}

static OrreNativeFunction resolve_handler(const OrreDispatchState *dispatch, uint32_t address) {
    if (!dispatch || address != DECREMENTER_HANDLER) return NULL;
    const char *signature = orre_dispatch_word_signature(address);
    return signature && !strcmp(signature, "vip") ? orre_dispatch_lookup(dispatch, address) : NULL;
}

void __OSSetExceptionHandler(uint32_t exception, const void *handler) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreDispatchState *dispatch = exception_dispatch(runtime);
    uint32_t address;
    /* 原作の型付き呼出しは例外8だけ。確認していないSDKハンドラーを受け入れない。 */
    if (!dispatch || exception != DECREMENTER_EXCEPTION ||
        !orre_guest_logical(runtime->window, handler, &address) ||
        (address && !resolve_handler(dispatch, address))) abort();
    unsigned char *slot = orre_guest_mem1(runtime->window, DECREMENTER_SLOT, 4);
    if (!slot) abort();
    orre_write_be32(slot, address);
    runtime->gc6e01_decrementer_installed = address != 0;
}

int orre_gc6e01_dispatch_decrementer(OrreRuntime *runtime, const void *context) {
    /* 同じMEM1を再利用しても、新しい実行中に登録されたハンドラーだけを使う。 */
    if (!runtime || runtime != orre_runtime_current() || !runtime->gc6e01_decrementer_installed) return 0;
    const unsigned char *slot = orre_guest_mem1(runtime->window, DECREMENTER_SLOT, 4);
    if (!slot) return 0;
    OrreNativeFunction handler = resolve_handler(exception_dispatch(runtime), orre_read_be32(slot));
    if (!handler) return 0;
    uint32_t address;
    void *saved = orre_guest_checked(runtime->window, context, ORRE_CONTEXT_SIZE, &address);
    if (!saved || (address & 7)) return 0;
    ((void (*)(uint32_t, void *))handler)(DECREMENTER_EXCEPTION, saved);
    return 1;
}
