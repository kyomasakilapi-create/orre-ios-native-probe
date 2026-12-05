#include "guest_stack.h"
#include "extra_image.h"
#include <stdio.h>
#include <string.h>
#if (defined(__APPLE__) && defined(__aarch64__)) || defined(ORRE_TEST_WIN64_VARIADIC)
extern const OrreExtraImage orre_variadic_extra;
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
    for (uint32_t i = 0; i < 7; ++i) r->cases[i] = orre_variadic_probe_case(i);
    char error[256]; void *ignored = NULL;
    r->reentry_rejected = !orre_guest_stack_call(r->window, body, r, &ignored, error, sizeof(error));
    orre_guest_window_close(r->window);
    r->close_rejected = r->window->stack != NULL;
    return context;
}
#endif
int orre_guest_stack_self_test(char *message, size_t capacity) {
    OrreGuestWindow window = {0}; char error[512] = {0}; void *returned = NULL;
    int count = 0, success = 0;
#define CHECK(x) do { if (!(x)) { snprintf(message, capacity, "スタック/可変引数の検証失敗（行%d）：%s", __LINE__, error); goto done; } ++count; } while (0)
    CHECK(!orre_guest_stack_call(NULL, NULL, NULL, &returned, error, sizeof(error)));
    CHECK(orre_guest_window_open(&window));
    CHECK(window.stack != NULL && !window.stack_in_use);
    CHECK(!orre_guest_data(&window, ORRE_LOW_BASE, 1));
    CHECK(!orre_guest_low_alloc(&window, UINT32_MAX));
    CHECK(orre_guest_low_alloc(&window, 1) == ORRE_LOW_BASE);
    unsigned char *low_page = orre_guest_data(&window, ORRE_LOW_BASE, ORRE_LOW_PAGE);
    CHECK(low_page && low_page[0] == 0 && low_page[ORRE_LOW_PAGE - 1] == 0);
    low_page[ORRE_LOW_PAGE - 1] = 0x5a;
    CHECK(!orre_guest_data(&window, ORRE_LOW_BASE + ORRE_LOW_PAGE - 1, 2));
    const uint32_t second_page = ORRE_LOW_BASE + 2 * ORRE_LOW_PAGE;
    CHECK(orre_guest_low_alloc(&window, ORRE_LOW_PAGE + 1) == second_page);
    CHECK(orre_guest_data(&window, second_page, 2 * ORRE_LOW_PAGE) && low_page[ORRE_LOW_PAGE - 1] == 0x5a);
    CHECK(!orre_guest_data(&window, second_page + 2 * ORRE_LOW_PAGE, 1));
#if (defined(__APPLE__) && defined(__aarch64__)) || defined(ORRE_TEST_WIN64_VARIADIC)
    OrreExtraState state = {0};
    CHECK(orre_extra_load(&window, &orre_variadic_extra, &state, error, sizeof(error)));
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
    snprintf(message, capacity, "ゲストページ・実スタック切替・可変引数：%d項目成功。", count);
#else
    CHECK(!orre_guest_stack_call(&window, NULL, NULL, &returned, error, sizeof(error)));
    snprintf(message, capacity, "ゲストページとスタック状態：%d項目成功。Apple ARM64の実行はこの環境では未検証。", count);
#endif
    success = 1;
done:
    orre_guest_window_close(&window);
    return success;
#undef CHECK
}
#ifdef ORRE_STACK_TEST_STANDALONE
int main(void) {
    char message[1024];
    int success = orre_guest_stack_self_test(message, sizeof(message));
    puts(message);
    return success ? 0 : 1;
}
#endif
