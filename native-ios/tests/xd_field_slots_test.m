#import "xd_field_slots.h"
#include "runtime_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { Build = 42, Build53 = 53, Build54 = 54, Build56 = 56, Build57 = 57, Build58 = 58, Build59 = 59, Build60 = 60, Build61 = 61, Build62 = 62, Build63 = 63,
       Map = 77, Seed = 0x12345678, Position = 0x20, Party = 0x40, Flags = 0x80 };

@interface FieldFixture : NSObject
@property(nonatomic, strong) NSURL *root;
@property(nonatomic) NSUInteger slot;
@property(nonatomic, strong) OrreXdFieldSlot *restore;
@property(nonatomic) BOOL requested;
@property(nonatomic) unsigned verified;
@end
@implementation FieldFixture
@end

static const OrreDiscRevision disc = {.game_id = "GXXE01", .dol_sha1 = {0x5a}, .dol_size = 256};
static uint64_t fixtureClock(void *context) { (void)context; return 1; }

static uint32_t ready(void *context) { return [(__bridge FieldFixture *)context requested]; }

static void capture(void *context, const void *data, const OrreXdFieldState *observation) {
    FieldFixture *fixture = (__bridge FieldFixture *)context;
    NSData *state = [NSData dataWithBytes:data length:ORRE_XD_FIELD_SAVE_BYTES];
    assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build, *observation, state, NULL));
}

static uint32_t load(void *context, void *data) {
    OrreXdFieldSlot *restore = [(__bridge FieldFixture *)context restore];
    if (data && restore) memcpy(data, restore.state.bytes, restore.state.length);
    return restore.floorID;
}

static const OrreXdFieldState *expected(void *context) {
    FieldFixture *fixture = (__bridge FieldFixture *)context;
    // The host exposes the on-disk values to the guest after validation.
    static OrreXdFieldState observation;
    observation = fixture.restore.observation;
    return &observation;
}

static void verified(void *context, const OrreXdFieldState *actual) {
    FieldFixture *fixture = (__bridge FieldFixture *)context;
    const OrreXdFieldState saved = fixture.restore.observation;
    assert(orre_xd_field_differences(&saved, actual) == 0);
    OrreXdFieldState changed = *actual;
    changed.yaw += 1;
    changed.x += 10;
    changed.party ^= 1;
    changed.items ^= 1;
    changed.flags ^= 1;
    changed.seed ^= 1;
    changed.money += 100;
    assert(saved.money == 9450);
    assert(orre_xd_field_differences(&saved, &changed) ==
           (ORRE_FIELD_POSITION | ORRE_FIELD_YAW | ORRE_FIELD_PARTY | ORRE_FIELD_ITEMS | ORRE_FIELD_FLAGS | ORRE_FIELD_RNG | ORRE_FIELD_MONEY));
    ++fixture.verified;
}

static void original_session(FieldFixture *fixture, BOOL save) {
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    const OrreDiscBoot boot = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    const OrreXdFieldSave host = {(__bridge void *)fixture, ready, capture, load, expected, NULL, verified, NULL, NULL};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, fixtureClock, NULL));
    runtime.xd_field_save = &host;
    unsigned char *guest = orre_guest_mem1(&window, 0x80501000, ORRE_XD_FIELD_SAVE_BYTES);
    assert(guest);
    const unsigned char position[] = {19, 37, 83, 0x60};
    const unsigned char party[] = {5, 3, 1, 0, 0, 0};
    if (save) {
        assert(!orre_xd_field_ready() && !orre_xd_field_pending());
        orre_write_be32(guest + 0x140 + 0x8e4, 9450);
        memcpy(guest + Position, position, sizeof position);
        memcpy(guest + Party, party, sizeof party);
        guest[Flags] = (unsigned char)fixture.slot;
        fixture.requested = YES;
        assert(orre_xd_field_ready());
        orre_xd_field_observe(guest, guest, (uint32_t)(Map + fixture.slot), Seed, 919, 19, 37, 83, 1.25f);
        fixture.requested = NO;
        memset(guest, 0xba, ORRE_XD_FIELD_SAVE_BYTES);
    } else {
        fixture.restore = OrreXdFieldSlotRead(fixture.root, fixture.slot, &disc, Build63, NULL);
        assert(fixture.restore && orre_xd_field_pending());
        assert(orre_xd_field_load(NULL) == Map + fixture.slot);
        assert(!orre_xd_field_load(guest));
        assert(orre_xd_field_phase(ORRE_FIELD_TITLE) == ORRE_FIELD_TITLE);
        memset(guest, 0xcd, ORRE_XD_FIELD_SAVE_BYTES); // Normal card data arrives before the title menu.
        assert(orre_xd_field_phase(ORRE_FIELD_MENU) == ORRE_FIELD_TITLE);
        assert(orre_xd_field_phase(ORRE_FIELD_CARD) == ORRE_FIELD_CARD);
        assert(!orre_xd_field_load(guest));
        assert(orre_xd_field_phase(ORRE_FIELD_MENU) == ORRE_FIELD_MENU);
        assert(orre_xd_field_load(guest) == Map + fixture.slot);
        assert(orre_xd_field_phase(ORRE_FIELD_ENTRY) == ORRE_FIELD_ENTRY);
        const unsigned verifies = fixture.verified;
        orre_xd_field_observe(NULL, guest, (uint32_t)(Map + fixture.slot), orre_xd_field_seed(), 919,
                              orre_xd_field_pose(0), orre_xd_field_pose(1), orre_xd_field_pose(2), orre_xd_field_pose(3));
        assert(fixture.verified == verifies + 1);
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
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build + 2, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build + 3, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build + 4, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build + 10, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build53, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build56, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build57, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build58, NULL));
        assert(OrreXdFieldSlotRead(fixture.root, 1, &disc, Build59, NULL));
        assert(!OrreXdFieldSlotRead(fixture.root, 1, &disc, Build63 + 1, NULL));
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
        fixture.slot = 2;
        OrreXdFieldSlot *slot = OrreXdFieldSlotRead(fixture.root, fixture.slot, &disc, Build, NULL);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build53, slot.observation, slot.state, NULL));
        assert(!OrreXdFieldSlotRead(fixture.root, fixture.slot, &disc, Build53 - 1, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build54, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build56, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build57, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build58, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build59, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build60, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build61, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert(OrreXdFieldSlotWrite(fixture.root, fixture.slot, &disc, Build62, slot.observation, slot.state, NULL));
        original_session(fixture, NO);
        assert([normal isEqualToData:[NSData dataWithContentsOfURL:normalCard]]);
        assert([NSFileManager.defaultManager removeItemAtURL:fixture.root error:NULL]);
        puts("PASS: XD field slots, restart map, position, party, flags and RNG; card, identity and integrity checks");
    }
    return 0;
}
