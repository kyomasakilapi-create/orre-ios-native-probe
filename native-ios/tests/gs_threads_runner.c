#include "function_dispatch.h"
#include "runtime_core.h"
#include "xd_gs_threads.h"
#include "xd_rel.h"
#include <assert.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void PortGSthread_Create(void *, void *, void *, uint32_t);
void PortGSthread_SetArg(void *, int32_t, uint32_t);
void PortGSthread_Run(void *);
void PortGSthread_SwitchToScheduler(void);
void PortGSthread_Destroy(void *);

static OrreGuestWindow window;
static OrreRuntime runtime;
static void *thread_object;
static uint8_t *expected_pointer;
static uint32_t exited;
static uint32_t stack_address;

static void no_call(void) { assert(0); }

/* ブリッジから渡された整数レジスターの32ビットすべてを調べる。 */
static uint32_t inspect_narrow_words(uint32_t bit, uint32_t byte, uint32_t signed_byte,
                                     uint32_t half, uint32_t signed_half) {
    assert(bit == 1 && byte == 0xea && signed_byte == UINT32_C(0xffffffea));
    assert(half == 0x80da && signed_half == UINT32_C(0xffff80da));
    return UINT32_C(0x012380ea);
}

static _Bool return_bit(void) { return 1; }
static uint8_t return_byte(void) { return 0xea; }
static int8_t return_signed_byte(void) { return -22; }
static uint16_t return_half(void) { return 0x80da; }
static int16_t return_signed_half(void) { return -32550; }

static void write_report(void *context, const char *message) {
    int fd = *(int *)context;
    size_t size = strlen(message);
    assert(write(fd, message, size) == (ssize_t)size);
}

static void expect_failure(uint32_t entry, const char *details, const char *reason, int coroutine, int require_void) {
    int channels[2];
    assert(pipe(channels) == 0);
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(channels[0]);
        runtime.xd_startup_context = &channels[1];
        runtime.xd_startup_call_failure = write_report;
        if (coroutine) {
            PortGSthread_Create(thread_object, (void *)(uintptr_t)entry, NULL, 0x4000);
            PortGSthread_Run(thread_object);
        } else {
            const uint32_t arguments[8] = {0};
            (void)orre_game_call_words(entry, arguments, "合成REL呼出し", NULL, require_void);
        }
        _exit(97);
    }
    close(channels[1]);
    int status;
    assert(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    char message[640] = {0};
    assert(read(channels[0], message, sizeof message - 1) > 0);
    close(channels[0]);
    assert(strstr(message, coroutine ? "GS協調スレッド開始" : "合成REL呼出し"));
    assert(strstr(message, coroutine ? "スレッド=80008000" : "スレッド=00000000"));
    assert(strstr(message, details) && strstr(message, reason));
}

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
}

static uint64_t tick(void *context) {
    (void)context;
    return 0;
}

static uint32_t play(uint8_t *data, uint32_t integer) {
    volatile uint32_t local = integer ^ UINT32_C(0xeada1234);
    assert(orre_guest_checked(&window, (const void *)&local, sizeof local, &stack_address));
    assert(stack_address >= ORRE_LOW_BASE && stack_address < ORRE_MEM1_BASE);
    assert(data == expected_pointer && integer == UINT32_C(0xe0000000));
    assert(!orre_runtime_unbind(&runtime));
    *data = 7;
    PortGSthread_SwitchToScheduler();
    assert(local == UINT32_C(0x0ada1234));
    *data = 9;
    return 42;
}

static void finish(uint32_t result) {
    exited = result;
    PortGSthread_Destroy(thread_object);
    PortGSthread_SwitchToScheduler();
    assert(0);
}

