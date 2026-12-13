#include "runtime_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void C_MTXFrustum(void *, float, float, float, float, float, float);
void C_MTXOrtho(void *, float, float, float, float, float, float);
void C_MTXPerspective(void *, float, float, float, float);

static uint64_t clock_ns(void *context) { return *(const uint64_t *)context; }

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

static int check_matrix(const unsigned char *bytes, const float expected[16]) {
    for (size_t i = 0; i < 16; ++i) {
        uint32_t bits = orre_read_be32(bytes + 4 * i);
        float value;
        memcpy(&value, &bits, sizeof value);
        if (!isfinite(value) || fabsf(value - expected[i]) > 0.000001f) return 0;
    }
    return bytes[-1] == 0x59 && bytes[64] == 0x59;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "GC6E01投影行列の検査が失敗しました（行%d）\n", __LINE__); return 1; \
} } while (0)

int main(int argc, char **argv) {
    OrreGuestWindow window;
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    uint64_t clock = 1;
    CHECK(orre_guest_window_open(&window));
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    if (argc == 2 && strcmp(argv[1], "--short-output") == 0) {
        void *short_output = orre_guest_main(&window, ORRE_MEM1_BASE + ORRE_MAIN_SIZE - 60, 60);
        CHECK(short_output);
        C_MTXPerspective(short_output, 90.0f, 2.0f, 2.0f, 10.0f);
        return 1;
    }
    CHECK(argc == 1);
    unsigned char *guarded = orre_guest_mem1(&window, 0x80500000, 66);
    CHECK(guarded);
    unsigned char *matrix = guarded + 1;

    float perspective[] = {0.5f, 0, 0, 0, 0, 1, 0, 0, 0, 0, -0.25f, -2.5f, 0, 0, -1, 0};
    memset(guarded, 0x59, 66);
    C_MTXPerspective(matrix, 90.0f, 2.0f, 2.0f, 10.0f);
    CHECK(check_matrix(matrix, perspective));
    C_MTXPerspective(matrix, 90.0f, -2.0f, 2.0f, 10.0f);
    perspective[0] = -0.5f;
    CHECK(check_matrix(matrix, perspective));

    const float ortho[] = {1.f/3, 0, 0, -1.f/3, 0, 0.5f, 0, -0.5f, 0, 0, -0.125f, -1.25f, 0, 0, 0, 1};
    memset(guarded, 0x59, 66);
    C_MTXOrtho(matrix, 3.0f, -1.0f, -2.0f, 4.0f, 2.0f, 10.0f);
    CHECK(check_matrix(matrix, ortho));

    const float frustum[] = {2.f/3, 0, 1.f/3, 0, 0, 1, 0.5f, 0, 0, 0, -0.25f, -2.5f, 0, 0, -1, 0};
    memset(guarded, 0x59, 66);
    C_MTXFrustum(matrix, 3.0f, -1.0f, -2.0f, 4.0f, 2.0f, 10.0f);
    CHECK(check_matrix(matrix, frustum));

    CHECK(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    puts("透視・平行・非対称投影行列4例の全64要素と前後の書き込み境界を検証しました。");
    return 0;
}
