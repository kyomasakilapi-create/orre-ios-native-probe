#import "xd_disc_open.h"
#include <stdio.h>
#include <string.h>

#define CHECK(value) do { if (!(value)) { fprintf(stderr, "FAIL: retail disc opening line %d\n", __LINE__); return 1; } ++checks; } while (0)

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        unsigned checks = 0;
        NSURL *root = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
            URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        OrreDiscStore *store = [[OrreDiscStore alloc]
            initWithSupport:[root URLByAppendingPathComponent:@"support" isDirectory:YES]
                  documents:[root URLByAppendingPathComponent:@"documents" isDirectory:YES]];

        NSError *error = nil;
        CHECK(![[OrreRetailDisc alloc] initWithStore:store error:&error]);
        CHECK([error.localizedDescription containsString:@"起動するディスクがありません"]);
        CHECK([error.localizedDescription containsString:OrreDiscInboxLocation]);
        CHECK([store prepare:NULL]);
        NSMutableData *fixture = [NSMutableData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
        CHECK(fixture.length >= 6);
        NSURL *source = [store.inbox URLByAppendingPathComponent:@"fixture.iso"];
        CHECK([fixture writeToURL:source options:0 error:NULL]);
        CHECK(![store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:NULL]);
        CHECK([store importURL:source role:OrreDiscColosseumComparison progress:[NSProgress progressWithTotalUnitCount:1] error:NULL]);
        CHECK(![[OrreRetailDisc alloc] initWithStore:store error:&error]);
        CHECK([error.localizedDescription containsString:@"起動するディスクがありません"]);
        CHECK([store importURL:source role:OrreDiscColosseumRuntime progress:[NSProgress progressWithTotalUnitCount:1] error:NULL]);
        CHECK([store selectRuntimeGameID:@"GC6E01" error:NULL]);
        CHECK(![[OrreRetailDisc alloc] initWithStore:store error:&error]);
        CHECK([error.localizedDescription containsString:@"北米版コロシアムの固定リビジョンに一致しません"]);
        NSDictionary *selectedColosseum = [store selectedRuntime:NULL];
        CHECK([selectedColosseum[@"game_id"] isEqual:@"GC6E01"]);
        CHECK(![[OrreRetailDisc alloc] initWithStore:store gameID:@"GXXE01" error:&error]);
        CHECK([error.localizedDescription containsString:@"起動するディスクがありません"]);

        memcpy(fixture.mutableBytes, "GXXE01", 6);
        CHECK([fixture writeToURL:source options:0 error:NULL]);
        NSDictionary *retargeted = [store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:NULL];
        CHECK(retargeted);
        CHECK(![[OrreRetailDisc alloc] initWithStore:store gameID:@"GXXE01" error:&error]);
        CHECK([error.localizedDescription containsString:@"北米版XDの固定リビジョンに一致しません"]);
        CHECK([[store selectedRuntime:NULL] isEqualToDictionary:selectedColosseum]);
        CHECK([store selectRuntimeGameID:@"GXXE01" error:NULL]);
        CHECK(![[OrreRetailDisc alloc] initWithStore:store error:&error]);
        CHECK([error.localizedDescription containsString:@"北米版XDの固定リビジョンに一致しません"]);
        CHECK([[[store current:NULL] objectForKey:@"directory"] isEqual:retargeted[@"directory"]]);
        CHECK([NSFileManager.defaultManager removeItemAtURL:root error:NULL]);
        printf("PASS: retail disc opening %u checks\n", checks);
        return 0;
    }
}