int main(void) {
    const OrreDiscBoot boot = {.arena_low=0x80008000, .arena_high=0x81000000};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    thread_object = orre_guest_pointer(&window, 0x80008000, 32);
    expected_pointer = orre_guest_pointer(&window, 0x80008100, 1);
    assert(thread_object && expected_pointer);

    const OrreFunctionEntry functions[] = {
        {0x80003100, (OrreNativeFunction)play, "play", NULL, "ipi"},
        {0x80003108, no_call, "untyped", NULL, NULL},
        {0x8000310c, no_call, "invalid", NULL, "v?"},
        {0x80003110, no_call, "invalid_result", NULL, "?"},
        {0x80003114, (OrreNativeFunction)inspect_narrow_words, "inspect_narrow_words", NULL, "ibcCsS"},
        {0x80003118, (OrreNativeFunction)return_bit, "return_bit", NULL, "b"},
        {0x8000311c, (OrreNativeFunction)return_byte, "return_byte", NULL, "c"},
        {0x80003120, (OrreNativeFunction)return_signed_byte, "return_signed_byte", NULL, "C"},
        {0x80003124, (OrreNativeFunction)return_half, "return_half", NULL, "s"},
        {0x80003128, (OrreNativeFunction)return_signed_half, "return_signed_half", NULL, "S"},
    };
    const OrreExtraFunction exits[] = {{0x12000000, (OrreNativeFunction)finish, "vi"}};
    const OrreExtraImage image = {.base=ORRE_EXTRA_BASE, .functions=exits, .function_count=1};
    OrreExtraState extra = {0};
    OrreDispatchState dispatch;
    char error[128];
    assert(orre_extra_load(&window, &image, &extra, error, sizeof error));
    assert(orre_dispatch_bind(&dispatch, &window, functions, sizeof functions / sizeof *functions, &extra));
    assert(orre_dispatch_claim_current(&dispatch));

    for (int i = 0; i < 2; ++i) {
        PortGSthread_Create(thread_object, (void *)(uintptr_t)functions[0].address,
                            (void *)(uintptr_t)exits[0].guest, 0x4000);
        uint32_t next = window.low_next;
        PortGSthread_SetArg(thread_object, 0, 0x80008100);
        PortGSthread_SetArg(thread_object, 1, 0xe0000000);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 7 && !exited);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 9 && exited == 42 && window.low_next == next);
        exited = 0;
        if (!i) {
            PortGSthread_Create(thread_object, (void *)(uintptr_t)functions[0].address,
                                (void *)(uintptr_t)exits[0].guest, 0x4000);
            assert(window.low_next == next);
            PortGSthread_Destroy(thread_object);
        }
    }

    const uint32_t arguments[8] = {0xffffffff, 0x1234a5ea, 0x1234a5ea, 0x567880da, 0x567880da};
    const uint32_t expected[] = {0x012380ea, 1, 0xea, 0xffffffea, 0x80da, 0xffff80da};
    for (size_t i = 0; i < sizeof expected / sizeof *expected; ++i)
        assert(orre_game_call_words(0x80003114 + 4 * (uint32_t)i, arguments, "合成REL呼出し", NULL, 0) == expected[i]);

    expect_failure(0x80003104, "要求=80003104", "関数表に要求先がありません", 1, 0);
    expect_failure(0x80003108, "要求=80003108 untyped", "登録済みの関数にワード呼出しABIがありません", 1, 0);
    expect_failure(0x8000310c, "ABI=v?", "引数の型が不正", 0, 0);
    expect_failure(0x80003110, "ABI=?", "戻り値の型が不正", 0, 0);
    expect_failure(0x80003100, "ABI=ipi", "引数なし・戻り値なしのABIが必要", 0, 1);
    unsigned char *module = orre_guest_pointer(&window, 0x80010000, 0x50);
    assert(module);
    orre_write_be32(module, 1);
    orre_write_be32(module + 0xc, 1);
    orre_write_be32(module + 0x10, 0x40);
    orre_write_be32(module + 0x1c, 1);
    orre_write_be32(module + 0x40, 0x49);
    orre_write_be32(module + 0x44, 4);
    assert(orre_rel_link(&runtime, module, NULL));
    expect_failure(0x80010048, "要求=80010048", "リンク済みRELのコード", 1, 0);
    assert(orre_rel_unlink(&runtime, module));

    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}
