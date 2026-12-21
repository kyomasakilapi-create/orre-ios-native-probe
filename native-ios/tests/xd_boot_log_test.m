#import "xd_boot_log.h"
#import <ImageIO/ImageIO.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "FAIL: startup log line %d\n", __LINE__); return 1; } ++checks; } while (0)

// 容量不足などの書き込み拒否を、実際のデータを壊さずに再現する。
@interface OrreBootLog (PersistenceTest)
- (BOOL)persist:(NSDictionary *)run;
@end
@interface UnwritableBootLog : OrreBootLog
@property(nonatomic) BOOL rejectWrites;
@end
@implementation UnwritableBootLog
- (BOOL)persist:(NSDictionary *)run {
    return !self.rejectWrites && [super persist:run];
}
@end

static NSData *SyntheticThumbnail(void) {
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(NULL, 640, 480, 8, 640 * 4, rgb, kCGImageAlphaNoneSkipLast);
    CGColorSpaceRelease(rgb);
    CGContextSetRGBFillColor(context, 0.25, 0.6, 0.4, 1);
    CGContextFillRect(context, CGRectMake(0, 0, 640, 480));
    CGImageRef source = CGBitmapContextCreateImage(context);
    CGContextRelease(context);
    NSData *jpeg = OrreBootReportThumbnail(source);
    CGImageRelease(source);
    return jpeg;
}

static void runJournalChild(NSString *executable, NSURL *checkpoint, NSString *mode) {
    NSTask *child = [NSTask new];
    child.executableURL = [NSURL fileURLWithPath:executable];
    child.arguments = @[@"--journal-abrupt-exit", checkpoint.path, mode];
    [child launch];
    [child waitUntilExit];
    if (child.terminationReason != NSTaskTerminationReasonExit || child.terminationStatus != 73)
        abort();
}

