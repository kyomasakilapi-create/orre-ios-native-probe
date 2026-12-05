#include "function_dispatch.h"
#include "xd_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#endif

void CARDInit(void);
int32_t CARDMountAsync(int32_t, void *, void *, void *);
int32_t CARDUnmount(int32_t);
int32_t CARDFastOpen(int32_t, int32_t, void *);
int32_t CARDClose(void *);
int32_t CARDCreateAsync(int32_t, const void *, uint32_t, void *, void *);
int32_t CARDWriteAsync(void *, const void *, int32_t, int32_t, void *);
int32_t CARDReadAsync(void *, void *, int32_t, int32_t, void *);
int32_t CARDSetStatusAsync(int32_t, int32_t, const void *, void *);
int32_t CARDGetStatus(int32_t, int32_t, void *);
int32_t CARDSetAttributesAsync(int32_t, int32_t, uint8_t, void *);
int32_t CARDGetAttributes(int32_t, int32_t, void *);
int32_t CARDGetResultCode(int32_t);

enum { BLOCK = 8192, SAVE_SIZE = 2 * BLOCK, EDIT_OFFSET = BLOCK + 32, EDIT_SIZE = 16 };
enum { READY = 0, NOFILE = -4, IOERROR = -5 };
static const char fixture_name[] = "SyntheticSave";
static const uint32_t callback_address = 0x80003100;
static unsigned assertions, callbacks, other_callbacks;
static int32_t callback_result;

