#include "guest_stack.h"
#include "extra_image.h"
#include <stdio.h>
#include <string.h>
#if defined(__APPLE__) && defined(__aarch64__)
extern const OrreExtraImage orre_compiled_extra;
extern uint32_t orre_variadic_probe_case(uint32_t), orre_variadic_probe_stack_address(void);
typedef struct {
    OrreGuestWindow *window;
    uintptr_t marker;
    uint32_t guest, cases[7];
    int reentry_rejected, close_rejected;
} Result;
static void *body(void *context) {
    Result *r = context;
    volatile unsigned char marker = 1;
    r->marker = (uintptr_t)&marker;
    r->guest = orre_variadic_probe_stack_address();
    for (uint32_t i = 0; i < 7; ++i) {
        fprintf(stderr, "可変引数・スタックケース%uを検証\n", i);
        r->cases[i] = orre_variadic_probe_case(i);
    }
    char error[256]; void *ignored = NULL;
    r->reentry_rejected = !orre_guest_stack_call(r->window, body, r, &ignored, error, sizeof(error));
    orre_guest_window_close(r->window);
    r->close_rejected = r->window->stack != NULL;
    return context;
}
#endif
int main(void) {
    OrreGuestWindow window = {0}; char error[512] = {0}; void *returned = NULL;
    int count = 0, success = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "スタック/可変引数の検証失敗（行%d）：%s\n", __LINE__, error); goto done; } ++count; } while (0)
    CHECK(!orre_guest_stack_call(NULL, NULL, NULL, &returned, error, sizeof(error)));
    CHECK(orre_guest_window_open(&window));
    CHECK(window.stack != NULL && !window.stack_in_use);
#if defined(__APPLE__) && defined(__aarch64__)
    OrreExtraState state = {0};
    CHECK(orre_extra_load(&window, &orre_compiled_extra, &state, error, sizeof(error)));
    Result result = {0}; result.window = &window;
    CHECK(orre_guest_stack_call(&window, body, &result, &returned, error, sizeof(error)));
    CHECK(returned == &result && !window.stack_in_use);
    uintptr_t low = (uintptr_t)window.stack, high = low + ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
    CHECK(result.marker >= low && result.marker < high);
    CHECK(result.guest >= ORRE_STACK_BASE + ORRE_STACK_GUARD && result.guest < ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD);
    for (int i = 0; i < 7; ++i) {
        if (!result.cases[i]) { snprintf(error, sizeof(error), "変換済み可変引数ケース%dが一致しません", i); CHECK(0); }
        CHECK(result.cases[i] == 1);
    }
    CHECK(result.reentry_rejected && result.close_rejected);
    CHECK(orre_guest_stack_call(&window, body, &result, &returned, error, sizeof(error)));
    CHECK(returned == &result && !window.stack_in_use);
    printf("Apple ARM64の実スタック切替・変換済み可変引数：%d項目成功。\n", count);
#else
    CHECK(!orre_guest_stack_call(&window, NULL, NULL, &returned, error, sizeof(error)));
    printf("スタック状態の拒否試験：%d項目成功。Apple ARM64の実行はこの環境では未検証。\n", count);
#endif
    success = 1;
done:
    orre_guest_window_close(&window);
    return success ? 0 : 1;
#undef CHECK
}