int main(int argc, char **argv) {
    @autoreleasepool {
        unsigned checks = 0;
        if (argc == 4 && !strcmp(argv[1], "--journal-abrupt-exit")) {
            NSURL *checkpoint = [NSURL fileURLWithFileSystemRepresentation:argv[2] isDirectory:NO relativeToURL:nil];
            UnwritableBootLog *child = [[UnwritableBootLog alloc] initWithURL:checkpoint];
            CHECK([child beginColosseumBootJournalForBuild:@"59"]);
            OrreWriteColosseumBootStage("直前の段階を独立ファイルへ保存");
            if (!strcmp(argv[3], "header")) {
                CHECK([child beginWithVersion:@"0.1.2" build:@"59"]);
                child.rejectWrites = YES;
                [child recordStartupStage:@"通常報告で失われた段階"];
            }
            _exit(73); // Deliberately skip all object cleanup and normal report finalization.
        }
        NSURL *folder = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
            URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        CHECK(OrrePrepareReportDirectory(folder));
        NSNumber *excluded = nil;
        CHECK([folder getResourceValue:&excluded forKey:NSURLIsExcludedFromBackupKey error:NULL] && excluded.boolValue);
        NSURL *stored = [folder URLByAppendingPathComponent:@"stored.plist"];
        NSURL *exported = [folder URLByAppendingPathComponent:@"shared.html"];
        UnwritableBootLog *log = [[UnwritableBootLog alloc] initWithURL:stored];
        CHECK(!log.text && !log.lastPhase);
        [log recordPhase:@"開始前"];
        CHECK(!log.text);

        NSURL *diagnostic = [folder URLByAppendingPathComponent:@"GC6E01" isDirectory:YES];
        CHECK(OrrePrepareReportDirectory(diagnostic));
        NSURL *journalPlist = [diagnostic URLByAppendingPathComponent:@"stored.plist"];
        NSURL *journalHtml = [diagnostic URLByAppendingPathComponent:@"shared.html"];
        NSString *runner = NSProcessInfo.processInfo.arguments.firstObject;
        OrreBootLog *journal = [[OrreBootLog alloc] initWithURL:journalPlist];
        runJournalChild(runner, journalPlist, @"without-plist");
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:journalPlist.path]);
        CHECK([journal.text containsString:@"GC6E01 起動記録 ／ build 59"]);
        CHECK([journal.text containsString:@"直前の段階を独立ファイルへ保存"]);
        CHECK([journal writeSnapshotToURL:journalHtml error:NULL]);
        CHECK([[NSString stringWithContentsOfURL:journalHtml encoding:NSUTF8StringEncoding error:NULL]
            containsString:@"直前の段階を独立ファイルへ保存"]);

        runJournalChild(runner, journalPlist, @"header");
        CHECK([journal.text containsString:@"版 0.1.2 / build 59"]);
        CHECK(![journal.text containsString:@"通常報告で失われた段階"]);
        CHECK([journal.text containsString:@"直前の段階を独立ファイルへ保存"]);
        NSFileHandle *partial = [NSFileHandle fileHandleForWritingToURL:[diagnostic URLByAppendingPathComponent:
            @"orre-gc6e01-startup-v1.log"] error:NULL];
        CHECK(partial);
        [partial seekToEndOfFile];
        const unsigned char torn[] = {0xe6, 0xad};
        [partial writeData:[NSData dataWithBytes:torn length:sizeof torn]];
        [partial closeFile];
        CHECK([journal.text hasSuffix:@"直前の段階を独立ファイルへ保存\n"]);

        CHECK([log beginWithVersion:@"0.1.2" build:@"19" pins:@"synthetic" macCoverage:@"合成データ"]);
        CHECK(!log.lastPhase);
        [log recordOfficialJapaneseSummary:@"GXXJ01 合成初回"];
        [log recordStartupStage:@"ディスク照合済み"];
        [log recordAudioStage:@"音声DMAを開始"];
        [log recordPhase:@"起動 192　転送を要求"];
        OrreBootLog *reopened = [[OrreBootLog alloc] initWithURL:stored];
        [log recordMetalWaitAtStage:184 thread:@"Orre original" function:@"glmtl::waitSerial"];
        CHECK([reopened.text containsString:@"最終Metal待ちの事前記録　段階 184 ／ スレッド Orre original ／ 関数 glmtl::waitSerial"]);
        NSString *text = reopened.text;
        CHECK([text containsString:@"0.1.2 / build 19"]);
        CHECK([reopened hasUnfinishedRunForBuild:@"19"] && ![reopened hasUnfinishedRunForBuild:@"20"]);
        CHECK([reopened.lastPhase isEqualToString:@"起動 192　転送を要求"]);
        [log finishWithState:@"中断"];
        CHECK([reopened hasUnfinishedRunForBuild:@"19"]);
        log.rejectWrites = YES;
        [log recordPhase:@"空き容量不足で保存されない"];
        CHECK(![reopened.text containsString:@"空き容量不足で保存されない"]);
        CHECK(![log beginWithVersion:@"0.1.2" build:@"20"] && [reopened hasUnfinishedRunForBuild:@"19"]);
        log.rejectWrites = NO;
        CHECK([log beginWithVersion:@"0.1.2" build:@"20"]);
        [log recordOfficialJapaneseSummary:@"GXXJ01 合成次回"];
        [log recordOfficialJapaneseSummary:@"GXXJ01 合成次回更新"];
        CHECK([reopened hasUnfinishedRunForBuild:@"20"] && ![reopened hasUnfinishedRunForBuild:@"19"]);
        CHECK([reopened.text containsString:@"前回 build 19 / 実行ID "]);
        CHECK([reopened.text containsString:@"前回の起動段階 ディスク照合済み"]);
        CHECK([reopened.text containsString:@"前回の音声段階 音声DMAを開始"]);
        CHECK([reopened.text containsString:@"前回の最終Metal待ちの事前記録　段階 184 ／ スレッド Orre original ／ 関数 glmtl::waitSerial"]);
        [log recordPhase:@"<原作データなし>"];
        NSData *jpeg = SyntheticThumbnail();
        CHECK(jpeg.length > 100 && jpeg.length < 16384);
        CGImageSourceRef reader = CGImageSourceCreateWithData((__bridge CFDataRef)jpeg, NULL);
        NSDictionary *props = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(reader, 0, NULL));
        CFRelease(reader);
        CHECK([props[(__bridge NSString *)kCGImagePropertyPixelWidth] intValue] == 160);
        CHECK([props[(__bridge NSString *)kCGImagePropertyPixelHeight] intValue] == 120);
        [log recordFrameAt:0 summary:@"合成ゲーム画素" jpeg:jpeg];
        [log recordFrameAt:0 summary:@"重複" jpeg:jpeg];
        [log recordFrameAt:3 summary:@"画像生成失敗" jpeg:nil];
        [log recordFrameAt:8 summary:@"容量を超えた画像" jpeg:[NSMutableData dataWithLength:32768]];
        CHECK([reopened writeSnapshotToURL:exported error:NULL]);
        NSString *html = [NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL];
        CHECK([html containsString:@"合成ゲーム画素"] && [html containsString:@"画像生成失敗"]);
        CHECK([html containsString:@"&lt;原作データなし&gt;"] && ![html containsString:@"重複"]);
        CHECK([[html componentsSeparatedByString:@"data:image/jpeg;base64,"] count] == 2);

        [log recordStartupStage:@"フェードを開始"];
        [log recordAudioStage:@"音声キューが再生"];
        const NSTimeInterval started = NSProcessInfo.processInfo.systemUptime;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        dispatch_queue_t clock = dispatch_queue_create("orre.report-test", DISPATCH_QUEUE_SERIAL);
        NSMutableArray *milestones = [NSMutableArray array];
        OrreScheduleBootProgress(clock, ^(NSUInteger seconds) {
            [milestones addObject:@(seconds)];
            [log recordProgressAt:seconds video:@"合成フレーム" continuouslyAdvancing:NO];
            if (seconds == 90) dispatch_semaphore_signal(done);
        });
        CHECK(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 97 * NSEC_PER_SEC)) == 0);
        CHECK(NSProcessInfo.processInfo.systemUptime - started >= 89.9);
        CHECK(([milestones isEqualToArray:@[@15, @30, @60, @90]]));
        CHECK([reopened.lastPhase containsString:@"90秒時点｜進行 フェードを開始｜音声 音声キューが再生"]);
        [log recordGameplayCheckpoint:@"合成タイトルメニュー"];
        [log recordGameplayCheckpoint:@"合成タイトルメニュー"];
        CHECK([[reopened.text componentsSeparatedByString:@"合成タイトルメニュー"] count] == 2);
        CHECK([reopened hasUnfinishedRunForBuild:@"20"]);
        [log finishWithState:@"中断"];
        CHECK([reopened hasUnfinishedRunForBuild:@"20"]);
        [log finishWithState:@"実行中"];
        [log recordProgressAt:90 video:@"合成フレーム更新" continuouslyAdvancing:YES];
        CHECK([reopened hasUnfinishedRunForBuild:@"20"]);
        [log finishWithState:@"中断"];
        CHECK(![reopened hasUnfinishedRunForBuild:@"20"]);
        [log finishWithState:@"正常終了"];
        CHECK(![reopened hasUnfinishedRunForBuild:@"20"]);

        [log recordMemorySummary:@"合成開始時 警告なし" kind:OrreBootMemoryLaunch];
        [log recordMemorySummary:@"合成3D移行前 100.0 MiB" kind:OrreBootMemoryTransition];
        [log recordMemorySummary:@"合成移動入力時 180.0 MiB" kind:OrreBootMemoryGameplay];
        [log recordMemorySummary:@"合成iOSメモリー警告 190.0 MiB" kind:OrreBootMemoryWarning];
        [log recordMemorySummary:@"合成定期 185.0 MiB 最大 200.0 MiB" kind:OrreBootMemoryPeriodic];
        CHECK(![reopened.text containsString:@"合成定期"]);
        [log recordVideoSummaries:@[@"合成映像診断", @"合成負荷計測"]];
        CHECK([reopened.text containsString:@"合成定期 185.0 MiB 最大 200.0 MiB"]);
        CHECK([reopened.text containsString:@"合成負荷計測"]);
        [log recordTimingSummary:@"合成動作時間 40ms"];
        [log recordTimingSummary:@"合成動作時間 90ms"];
        NSString *sample = [@"映像診断" stringByPaddingToLength:1800 withString:@"0" startingAtIndex:0];
        for (unsigned i = 0; i < 72; ++i) [log recordVideoSummary:sample];
        CHECK(reopened.text.length < 112000);
        [log recordVideoSummaries:@[sample] audio:@"合成出力 44100Hz" timing:@"合成切替負荷 190ms"];
        CHECK([reopened.text containsString:@"合成出力 44100Hz"] &&
              [reopened.text containsString:@"合成切替負荷 190ms"]);
        [log recordVideoSummaries:@[sample] audio:@"合成出力 48000Hz" timing:@"合成復帰負荷 10ms"];
        CHECK([reopened.text containsString:@"合成出力 48000Hz"] &&
              ![reopened.text containsString:@"合成出力 44100Hz"]);
        [log recordJapaneseSummary:@"GC6J01 字形 一部読込 ／ フォント0 2/3字\n"
                                   @"日本語差し替え 1件 ／ 英語へ戻した候補 1件\n"
                                   @"理由別 字形がなく測定不可（訳文） 1件\n字形採用元 合成\n"
                                   @"実測行幅（合成）\n00000001/f1 枠70・訳文72・余裕採用2"];
        [log recordResumeResult:@"合成すべて一致／位置・向き・手持ち・HP・所持金"
                          timing:@"起動から操作可能 7.000s"];
        CHECK([reopened.text containsString:@"その場セーブ照合｜合成すべて一致"] &&
              [reopened.text containsString:@"その場セーブ時間｜起動から操作可能 7.000s"]);
        CHECK([reopened.text containsString:@"字形採用元 合成"]);
        [log recordAudioWindowFrom:2 to:3 summary:@"対象外" events:@[] dropped:0];
        [log recordAudioWindowFrom:9 to:10 summary:@"技の直前 FIFO 80ms DMA 200"
                            events:@[@{@"first":@10.25, @"last":@10.25, @"label":@"合成技開始"}] dropped:1];
        [log recordAudioWindowFrom:10 to:11 summary:@"技の最中 DSPボイス2–4"
                            events:@[@{@"first":@10.5, @"last":@10.51, @"label":@"合成補充無音"}] dropped:0];
        [log recordAudioWindowFrom:11 to:12.75 summary:@"技の直後 ARQ最大待ち1ms" events:@[] dropped:0];
        [log recordPeriodicSample:@"12秒 合成音声" audioDepth:nil];
        [log recordVideoSummaries:@[@"合成音声の定期保存"]];
        CHECK([reopened.text containsString:@"10.250秒 合成技開始"] &&
              [reopened.text containsString:@"10.500秒 合成補充無音（最終 10.510秒）"] &&
              [reopened.text containsString:@"技の直前 FIFO 80ms DMA 200"] &&
              [reopened.text containsString:@"技の直後 ARQ最大待ち1ms"] &&
              [reopened.text containsString:@"省略されたイベント 1件"] &&
              ![reopened.text containsString:@"対象外"]);
        [log finishWithState:@"実行中"];
        for (unsigned i = 1; i <= 380; ++i)
            [log recordPeriodicSample:[NSString stringWithFormat:@"%u秒 合成毎秒", i] audioDepth:@"目標6 最少0 回復2"];
        [log recordHeartbeat:@"合成稼働確認 映像12回"];
        CHECK([reopened.text containsString:@"380秒 合成毎秒"] &&
              [reopened.text containsString:@"以前の行を除いた数 21"] &&
              ![reopened.text containsString:@"\n20秒 合成毎秒"]);
        CHECK([reopened.text containsString:@"音声キューの全実行集計\n目標6 最少0 回復2"]);
        CHECK([reopened.text containsString:@"最終稼働確認"] && [reopened.text containsString:@"合成稼働確認 映像12回"]);
        for (unsigned i = 1; i <= 10; ++i)
            [log recordPhase:[NSString stringWithFormat:@"GX診断 %u/10", i]];
        CHECK([reopened.lastPhase isEqualToString:@"GX診断 10/10"]);
        CHECK([reopened writeSnapshotToURL:exported error:NULL]);
        html = [NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL];
        CHECK([[html componentsSeparatedByString:@"GX診断 "] count] == 11);
        CHECK([log beginWithVersion:@"0.1.2" build:@"21"]);
        CHECK([reopened.text containsString:@"前回のその場セーブ照合　合成すべて一致"] &&
              [reopened.text containsString:@"過去の行幅診断"] &&
              [reopened.text containsString:@"00000001/f1 枠70・訳文72・余裕採用2"]);
        CHECK([reopened.text containsString:@"前回の日本語表示診断　GC6J01 字形 一部読込"] &&
              [reopened.text containsString:@"前回の日本語表示診断　日本語差し替え 1件"] &&
              [reopened.text containsString:@"前回の日本語表示診断　理由別 字形がなく測定不可"] &&
              ![reopened.text containsString:@"字形採用元 合成"]);
        CHECK([reopened.text containsString:@"前回の最終稼働確認"] && [reopened.text containsString:@"合成稼働確認 映像12回"]);
        CHECK([reopened.text containsString:@"前回の最新の音声・負荷計測"] &&
              [reopened.text containsString:@"合成出力 48000Hz\n合成復帰負荷 10ms"] &&
              ![reopened.text containsString:@"合成出力 44100Hz"]);
        CHECK([reopened.text containsString:@"前回の90秒判定　映像の更新を確認"] &&
              [reopened.text containsString:@"前回の確認　合成タイトルメニュー"] &&
              [reopened.text containsString:@"前回 build 19"]);
        for (NSUInteger i = 22; i <= 23; ++i)
            CHECK([log beginWithVersion:@"0.1.2" build:[@(i) stringValue]]);
        CHECK([reopened writeSnapshotToURL:exported error:NULL]);
        html = [NSString stringWithContentsOfURL:exported encoding:NSUTF8StringEncoding error:NULL];
        CHECK([html containsString:@"合成3D移行前 100.0 MiB"] && [html containsString:@"合成移動入力時 180.0 MiB"]);
        CHECK([html containsString:@"合成iOSメモリー警告 190.0 MiB"] &&
              [html containsString:@"合成定期 185.0 MiB 最大 200.0 MiB"]);
        CHECK([html containsString:@"合成動作時間 90ms"] && ![html containsString:@"合成動作時間 40ms"]);
        for (NSUInteger i = 24; i <= 26; ++i)
            CHECK([log beginWithVersion:@"0.1.2" build:[@(i) stringValue]]);
        CHECK([reopened.text containsString:@"前回 build 22"] && ![reopened.text containsString:@"前回 build 21"]);
        for (unsigned i = 0; i < 70; ++i) [log recordPhase:sample];
        NSString *filler = [sample substringToIndex:120];
        for (unsigned i = 0; i < 15; ++i) [log recordPhase:filler];
        NSString *failure = [@"原作呼出し失敗｜GS協調スレッド開始｜要求=80003110" stringByPaddingToLength:600
                                                                          withString:@"0" startingAtIndex:0];
        CHECK(reopened.text.length + failure.length + 32 > 120000);
        [log recordCallFailure:failure];
        [log recordPhase:@"失敗直後の計測"];
        CHECK([reopened.lastPhase isEqualToString:failure] && [reopened.text containsString:failure]);
        CHECK([log beginWithVersion:@"0.1.2" build:@"27"]);
        CHECK([reopened.text containsString:[@"前回の最終記録 " stringByAppendingString:failure]]);
        NSURL *official = [folder URLByAppendingPathComponent:@"official-history.txt"];
        CHECK([reopened writeOfficialHistoryToURL:official]);
        NSString *historyText = [NSString stringWithContentsOfURL:official encoding:NSUTF8StringEncoding error:NULL];
        CHECK([historyText containsString:@"GXXJ01 合成初回"] &&
              [historyText containsString:@"GXXJ01 合成次回更新"] &&
              ![historyText containsString:@"GXXJ01 合成次回\n"]);
        CHECK([NSFileManager.defaultManager removeItemAtURL:folder error:NULL]);
        printf("PASS: startup log %u checks (90-second schedule)\n", checks);
        return 0;
    }
}
