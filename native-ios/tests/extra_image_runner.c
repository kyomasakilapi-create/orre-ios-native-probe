#include "extra_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern const OrreExtraImage orre_compiled_extra;
extern uint32_t orre_extra_probe_read(void), orre_extra_probe_char(void), orre_extra_probe_pointer(void);
extern uint32_t orre_extra_probe_callback(uint32_t);
static OrreExtraState state;
void *orre_extra_probe_fn(void *guest) {
    OrreNativeFunction fn = orre_extra_lookup(&state, (uint32_t)(uintptr_t)guest);
    if (!fn) abort();
    return (void *)fn;
}
int orre_extra_runtime_self_test(char *message, size_t capacity) {
    OrreGuestWindow window = {0};
    char error[512];
    int count = 0, success = 0;
    memset(&state, 0, sizeof(state));
#define CHECK(x) do { if (!(x)) { snprintf(message, capacity, "追加配置の実行試験に失敗しました（行%d）：%s", __LINE__, error); goto done; } ++count; } while (0)
    error[0] = 0;
    CHECK(!orre_extra_initialize(&state, error, sizeof(error)));
    CHECK(orre_guest_window_open(&window));
    CHECK(orre_guest_data(&window, ORRE_EXTRA_BASE - 1, 1) == NULL);
    CHECK(orre_guest_data(&window, ORRE_EXTRA_BASE + ORRE_EXTRA_SIZE - 1, 2) == NULL);
    CHECK(orre_extra_load(&window, &orre_compiled_extra, &state, error, sizeof(error)));
    CHECK(orre_extra_probe_read() == UINT32_C(0x01020304));
    CHECK(orre_extra_probe_char() == 'O');
    uint32_t pointer = orre_extra_probe_pointer();
    CHECK(pointer >= ORRE_EXTRA_BASE && pointer < ORRE_EXTRA_BASE + ORRE_EXTRA_SIZE);
    CHECK(!memcmp(orre_guest_data(&window, pointer, 5), "Orre", 5));
    CHECK(orre_extra_probe_callback(9) == 18);
    CHECK(orre_extra_lookup(&state, 0) == NULL);
    CHECK(orre_extra_initialize(&state, error, sizeof(error)));
    CHECK(orre_extra_probe_read() == UINT32_C(0x03060921));
    CHECK(!orre_extra_initialize(&state, error, sizeof(error)));
    CHECK(orre_extra_probe_read() == UINT32_C(0x03060921));
    CHECK(!orre_extra_load(&window, &orre_compiled_extra, &state, error, sizeof(error)));
    orre_guest_window_close(&window);
    CHECK(orre_extra_lookup(&state, UINT32_C(0x12000000)) == NULL);
    CHECK(orre_guest_window_open(&window));
    CHECK(state.generation != window.generation);
    CHECK(orre_extra_lookup(&state, UINT32_C(0x12000000)) == NULL); /* 同じ仮想アドレスを再利用しても無効。 */
    OrreExtraState invalid = {0};
    OrreExtraImage bad = orre_compiled_extra; bad.size = ORRE_EXTRA_SIZE + 1;
    CHECK(!orre_extra_load(&window, &bad, &invalid, error, sizeof(error)));
    OrreExtraFunction duplicate[] = {{0x12000000, orre_compiled_extra.functions[0].native, NULL}, {0x12000000, orre_compiled_extra.functions[0].native, NULL}};
    bad = orre_compiled_extra; bad.functions = duplicate; bad.function_count = 2;
    CHECK(!orre_extra_load(&window, &bad, &invalid, error, sizeof(error)));
    orre_guest_window_close(&window);
    snprintf(message, capacity, "追加データ・ポインター再配置・関数表・初期化の実行：%d項目成功。", count);
    success = 1;
done:
    orre_guest_window_close(&window);
    memset(&state, 0, sizeof(state));
    return success;
#undef CHECK
}
#ifdef ORRE_EXTRA_TEST_STANDALONE
int main(void) {
    char message[1024];
    int success = orre_extra_runtime_self_test(message, sizeof(message));
    puts(message);
    return success ? 0 : 1;
}
#endif
