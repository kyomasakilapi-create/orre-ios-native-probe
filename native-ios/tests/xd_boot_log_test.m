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
        [log recordStartupStage:@"警告画面が閉じるのを待機"];
        [log recordProgressAt:15 video:@"初回画面待ち"];
        CHECK([reopened.lastPhase isEqualToString:@"15秒時点｜進行 警告画面が閉じるのを待機｜音声 初期化前｜映像 初回画面待ち"]);
        [log recordAudioStage:@"音声DMAを開始"];
        [log recordPhase:@"映像出力の診断"];
        [log recordProgressAt:30 video:@"黒以外の画面を表示済み"];
        CHECK([reopened.lastPhase isEqualToString:@"30秒時点｜進行 警告画面が閉じるのを待機｜音声 音声DMAを開始｜映像 黒以外の画面を表示済み"]);
        [log recordStartupStage:@"フェードを開始"];
        [log recordProgressAt:60 video:@"黒以外の画面を表示済み"];
        CHECK([reopened.lastPhase containsString:@"60秒時点｜進行 フェードを開始｜音声 音声DMAを開始"]);
        [log beginWithVersion:@"0.1.2" build:@"8"];
        [log recordProgressAt:15 video:@"初回画面待ち"];
        CHECK([reopened.lastPhase containsString:@"開始準備中｜音声 初期化前"]);
        [log recordPhase:@"使用中のディスクを確認"];
        CHECK(![reopened.text containsString:@"起動 124"]);
        CHECK([reopened.lastPhase isEqualToString:@"使用中のディスクを確認"]);
        CHECK([[NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL] isEqualToString:text]);
        NSString *sample = [@"映像診断" stringByPaddingToLength:4096 withString:@"0" startingAtIndex:0];
        for (unsigned i = 0; i < 32; ++i) [log recordVideoSummary:sample];
        CHECK(reopened.text.length < 98304);
        for (unsigned i = 1; i <= 10; ++i)
            [log recordPhase:[NSString stringWithFormat:@"GX診断 %u/10", i]];
        CHECK([reopened.lastPhase isEqualToString:@"GX診断 10/10"]);
        CHECK([reopened writeSnapshotToURL:exported error:NULL]);
        NSString *snapshot = [NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL];
        CHECK([[snapshot componentsSeparatedByString:@"GX診断 "] count] == 11);
        CHECK([NSFileManager.defaultManager removeItemAtURL:folder error:NULL]);
        printf("PASS: startup log %u checks\n", checks);
        return 0;
    }
}
