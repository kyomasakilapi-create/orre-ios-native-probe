#include "function_dispatch.h"
#include "runtime_core.h"
#include "xd_gs_threads.h"
#include "xd_rel.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <spawn.h>
extern char **environ;
#endif

void PortGSthread_Create(void *, void *, void *, uint32_t);
void PortGSthread_SetArg(void *, int32_t, uint32_t);
void PortGSthread_Run(void *);
void PortGSthread_SwitchToScheduler(void);
void PortGSthread_Destroy(void *);

static OrreGuestWindow window;
static OrreRuntime runtime;
static OrreExtraState extra;
static OrreDispatchState dispatch;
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

static void bind_fixture(void) {
    const OrreDiscBoot boot = {.arena_low=0x80008000, .arena_high=0x81000000};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    thread_object = orre_guest_pointer(&window, 0x80008000, 32);
    expected_pointer = orre_guest_pointer(&window, 0x80008100, 1);
    assert(thread_object && expected_pointer);

    static const OrreFunctionEntry functions[] = {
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
    static const OrreExtraFunction exits[] = {{0x12000000, (OrreNativeFunction)finish, "vi"}};
    static const OrreExtraImage image = {.base=ORRE_EXTRA_BASE, .functions=exits, .function_count=1};
    char error[128];
    assert(orre_extra_load(&window, &image, &extra, error, sizeof error));
    assert(orre_dispatch_bind(&dispatch, &window, functions, sizeof functions / sizeof *functions, &extra));
    assert(orre_dispatch_claim_current(&dispatch));
}

static void link_fixture_rel(void) {
    unsigned char *module = orre_guest_pointer(&window, 0x80010000, 0x50);
    assert(module);
    orre_write_be32(module, 1);
    orre_write_be32(module + 0xc, 1);
    orre_write_be32(module + 0x10, 0x40);
    orre_write_be32(module + 0x1c, 1);
    orre_write_be32(module + 0x40, 0x49);
    orre_write_be32(module + 0x44, 4);
    assert(orre_rel_link(&runtime, module, NULL));
}

typedef struct {
    uint32_t entry;
    const char *details, *reason;
    int coroutine, require_void, linked_rel;
} FailureCase;

static const FailureCase failures[] = {
    {0x80003104, "要求=80003104", "関数表に要求先がありません", 1, 0, 0},
    {0x80003108, "要求=80003108 untyped", "登録済みの関数にワード呼出しABIがありません", 1, 0, 0},
    {0x8000310c, "ABI=v?", "引数の型が不正", 0, 0, 0},
    {0x80003110, "ABI=?", "戻り値の型が不正", 0, 0, 0},
    {0x80003100, "ABI=ipi", "引数なし・戻り値なしのABIが必要", 0, 1, 0},
    {0x80010048, "要求=80010048", "リンク済みRELのコード", 1, 0, 1},
};

static _Noreturn void run_failure(const FailureCase *test, int report_fd) {
    /* Darwinのゲスト領域はVM_INHERIT_NONE。子自身が割り当てる。 */
    bind_fixture();
    if (test->linked_rel) link_fixture_rel();
    runtime.xd_startup_context = &report_fd;
    runtime.xd_startup_call_failure = write_report;
    if (test->coroutine) {
        PortGSthread_Create(thread_object, (void *)(uintptr_t)test->entry, NULL, 0x4000);
        PortGSthread_Run(thread_object);
    } else {
        const uint32_t arguments[8] = {0};
        (void)orre_game_call_words(test->entry, arguments, "合成REL呼出し", NULL, test->require_void);
    }
    _exit(97);
}

static void expect_failure(char *program, size_t index) {
    const FailureCase *test = &failures[index];
    int channels[2];
    assert(pipe(channels) == 0);
    pid_t child;
#if defined(__APPLE__)
    posix_spawn_file_actions_t actions;
    assert(posix_spawn_file_actions_init(&actions) == 0);
    assert(posix_spawn_file_actions_addclose(&actions, channels[0]) == 0);
    assert(posix_spawn_file_actions_adddup2(&actions, channels[1], STDOUT_FILENO) == 0);
    if (channels[1] != STDOUT_FILENO) assert(posix_spawn_file_actions_addclose(&actions, channels[1]) == 0);
    char number[32];
    snprintf(number, sizeof number, "%zu", index);
    char *args[] = {program, "--failure", number, NULL};
    assert(posix_spawnp(&child, program, &actions, NULL, args, environ) == 0);
    assert(posix_spawn_file_actions_destroy(&actions) == 0);
#else
    (void)program;
    child = fork();
    assert(child >= 0);
    if (!child) {
        close(channels[0]);
        run_failure(test, channels[1]);
    }
#endif
    close(channels[1]);
    int status;
    assert(waitpid(child, &status, 0) == child);
    if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT)
        fprintf(stderr, "GS拒否試験 %08x: 子プロセスの終了状態 0x%x\n", test->entry, (unsigned)status);
    assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    char message[640] = {0};
    assert(read(channels[0], message, sizeof message - 1) > 0);
    close(channels[0]);
    assert(strstr(message, test->coroutine ? "GS協調スレッド開始" : "合成REL呼出し"));
    assert(strstr(message, test->coroutine ? "スレッド=80008000" : "スレッド=00000000"));
    assert(strstr(message, test->details) && strstr(message, test->reason));
}

int main(int argc, char **argv) {
    const size_t cases = sizeof failures / sizeof *failures;
    if (argc == 3 && strcmp(argv[1], "--failure") == 0) {
        char *end;
        unsigned long index = strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end || index >= cases) return 98;
        run_failure(&failures[index], STDOUT_FILENO);
    }
    assert(argc == 1);
    for (size_t i = 0; i < cases; ++i) expect_failure(argv[0], i);

    bind_fixture();
    for (int i = 0; i < 2; ++i) {
        PortGSthread_Create(thread_object, (void *)(uintptr_t)0x80003100, (void *)(uintptr_t)0x12000000, 0x4000);
        uint32_t next = window.low_next;
        PortGSthread_SetArg(thread_object, 0, 0x80008100);
        PortGSthread_SetArg(thread_object, 1, 0xe0000000);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 7 && !exited);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 9 && exited == 42 && window.low_next == next);
        exited = 0;
        if (!i) {
            PortGSthread_Create(thread_object, (void *)(uintptr_t)0x80003100, (void *)(uintptr_t)0x12000000, 0x4000);
            assert(window.low_next == next);
            PortGSthread_Destroy(thread_object);
        }
    }

    const uint32_t arguments[8] = {0xffffffff, 0x1234a5ea, 0x1234a5ea, 0x567880da, 0x567880da};
    const uint32_t expected[] = {0x012380ea, 1, 0xea, 0xffffffea, 0x80da, 0xffff80da};
    for (size_t i = 0; i < sizeof expected / sizeof *expected; ++i)
        assert(orre_game_call_words(0x80003114 + 4 * (uint32_t)i, arguments, "合成REL呼出し", NULL, 0) == expected[i]);

    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}
