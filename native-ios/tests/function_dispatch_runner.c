#include "function_dispatch.h"
#include <stdio.h>
#include <string.h>
uint64_t orre_guest_base;
static uint32_t twice(uint32_t n) { return n * 2; }
static float plus_half(float n) { return n + 0.5f; }
static void notification(void) {}
int main(void) {
    const uintptr_t base = UINT64_C(0x10000000000);
    OrreGuestWindow window = {0}; window.reservation = (void *)base; window.mem1 = (void *)(base + 0x80000000);
    window.extra = (void *)(base + 0x10000000); window.generation = 1; orre_guest_base = base;
    OrreFunctionEntry entries[] = {{0x80003100, (OrreNativeFunction)twice, "twice", NULL, "ii"},
                                   {0x80003110, (OrreNativeFunction)plus_half, "half", "f", NULL},
                                   {0x80003120, notification, "notification", "", "v"}};
    OrreDispatchState state = {0}; int count = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"関数表の検証失敗：行%d\n",__LINE__); return 1; } ++count; } while(0)
    CHECK(!orre_dispatch_bind(NULL, &window, entries, 2, NULL));
    CHECK(orre_dispatch_bind(&state, &window, entries, 2, NULL));
    CHECK(orre_dispatch_set_current(&state));
    CHECK(((uint32_t (*)(uint32_t))colo_fn((void *)(base + 0x80003100)))(9) == 18);
    CHECK(((float (*)(float))colo_fn_host(0x80003110))(1.25f) == 1.75f);
    CHECK(!strcmp(colo_fn_name(0x80003110), "half"));
    CHECK(!strcmp(colo_fn_sig(0x80003110), "f"));
    CHECK(colo_fn_sig(0x80003100) == NULL);
    CHECK(!strcmp(orre_dispatch_word_signature(0x80003100), "ii"));
    CHECK(orre_dispatch_word_signature(0x80003110) == NULL);
    CHECK(orre_dispatch_lookup(&state, 0x80003108) == NULL);
    CHECK(orre_dispatch_lookup(&state, 0) == NULL);
    CHECK(orre_dispatch_lookup(&state, base + (UINT64_C(1) << 32) + 0x80003100) == NULL);
    entries[1].address = entries[0].address;
    CHECK(!orre_dispatch_bind(&state, &window, entries, 2, NULL)); entries[1].address = 0x80003110;
    entries[1].floating_parameters = "x";
    CHECK(!orre_dispatch_bind(&state, &window, entries, 2, NULL)); entries[1].floating_parameters = "f";
    entries[1].native = NULL;
    CHECK(!orre_dispatch_bind(&state, &window, entries, 2, NULL)); entries[1].native = (OrreNativeFunction)plus_half;
    entries[1].address = 0x80003111;
    CHECK(!orre_dispatch_bind(&state, &window, entries, 2, NULL)); entries[1].address = 0x80003110;
    OrreExtraFunction extra_fn = {0x12000000, (OrreNativeFunction)twice, "ii"};
    OrreExtraImage image = {0}; image.functions = &extra_fn; image.function_count = 1;
    OrreExtraState extra = {&image, &window, 1, window.generation};
    CHECK(orre_dispatch_bind(&state, &window, entries, 3, &extra));
    CHECK(orre_dispatch_lookup(&state, base + 0x12000000) == (OrreNativeFunction)twice);
    CHECK(orre_dispatch_lookup(&state, base + 0x12000004) == NULL);
    CHECK(!strcmp(orre_dispatch_word_signature(0x12000000), "ii"));
    CHECK(orre_dispatch_word_signature(0x12000004) == NULL);
    CHECK(orre_dispatch_lookup_callback(&state, 0x80003120) == notification);
    CHECK(orre_dispatch_lookup_callback(&state, 0x80003100) == NULL);
    CHECK(orre_dispatch_lookup_callback(&state, 0x80003110) == NULL);
    CHECK(orre_dispatch_lookup_callback(&state, 0x12000000) == NULL);
    ++window.generation;
    CHECK(orre_dispatch_lookup_callback(&state, 0x80003120) == NULL);
    CHECK(orre_dispatch_lookup(&state, base + 0x80003100) == NULL);
    CHECK(!orre_dispatch_set_current(&state));
    CHECK(!orre_dispatch_bind(&state, &window, entries, 2, &extra));
    CHECK(orre_dispatch_set_current(NULL));
    CHECK(!strcmp(colo_fn_name(0x80003100), "?"));
    CHECK(orre_dispatch_bind(&state, &window, entries, 3, NULL));
    CHECK(orre_dispatch_claim_current(&state));
    CHECK(!orre_dispatch_set_current(NULL));
    OrreDispatchState other = state;
    CHECK(!orre_dispatch_release_current(&other));
    CHECK(!orre_dispatch_claim_current(&other));
    CHECK(orre_dispatch_lookup_callback(&state, 0x80003120) == notification);
    CHECK(orre_dispatch_release_current(&state));
    CHECK(!strcmp(colo_fn_name(0x80003120), "?"));
    printf("静的関数表・型付き呼出し・世代と範囲の検査：%d項目成功。\n",count);
    return 0;
#undef CHECK
}
