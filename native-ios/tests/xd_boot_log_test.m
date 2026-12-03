#import "xd_boot_log.h"
#include <stdio.h>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FAIL: startup log line %d\n", __LINE__); return 1; } ++checks; } while (0)

int main(void) {
    @autoreleasepool {
        unsigned checks = 0;
        NSURL *folder = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
            URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        CHECK([NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:NULL]);
        NSURL *stored = [folder URLByAppendingPathComponent:@"stored.txt"];
        NSURL *exported = [folder URLByAppendingPathComponent:@"shared.txt"];
        OrreBootLog *log = [[OrreBootLog alloc] initWithURL:stored];
        CHECK(!log.text && !log.lastPhase);
        [log recordPhase:@"開始前"];
        CHECK(!log.text);
        [log beginWithVersion:@"0.1.2" build:@"8"];
        CHECK(!log.lastPhase);
        [log recordPhase:@"ディスク照合済み"];
        [log recordPhase:@"起動 124　例外ベクターを準備"];
        OrreBootLog *reopened = [[OrreBootLog alloc] initWithURL:stored];
        NSString *text = reopened.text;
        CHECK([text containsString:@"0.1.2 / build 8"]);
        CHECK([text rangeOfString:@"ディスク照合済み"].location < [text rangeOfString:@"起動 124"].location);
        CHECK([reopened.lastPhase isEqualToString:@"起動 124　例外ベクターを準備"]);
        CHECK([reopened writeSnapshotToURL:exported error:NULL]);
        [log beginWithVersion:@"0.1.2" build:@"8"];
        [log recordPhase:@"使用中のディスクを確認"];
        CHECK(![reopened.text containsString:@"起動 124"]);
        CHECK([reopened.lastPhase isEqualToString:@"使用中のディスクを確認"]);
        CHECK([[NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL] isEqualToString:text]);
        CHECK([NSFileManager.defaultManager removeItemAtURL:folder error:NULL]);
        printf("PASS: startup log %u checks\n", checks);
        return 0;
    }
}