#define CHECK(expression) do { \
    if (!(expression)) { fprintf(stderr, "カード試験 %d: %s\n", __LINE__, #expression); exit(1); } \
    ++assertions; \
} while (0)

typedef struct {
    OrreGuestWindow window;
    OrreRuntime runtime;
    OrreDispatchState dispatch;
    void *info;
    unsigned char *data, *status, *attributes;
    char *name;
    unsigned reads, writes;
} CardFixture;

/* カード以外の任意機能は用いない。ゲスト窓・実行キュー・関数表は実装と共通。 */
int colo_netcoop_guest(void) { return 0; }
void colo_pc_boxes_write(const char *name, int32_t offset, int32_t length) {
    (void)name; (void)offset; (void)length;
}
void colo_log(const char *format, ...) { (void)format; }
void DCFlushRangeNoSync(void *pointer, uint32_t size) { (void)pointer; (void)size; }
void orre_host_wait_ns(void *context, uint64_t nanoseconds) { (void)context; (void)nanoseconds; }
void *orre_rules_online_memory(uint32_t address) {
    return orre_guest_pointer(orre_runtime_current()->window, address, 1);
}
uint32_t orre_rules_read32(uint32_t address) { return orre_read_be32(orre_rules_online_memory(address)); }
void orre_rules_write32(uint32_t address, uint32_t value) { orre_write_be32(orre_rules_online_memory(address), value); }
void orre_rules_write16(uint32_t address, uint16_t value) {
    unsigned char *bytes = orre_rules_online_memory(address);
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}
void orre_rules_write8(uint32_t address, uint8_t value) { *(unsigned char *)orre_rules_online_memory(address) = value; }

static void completed(int32_t channel, int32_t result) {
    CHECK(channel == 0 && !orre_runtime_current()->interrupts);
    ++callbacks;
    callback_result = result;
}

static void unrelated(void *context, int32_t result, uint32_t token) {
    CHECK(!context && result == (int32_t)other_callbacks && token == other_callbacks);
    ++other_callbacks;
}

static void *callback(void) { return (void *)(uintptr_t)callback_address; }
static uint64_t clock_ns(void *context) { (void)context; return 1000; }

static void checkpoint(void *context, uint32_t step) {
    CardFixture *fixture = context;
    CHECK(step == ORRE_XD_CARD_READ_STEP || step == ORRE_XD_CARD_WRITE_STEP);
    if (step == ORRE_XD_CARD_READ_STEP) ++fixture->reads;
    else ++fixture->writes;
}

static void start(CardFixture *fixture) {
    static const OrreFunctionEntry functions[] = {{0x80003100, (OrreNativeFunction)completed, "completed", NULL, NULL}};
    static const OrreDiscBoot boot = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    CHECK(orre_guest_window_open(&fixture->window));
    CHECK(orre_runtime_bind(&fixture->runtime, &fixture->window, &boot, clock_ns, NULL));
    fixture->runtime.xd_startup_checkpoint = checkpoint;
    fixture->runtime.xd_startup_context = fixture;
    CHECK(orre_dispatch_bind(&fixture->dispatch, &fixture->window, functions, 1, NULL));
    CHECK(orre_dispatch_set_current(&fixture->dispatch));
    OSInit();
    fixture->info = orre_guest_mem1(&fixture->window, 0x80500000, 0x14);
    fixture->name = orre_guest_mem1(&fixture->window, 0x80500100, sizeof fixture_name);
    fixture->status = orre_guest_mem1(&fixture->window, 0x80500200, 0x6c);
    fixture->attributes = orre_guest_mem1(&fixture->window, 0x80500300, 1);
    fixture->data = orre_guest_mem1(&fixture->window, 0x80501000, SAVE_SIZE);
    CHECK(fixture->info && fixture->name && fixture->status && fixture->attributes && fixture->data);
    memcpy(fixture->name, fixture_name, sizeof fixture_name);
    CARDInit();
    CHECK(CARDMountAsync(0, NULL, NULL, NULL) == READY);
}

static void stop(CardFixture *fixture) {
    CHECK(orre_runtime_clear_events(&fixture->runtime));
    CHECK(orre_runtime_unbind(&fixture->runtime));
    CHECK(orre_dispatch_set_current(NULL));
    orre_guest_window_close(&fixture->window);
    CHECK(!fixture->window.generation && !orre_runtime_current());
}

static uint8_t initial_byte(size_t offset) { return (uint8_t)(1 + offset % 251); }

static void write_and_stop(const char *temporary_path) {
    CardFixture fixture = {0};
    start(&fixture);
    CHECK(CARDCreateAsync(0, fixture.name, SAVE_SIZE, fixture.info, callback()) == READY);
    CHECK(callbacks == 0 && orre_runtime_poll(&fixture.runtime) == 1 && callbacks == 1);
    CHECK(callback_result == READY && orre_read_be32((unsigned char *)fixture.info + 12) == SAVE_SIZE);
    CHECK(!fixture.writes);
    for (size_t i = 0; i < SAVE_SIZE; ++i) fixture.data[i] = initial_byte(i);
    CHECK(CARDWriteAsync(fixture.info, fixture.data, SAVE_SIZE, 0, NULL) == READY);
    CHECK(fixture.writes == 1);

    fixture.status[0x35] = 0x7e;
    CHECK(CARDSetStatusAsync(0, 0, fixture.status, NULL) == READY);
    CHECK(CARDSetAttributesAsync(0, 0, 0x14, NULL) == READY);

    // 一時ファイルを作れない場合は旧データを維持し、呼出しと通知にエラーを返す。
#ifdef _WIN32
    CHECK(_mkdir(temporary_path) == 0);
#else
    CHECK(mkdir(temporary_path, 0700) == 0);
#endif
    fixture.data[0] = 0xff;
    CHECK(CARDWriteAsync(fixture.info, fixture.data, 1, 0, callback()) == IOERROR);
    CHECK(callbacks == 1 && orre_runtime_poll(&fixture.runtime) == 1 && callbacks == 2);
    CHECK(callback_result == IOERROR && CARDGetResultCode(0) == IOERROR);
    CHECK(rmdir(temporary_path) == 0);

    memset(fixture.data, 0x6c, EDIT_SIZE);
    CHECK(orre_runtime_enqueue(&fixture.runtime, unrelated, NULL, 0, 0));
    CHECK(CARDWriteAsync(fixture.info, fixture.data, EDIT_SIZE, EDIT_OFFSET, callback()) == READY);
    CHECK(fixture.writes == 1);
    CHECK(orre_runtime_enqueue(&fixture.runtime, unrelated, NULL, 1, 1));
    CHECK(CARDUnmount(0) == READY && CARDClose(fixture.info) == READY);
    CHECK(fixture.runtime.pending == 3 && callbacks == 2);
    CHECK(orre_xd_card_shutdown(&fixture.runtime));
    CHECK(fixture.runtime.pending == 2 && callbacks == 2);
    CHECK(orre_runtime_poll(&fixture.runtime) == 2 && other_callbacks == 2 && callbacks == 2);
    stop(&fixture);
}

static void read_and_stop(int expect_save) {
    CardFixture fixture = {0};
    start(&fixture);
    CHECK(CARDFastOpen(0, 0, fixture.info) == (expect_save ? READY : NOFILE));
    if (expect_save) {
        unsigned before = callbacks;
        CHECK(orre_read_be32((unsigned char *)fixture.info + 12) == SAVE_SIZE);
        CHECK(CARDGetStatus(0, 0, fixture.status) == READY && fixture.status[0x35] == 0x7e);
        CHECK(CARDGetAttributes(0, 0, fixture.attributes) == READY && *fixture.attributes == 0x14);
        // 従来どおり不足分はゼロだが、読み切ったという観測は残さない。
        CHECK(CARDReadAsync(fixture.info, fixture.data, 2, SAVE_SIZE - 1, NULL) == READY);
        CHECK(fixture.data[0] == initial_byte(SAVE_SIZE - 1) && fixture.data[1] == 0 && !fixture.reads);
        CHECK(CARDReadAsync(fixture.info, fixture.data, SAVE_SIZE, 0, callback()) == READY);
        CHECK(fixture.reads == 1 && !fixture.writes);
        CHECK(callbacks == before && orre_runtime_poll(&fixture.runtime) == 1 && callbacks == before + 1);
        CHECK(callback_result == READY);
        int match = 1;
        for (size_t i = 0; i < SAVE_SIZE; ++i) {
            uint8_t expected = i >= EDIT_OFFSET && i < EDIT_OFFSET + EDIT_SIZE ? 0x6c : initial_byte(i);
            if (fixture.data[i] != expected) match = 0;
        }
        CHECK(match);
        CHECK(CARDReadAsync(fixture.info, fixture.data, 1, 0, NULL) == READY && fixture.reads == 1);
        CHECK(CARDClose(fixture.info) == READY);
    }
    CHECK(CARDUnmount(0) == READY);
    CHECK(orre_xd_card_shutdown(&fixture.runtime));
    stop(&fixture);
}

int main(int argc, char **argv) {
    CHECK(argc >= 2);
    if (strcmp(argv[1], "write") == 0) {
        CHECK(argc == 4);
        write_and_stop(argv[2]);
        read_and_stop(1);
#ifdef _WIN32
        CHECK(_putenv_s("APPDATA", argv[3]) == 0);
#else
        CHECK(setenv("XDG_DATA_HOME", argv[3], 1) == 0);
#endif
        read_and_stop(0);
    } else {
        CHECK(argc == 2 && strcmp(argv[1], "read") == 0);
        read_and_stop(1);
    }
    printf("カード試験 %u項目成功\n", assertions);
    return 0;
}
