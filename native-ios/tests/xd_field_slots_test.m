#import "xd_field_slots.h"
#include "runtime_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { Build = 40, Map = 77, Seed = 0x12345678, Position = 0x20, Party = 0x40, Flags = 0x80 };

@interface FieldFixture : NSObject
@property(nonatomic, strong) NSURL *root;
@property(nonatomic) NSUInteger slot;
@property(nonatomic, strong) OrreXdFieldSlot *restore;
@property(nonatomic) BOOL requested;
@end
@implementation FieldFixture
@end

static const OrreDiscRevision disc = {.game_id = "GXXE01", .dol_sha1 = {0x5a}, .dol_size = 256};
static uint64_t fixtureClock(void *context) { (void)context; return 1; }

static uint32_t ready(void *context) { return [(__bridge FieldFixture *)context requested]; }

static void capture(void *context, const void *data, uint32_t floor, uint32_t seed) {
    FieldFixture *fixture = (__bridge FieldFixture *)context;
    NSData *state = [NSData dataWithBytes:data length:ORRE_XD_FIELD_SAVE_BYTES];
    assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build, floor, seed, state, NULL));
}

static uint32_t load(void *context, void *data) {
    OrreXdFieldSlot *restore = [(__bridge FieldFixture *)context restore];
    if (data && restore) memcpy(data, restore.state.bytes, restore.state.length);
    return restore.floorID;
}

static uint32_t seed(void *context) { return [(__bridge FieldFixture *)context restore].seed; }

static void original_session(FieldFixture *fixture, BOOL save) {
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    const OrreDiscBoot boot = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    const OrreXdFieldSave host = {(__bridge void *)fixture, ready, capture, load, seed, NULL};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, fixtureClock, NULL));
    runtime.xd_field_save = &host;
    unsigned char *guest = orre_guest_mem1(&window, 0x80501000, ORRE_XD_FIELD_SAVE_BYTES);
    assert(guest);
    const unsigned char position[] = {19, 37, 83, 0x60};
    const unsigned char party[] = {5, 3, 1, 0, 0, 0};
    if (save) {
        assert(!orre_xd_field_ready());
        memcpy(guest + Position, position, sizeof position);
        memcpy(guest + Party, party, sizeof party);
        guest[Flags] = (unsigned char)fixture.slot;
        fixture.requested = YES;
        assert(orre_xd_field_ready());
        orre_xd_field_captured(guest, (uint32_t)(Map + fixture.slot), Seed);
        fixture.requested = NO;
        memset(guest, 0xba, ORRE_XD_FIELD_SAVE_BYTES);
    } else {
        fixture.restore = OrreXdFieldSlotRead(fixture.root, fixture.slot, &disc, Build, NULL);
        assert(fixture.restore);
        assert(orre_xd_field_load(NULL) == Map + fixture.slot);
        assert(orre_xd_field_load(guest) == Map + fixture.slot);
        assert(orre_xd_field_seed() == Seed);
        assert(!memcmp(guest + Position, position, sizeof position));
        assert(!memcmp(guest + Party, party, sizeof party));
        assert(guest[Flags] == fixture.slot);
    }
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

int main(void) {
    @autoreleasepool {
        FieldFixture *fixture = [FieldFixture new];
        fixture.root = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
        assert([NSFileManager.defaultManager createDirectoryAtURL:fixture.root withIntermediateDirectories:YES attributes:nil error:NULL]);
        NSURL *normalCard = [fixture.root URLByAppendingPathComponent:@"normal-card-test"];
        NSData *normal = [@"synthetic card" dataUsingEncoding:NSUTF8StringEncoding];
        assert([normal writeToURL:normalCard atomically:YES]);
        for (NSUInteger slot = 1; slot <= ORRE_XD_FIELD_SAVE_SLOTS; ++slot) {
            fixture.slot = slot;
            original_session(fixture, YES);
        }
        for (NSUInteger slot = 1; slot <= ORRE_XD_FIELD_SAVE_SLOTS; ++slot) {
            fixture.slot = slot;
            original_session(fixture, NO);
        }
        assert([normal isEqualToData:[NSData dataWithContentsOfURL:normalCard]]);
        assert(!OrreXdFieldSlotRead(fixture.root, 0, &disc, Build, NULL));
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &disc, Build + 1, NULL));
        OrreDiscRevision other = disc;
        other.game_id[0] = 'X';
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &other, Build, NULL));
        other = disc;
        ++other.revision;
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &other, Build, NULL));
        other = disc;
        ++other.dol_sha1[0];
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &other, Build, NULL));
        NSURL *first = OrreXdFieldSlotURL(fixture.root, 1);
        NSMutableData *damaged = [[NSData dataWithContentsOfURL:first] mutableCopy];
        ((unsigned char *)damaged.mutableBytes)[100] ^= 8;
        assert([damaged writeToURL:first atomically:YES]);
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &disc, Build, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 2, &disc, Build, NULL));
        assert([NSFileManager.defaultManager removeItemAtURL:fixture.root error:NULL]);
        puts("PASS: XD field slots, restart map, position, party, flags and RNG; card, identity and integrity checks");
    }
    return 0;
}
