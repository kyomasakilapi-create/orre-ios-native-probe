#import "xd_boot_log.h"
#import <ImageIO/ImageIO.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

enum { TextLimit = 120000, VideoTextLimit = 112000, FrameLimit = 7, JPEGBytes = 16384,
       HistoryLimit = 4, GameplayLimit = 12, SampleLimit = 400, AudioDepthLimit = 2400, CallFailureLimit = 640,
       LatestDiagnosticLimit = 1800, PeriodicLimit = 360, PeriodicLength = 600,
       AudioWindowLimit = 600, AudioEventLimit = 256, AudioLineLimit = 400,
       JapaneseLimit = 60000, WidthHistoryLimit = 3, WidthArchiveLength = 24000, CheckpointBytes = 768 * 1024, ReportBytes = 1024 * 1024 };

// The first record is placed atomically before starting UIKit or the game thread.
enum { ColosseumJournalRows = 64, ColosseumJournalRowBytes = 704,
       ColosseumJournalBytes = (ColosseumJournalRows + 1) * ColosseumJournalRowBytes };
static pthread_mutex_t colosseumJournalLock = PTHREAD_MUTEX_INITIALIZER;
static int colosseumJournalFd = -1;
static unsigned colosseumJournalRows;
static uint64_t colosseumJournalStartMs;

static uint64_t bootJournalMilliseconds(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return 0;
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

void OrreWriteColosseumBootStage(const char *stage) {
    if (!stage) return;
    pthread_mutex_lock(&colosseumJournalLock);
    if (colosseumJournalFd >= 0 && colosseumJournalRows < ColosseumJournalRows) {
        const uint64_t now = bootJournalMilliseconds();
        const uint64_t elapsed = now >= colosseumJournalStartMs ? now - colosseumJournalStartMs : 0;
        char line[ColosseumJournalRowBytes];
        const int length = snprintf(line, sizeof line, "%llu.%03llu %s\n",
            (unsigned long long)(elapsed / 1000), (unsigned long long)(elapsed % 1000), stage);
        if (length > 0 && (size_t)length < sizeof line) {
            ssize_t written;
            do { written = write(colosseumJournalFd, line, (size_t)length); } while (written < 0 && errno == EINTR);
            // Stop at a partial line so a later checkpoint cannot merge with it.
            colosseumJournalRows = written == length ? colosseumJournalRows + 1 : ColosseumJournalRows;
        }
    }
    pthread_mutex_unlock(&colosseumJournalLock);
}

void OrreFinishColosseumBootJournal(void) {
    pthread_mutex_lock(&colosseumJournalLock);
    if (colosseumJournalFd >= 0) {
        close(colosseumJournalFd);
        colosseumJournalFd = -1;
    }
    pthread_mutex_unlock(&colosseumJournalLock);
}

void OrreScheduleBootProgress(dispatch_queue_t queue, void (^checkpoint)(NSUInteger)) {
    const dispatch_time_t start = dispatch_time(DISPATCH_TIME_NOW, 0);
    for (NSUInteger i = 0; i < sizeof OrreBootReportSeconds / sizeof OrreBootReportSeconds[0]; ++i) {
        NSUInteger seconds = OrreBootReportSeconds[i];
        if (seconds < 15) continue;
        dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
        // dispatch_afterの待ち時間に比例する許容遅延を、90秒時点へ持ち込まない。
        dispatch_source_set_timer(timer, dispatch_time(start, seconds * NSEC_PER_SEC),
                                  DISPATCH_TIME_FOREVER, 100 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(timer, ^{
            dispatch_source_cancel(timer);
            checkpoint(seconds);
        });
        dispatch_activate(timer);
    }
}

BOOL OrrePrepareReportDirectory(NSURL *directory) {
    return [NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:YES
                                                  attributes:nil error:NULL] &&
        [directory setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:NULL];
}

NSData *OrreBootReportThumbnail(CGImageRef source) {
    const size_t sourceWidth = CGImageGetWidth(source), sourceHeight = CGImageGetHeight(source);
    const size_t longest = MAX(sourceWidth, sourceHeight);
    if (!sourceWidth || !sourceHeight || longest > 2048) return nil;
    const size_t width = (160 * sourceWidth + longest - 1) / longest;
    const size_t height = (160 * sourceHeight + longest - 1) / longest;
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGContextRef canvas = rgb ? CGBitmapContextCreate(NULL, width, height, 8, width * 4, rgb, kCGImageAlphaNoneSkipLast) : NULL;
    if (rgb) CGColorSpaceRelease(rgb);
    if (!canvas) return nil;
    CGContextDrawImage(canvas, CGRectMake(0, 0, width, height), source);
    CGImageRef image = CGBitmapContextCreateImage(canvas);
    CGContextRelease(canvas);
    if (!image) return nil;
    NSMutableData *bytes = [NSMutableData data];
    CGImageDestinationRef destination = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)bytes, CFSTR("public.jpeg"), 1, NULL);
    BOOL complete = NO;
    if (destination) {
        CGImageDestinationAddImage(destination, image, (__bridge CFDictionaryRef)@{(__bridge NSString *)kCGImageDestinationLossyCompressionQuality:@0.72});
        complete = CGImageDestinationFinalize(destination);
        CFRelease(destination);
    }
    CGImageRelease(image);
    return complete && bytes.length <= JPEGBytes ? bytes : nil;
}

static NSString *LastPhase(NSString *text) {
    for (NSString *line in [[text componentsSeparatedByString:@"\n"] reverseObjectEnumerator]) {
        NSRange separator = [line rangeOfString:@"\t"];
        if (separator.location != NSNotFound && ![line hasPrefix:@"経過秒"])
            return [line substringFromIndex:NSMaxRange(separator)];
    }
    return nil;
}

static NSString *WidthDetails(NSString *summary) {
    if (![summary isKindOfClass:NSString.class] || summary.length > JapaneseLimit) return nil;
    const NSRange width = [summary rangeOfString:@"\n実測行幅"];
    if (width.location == NSNotFound) return nil;
    NSMutableString *kept = [NSMutableString string];
    for (NSString *line in [[summary substringFromIndex:width.location + 1] componentsSeparatedByString:@"\n"]) {
        if ([line containsString:@"で英語に戻したID"] || [line hasPrefix:@"自前パックで"] || [line hasPrefix:@"訳文なしのID"]) break;
        if (kept.length + line.length + 32 > WidthArchiveLength) {
            [kept appendString:@"（以降の幅記録は省略）\n"];
            break;
        }
        [kept appendFormat:@"%@\n", line];
    }
    return kept.length ? kept : nil;
}

static NSString *CallFailure(NSDictionary *run) {
    id message = run[@"callFailure"];
    return [message isKindOfClass:NSString.class] && [message length] <= CallFailureLimit ? message : nil;
}

static NSString *LatestDiagnostics(NSDictionary *run) {
    id sample = run[@"latestDiagnostics"];
    return [sample isKindOfClass:NSString.class] && [sample length] <= LatestDiagnosticLimit ? sample : nil;
}

static NSString *MetalWait(NSDictionary *run) {
    id wait = run[@"metalWait"];
    return [wait isKindOfClass:NSString.class] && [wait length] <= SampleLimit ? wait : nil;
}

static NSString *AudioWindows(NSDictionary *run) {
    NSArray *events = run[@"audioEvents"], *windows = run[@"audioWindows"];
    if (![events isKindOfClass:NSArray.class] || events.count > AudioEventLimit ||
        ![windows isKindOfClass:NSArray.class] || windows.count > AudioWindowLimit || !events.count) return nil;
    NSMutableString *text = [NSMutableString stringWithFormat:
        @"\n音のタイムラインと技・補充無音の前後2秒（省略されたイベント %@件）\n", run[@"audioEventsDropped"] ?: @0];
    for (NSDictionary *event in events) {
        if (![event isKindOfClass:NSDictionary.class]) continue;
        double first = [event[@"first"] doubleValue], last = [event[@"last"] doubleValue];
        NSString *label = event[@"label"];
        if (![label isKindOfClass:NSString.class] || label.length > AudioLineLimit) continue;
        [text appendFormat:@"%.3f秒 %@", first, label];
        if (last > first) [text appendFormat:@"（最終 %.3f秒）", last];
        [text appendString:@"\n"];
        if (event[@"includeWindows"] && ![event[@"includeWindows"] boolValue]) continue;
        double earliest = NSNotFound, covered = 0;
        for (NSDictionary *window in windows) {
            if (![window isKindOfClass:NSDictionary.class]) continue;
            double start = [window[@"start"] doubleValue], end = [window[@"end"] doubleValue];
            if (end <= first - 2 || start >= last + 2) continue;
            NSString *line = window[@"summary"];
            if (![line isKindOfClass:NSString.class] || line.length > AudioLineLimit) continue;
            earliest = MIN(earliest, start);
            covered = MAX(covered, end);
            [text appendFormat:@"  %.3f–%.3f秒 %@\n", start, end, line];
        }
        if (!covered) [text appendString:@"  この区間の計測なし\n"];
        else {
            if (earliest > first - 2) [text appendString:@"  イベント前2秒分の一部は記録なし\n"];
            if (covered < last + 2) [text appendString:@"  イベント後2秒分の一部は未計測\n"];
        }
    }
    return text;
}

static NSString *ReportText(NSDictionary *run) {
    NSString *text = run[@"text"];
    NSString *failure = CallFailure(run);
    NSString *metalWait = MetalWait(run);
    if (metalWait) text = [text stringByAppendingFormat:@"\n最終Metal待ちの事前記録　%@\n", metalWait];
    NSString *heartbeat = run[@"heartbeat"];
    if ([heartbeat isKindOfClass:NSString.class] && heartbeat.length <= SampleLimit)
        text = [text stringByAppendingFormat:@"\n最終稼働確認 %@\n", heartbeat];
    NSString *latest = LatestDiagnostics(run);
    if (latest)
        text = [text stringByAppendingFormat:@"\n最新の音声・負荷計測\n%@\n", latest];
    NSString *resume = run[@"resumeResult"], *resumeTiming = run[@"resumeTiming"];
    if ([resume isKindOfClass:NSString.class] && resume.length <= SampleLimit)
        text = [text stringByAppendingFormat:@"\nその場セーブ照合｜%@\n", resume];
    if ([resumeTiming isKindOfClass:NSString.class] && resumeTiming.length <= SampleLimit)
        text = [text stringByAppendingFormat:@"その場セーブ時間｜%@\n", resumeTiming];
    for (NSString *key in @[@"resumeTrace", @"trainerTrace", @"qualityTrace"]) {
        NSArray *trace = run[key];
        if (![trace isKindOfClass:NSArray.class] || trace.count > 40 || !trace.count) continue;
        for (id line in trace)
            if ([line isKindOfClass:NSString.class] && [line length] <= 512)
                text = [text stringByAppendingFormat:@"%@\n", line];
    }
    NSArray *qualityTable = run[@"qualityTable"];
    if ([qualityTable isKindOfClass:NSArray.class] && qualityTable.count == 5) {
        text = [text stringByAppendingString:@"\n画質の組み合わせ表（軽量化オン・異方性4x）\n"];
        for (id row in qualityTable)
            if ([row isKindOfClass:NSString.class] && [row length] <= 480)
                text = [text stringByAppendingFormat:@"%@\n", row];
    }
    NSArray *periodic = run[@"periodic"];
    if ([periodic isKindOfClass:NSArray.class] && periodic.count <= PeriodicLimit && periodic.count) {
        NSMutableArray<NSString *> *valid = [NSMutableArray array];
        for (id sample in periodic)
            if ([sample isKindOfClass:NSString.class] && [sample length] <= PeriodicLength + 32)
                [valid addObject:sample];
        text = [text stringByAppendingFormat:@"\n直近の毎秒計測（以前の行を除いた数 %@）\n%@\n",
                run[@"periodicRemoved"] ?: @0, [valid componentsJoinedByString:@"\n"]];
    }
    NSString *depth = run[@"audioDepth"];
    if ([depth isKindOfClass:NSString.class] && depth.length <= AudioDepthLimit)
        text = [text stringByAppendingFormat:@"\n音声キューの全実行集計\n%@\n", depth];
    NSString *windows = AudioWindows(run);
    if (windows) text = [text stringByAppendingString:windows];
    NSArray *mixJumps = run[@"mixJumps"];
    NSUInteger omitted = [run[@"mixJumpsOmitted"] unsignedIntegerValue];
    if ([mixJumps isKindOfClass:NSArray.class] && mixJumps.count <= 16 && (mixJumps.count || omitted)) {
        text = [text stringByAppendingFormat:@"\nMusyXの跳び（上限外・古い記録 %lu件）\n", (unsigned long)omitted];
        for (id row in mixJumps)
            if ([row isKindOfClass:NSString.class] && [row length] <= 8500)
                text = [text stringByAppendingFormat:@"%@\n", row];
    }
    NSString *japanese = run[@"japanese"];
    if ([japanese isKindOfClass:NSString.class] && japanese.length <= JapaneseLimit)
        text = [text stringByAppendingFormat:@"\n日本語表示診断\n%@\n", japanese];
    NSArray *widthHistory = run[@"widthHistory"];
    if ([widthHistory isKindOfClass:NSArray.class] && widthHistory.count <= WidthHistoryLimit) {
        for (id item in widthHistory) {
            if (![item isKindOfClass:NSString.class] || [item length] > WidthArchiveLength + 128) continue;
            text = [text stringByAppendingFormat:@"\n過去の行幅診断\n%@", item];
        }
    }
    return failure && ![text containsString:failure] ?
        [text stringByAppendingFormat:@"\n%@\n", failure] : text;
}

static NSString *EscapeHTML(NSString *value) {
    value = [value stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"];
    value = [value stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"];
    return [value stringByReplacingOccurrencesOfString:@">" withString:@"&gt;"];
}

@implementation OrreBootLog {
    NSURL *_url;
    NSMutableDictionary *_run;
    NSMutableString *_attempt;
    NSMutableArray *_frames;
    NSTimeInterval _startedAt;
    NSString *_startupStage;
    NSString *_audioStage;
}

- (instancetype)initWithURL:(NSURL *)url {
    if ((self = [super init])) _url = url;
    return self;
}

- (NSURL *)colosseumJournalURL {
    return [[_url URLByDeletingLastPathComponent] URLByAppendingPathComponent:@"orre-gc6e01-startup-v1.log"];
}

- (BOOL)beginColosseumBootJournalForBuild:(NSString *)build {
    NSURL *url = self.colosseumJournalURL;
    NSString *initial = [NSString stringWithFormat:@"GC6E01 起動記録 ／ build %@ ／ %@\n0.000 起動操作を受理\n", build, NSDate.date];
    NSData *header = [initial dataUsingEncoding:NSUTF8StringEncoding];
    pthread_mutex_lock(&colosseumJournalLock);
    BOOL opened = NO;
    if (colosseumJournalFd < 0 && header.length < ColosseumJournalRowBytes &&
        [header writeToURL:url options:NSDataWritingAtomic error:NULL]) {
        colosseumJournalFd = open(url.fileSystemRepresentation, O_WRONLY | O_APPEND | O_CLOEXEC);
        if (colosseumJournalFd >= 0) {
            colosseumJournalStartMs = bootJournalMilliseconds();
            colosseumJournalRows = 0;
            opened = YES;
        }
    }
    pthread_mutex_unlock(&colosseumJournalLock);
    return opened;
}

- (NSString *)colosseumJournal {
    NSURL *url = self.colosseumJournalURL;
    NSNumber *size = nil;
    if (![url getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] ||
        !size.unsignedLongLongValue || size.unsignedLongLongValue > ColosseumJournalBytes) return nil;
    NSData *data = [NSData dataWithContentsOfURL:url];
    if (!data.length || data.length > ColosseumJournalBytes) return nil;
    const unsigned char *bytes = data.bytes;
    NSUInteger length = data.length;
    while (length && bytes[length - 1] != '\n') --length;
    NSString *text = [[NSString alloc] initWithBytes:bytes length:length encoding:NSUTF8StringEncoding];
    return [text hasPrefix:@"GC6E01 起動記録"] ? text : nil;
}

- (NSString *)reportTextIncludingColosseumJournal:(NSDictionary *)run {
    NSString *text = ReportText(run), *journal = self.colosseumJournal;
    if (!journal) return text;
    return text ? [text stringByAppendingFormat:@"\n%@", journal] : journal;
}

- (NSDictionary *)storedRun {
    NSNumber *size = nil;
    if (![_url getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] ||
        size.unsignedLongLongValue > CheckpointBytes) return nil;
    NSData *data = [NSData dataWithContentsOfURL:_url];
    if (!data.length || data.length > CheckpointBytes) return nil;
    NSDictionary *run = [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:NULL];
    if (![run isKindOfClass:NSDictionary.class] || ![run[@"id"] isKindOfClass:NSString.class] ||
        ![run[@"text"] isKindOfClass:NSString.class] || ![run[@"frames"] isKindOfClass:NSArray.class]) return nil;
    return run;
}

- (BOOL)persist:(NSDictionary *)run {
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:run format:NSPropertyListBinaryFormat_v1_0
                                                             options:0 error:NULL];
    return data.length && data.length <= CheckpointBytes && [data writeToURL:_url options:NSDataWritingAtomic error:NULL];
}

- (BOOL)beginWithVersion:(NSString *)version build:(NSString *)build {
    return [self beginWithVersion:version build:build pins:@"未記録" macCoverage:@"未記録"];
}

- (BOOL)beginWithVersion:(NSString *)version build:(NSString *)build pins:(NSString *)pins macCoverage:(NSString *)coverage {
    @synchronized (self) {
        NSDictionary *previous = self.storedRun;
        NSString *previousPhase = previous[@"stage"] ?: LastPhase(previous[@"text"]);
        NSString *identifier = NSUUID.UUID.UUIDString;
        NSMutableArray<NSString *> *history = [NSMutableArray array];
        NSMutableString *attempt = [NSMutableString stringWithFormat:
            @"Orre 原作起動報告\n版 %@ / build %@\n実行ID %@\n固定版 %@\nMac試験 %@\n",
            version, build, identifier, pins, coverage];
        if (previous) {
            NSString *last = CallFailure(previous) ?: LastPhase(previous[@"text"]);
            NSString *summary = [NSString stringWithFormat:
                @"前回 build %@ / 実行ID %@ / 状態 %@ / %.3f秒\n前回の起動段階 %@\n前回の音声段階 %@\n前回の最終記録 %@\n",
                previous[@"build"], previous[@"id"], previous[@"state"], [previous[@"elapsed"] doubleValue],
                previousPhase ?: @"初期化前", previous[@"audio"] ?: @"初期化前",
                last ?: @"初期化前"];
            NSString *metalWait = MetalWait(previous);
            if (metalWait)
                summary = [summary stringByAppendingFormat:@"前回の最終Metal待ちの事前記録　%@\n", metalWait];
            if ([previous[@"continuouslyAdvancingAt90"] boolValue])
                summary = [summary stringByAppendingString:@"前回の90秒判定　映像の更新を確認\n"];
            NSArray *gameplay = previous[@"gameplay"];
            if ([gameplay isKindOfClass:NSArray.class] && gameplay.count <= GameplayLimit) {
                for (id checkpoint in gameplay)
                    if ([checkpoint isKindOfClass:NSString.class] && [checkpoint length] <= 120)
                        summary = [summary stringByAppendingFormat:@"前回の確認　%@\n", checkpoint];
            }
            NSString *const samples[][2] = {
                {@"memoryTransition", @"前回の3D移行前のメモリー"},
                {@"memoryGameplay", @"前回の移動入力到達時のメモリー"},
                {@"memoryLatest", @"前回の最終メモリー計測"},
                {@"memoryWarning", @"前回のiOSメモリー警告"},
                {@"timingSample", @"前回の動作時間計測"},
                {@"heartbeat", @"前回の最終稼働確認"},
                {@"resumeResult", @"前回のその場セーブ照合"},
                {@"resumeTiming", @"前回のその場セーブ時間"},
            };
            for (NSUInteger i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
                id sample = previous[samples[i][0]];
                if ([sample isKindOfClass:NSString.class] && [sample length] <= SampleLimit + 32)
                    summary = [summary stringByAppendingFormat:@"%@　%@\n", samples[i][1], sample];
            }
            NSString *depth = previous[@"audioDepth"];
            if ([depth isKindOfClass:NSString.class] && depth.length <= AudioDepthLimit)
                summary = [summary stringByAppendingFormat:@"前回の音声キュー集計　%@\n", depth];
            NSString *japanese = previous[@"japanese"];
            if ([japanese isKindOfClass:NSString.class] && japanese.length <= JapaneseLimit) {
                for (NSString *line in [japanese componentsSeparatedByString:@"\n"]) {
                    if (line.length <= SampleLimit && ([line hasPrefix:@"最後に描画した正式文"] || [line hasPrefix:@"GXXJ01 字形"] ||
                        [line hasPrefix:@"GC6J01 字形"] ||
                        [line hasPrefix:@"日本語差し替え"] || [line hasPrefix:@"理由別 "]))
                        summary = [summary stringByAppendingFormat:@"前回の日本語表示診断　%@\n", line];
                }
            }
            NSString *latest = LatestDiagnostics(previous);
            if (latest)
                summary = [summary stringByAppendingFormat:@"前回の最新の音声・負荷計測　%@\n", latest];
            [history addObject:summary];
            if ([previous[@"history"] isKindOfClass:NSArray.class]) {
                for (id item in previous[@"history"]) {
                    if (history.count == HistoryLimit) break;
                    if ([item isKindOfClass:NSString.class] && [item length] <= 6400) [history addObject:item];
                }
            }
            [attempt appendString:[history componentsJoinedByString:@"\n"]];
        }
        NSMutableArray *widthHistory = [NSMutableArray array];
        NSString *details = WidthDetails(previous[@"japanese"]);
        if (details)
            [widthHistory addObject:[NSString stringWithFormat:@"build %@ ／ 実行ID %@ ／ %.1f秒\n%@",
                previous[@"build"], previous[@"id"], [previous[@"elapsed"] doubleValue], details]];
        id olderWidths = previous[@"widthHistory"];
        if ([olderWidths isKindOfClass:NSArray.class]) {
            for (id item in olderWidths) {
                if (widthHistory.count == WidthHistoryLimit) break;
                if ([item isKindOfClass:NSString.class] && [item length] <= WidthArchiveLength + 128)
                    [widthHistory addObject:item];
            }
        }
        [attempt appendString:@"経過秒\t起動段階\n"];
        NSMutableArray *frames = [NSMutableArray array];
        NSMutableDictionary *run = [@{@"id":identifier, @"build":build, @"state":@"実行中",
            @"elapsed":@0, @"text":attempt, @"frames":frames, @"history":history, @"widthHistory":widthHistory} mutableCopy];
        if (![self persist:run]) return NO;
        _startedAt = NSProcessInfo.processInfo.systemUptime;
        _startupStage = nil;
        _audioStage = nil;
        _attempt = attempt;
        _frames = frames;
        _run = run;
        return YES;
    }
}

- (BOOL)hasUnfinishedRunForBuild:(NSString *)build {
    @synchronized (self) {
        NSDictionary *run = self.storedRun;
        return [run[@"build"] isEqual:build] &&
            ([run[@"state"] isEqual:@"実行中"] ||
             ([run[@"state"] isEqual:@"中断"] && ![run[@"continuouslyAdvancingAt90"] boolValue]));
    }
}

- (BOOL)checkpoint {
    if (!_run) return NO;
    _run[@"elapsed"] = @(NSProcessInfo.processInfo.systemUptime - _startedAt);
    return [self persist:_run];
}

- (void)finishWithState:(NSString *)state {
    @synchronized (self) {
        if (!_run) return;
        _run[@"state"] = state;
        [self appendPhase:[@"実行状態 " stringByAppendingString:state]];
    }
}

- (void)appendPhase:(NSString *)phase persist:(BOOL)persist {
    if (!_attempt || !phase.length) return;
    if (phase.length > 1800) phase = [phase substringWithRange:[phase rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, 1799)]];
    NSTimeInterval elapsed = NSProcessInfo.processInfo.systemUptime - _startedAt;
    if (_attempt.length + phase.length + 32 <= TextLimit)
        [_attempt appendFormat:@"%.3f\t%@\n", elapsed, phase];
    NSString *traceKey = [phase hasPrefix:@"その場セーブ早送り｜"] ? @"resumeTrace" :
        [phase hasPrefix:@"戦闘文の描画名｜"] ? @"trainerTrace" :
        [phase hasPrefix:@"画質試作｜"] ? @"qualityTrace" : nil;
    if (traceKey && phase.length <= 480) {
        NSMutableArray *trace = [_run[traceKey] mutableCopy] ?: [NSMutableArray array];
        if (trace.count == 40) [trace removeObjectAtIndex:0];
        [trace addObject:[NSString stringWithFormat:@"%.3f秒 %@", elapsed, phase]];
        _run[traceKey] = trace;
    }
    // 空き容量が足りない場合も前回の完全なチェックポイントが残る。
    if (persist) [self checkpoint];
}

- (void)appendPhase:(NSString *)phase {
    [self appendPhase:phase persist:YES];
}

- (void)recordPeriodicSample:(NSString *)sample audioDepth:(NSString *)audioDepth {
    @synchronized (self) {
        if (!_run || !sample.length || sample.length > PeriodicLength) return;
        NSMutableArray *rows = _run[@"periodic"];
        if (!rows) _run[@"periodic"] = rows = [NSMutableArray array];
        if (rows.count == PeriodicLimit) {
            [rows removeObjectAtIndex:0];
            _run[@"periodicRemoved"] = @([_run[@"periodicRemoved"] unsignedLongLongValue] + 1);
        }
        [rows addObject:sample];
        if (audioDepth.length && audioDepth.length <= AudioDepthLimit) _run[@"audioDepth"] = audioDepth;
        // The periodic writer commits this along with the full diagnostic snapshot.
    }
}

- (void)recordAudioWindowFrom:(NSTimeInterval)start to:(NSTimeInterval)end summary:(NSString *)summary
                       events:(NSArray<NSDictionary *> *)events dropped:(NSUInteger)dropped {
    @synchronized (self) {
        if (!_run || end < start || !summary.length || summary.length > AudioLineLimit) return;
        NSMutableArray *windows = _run[@"audioWindows"];
        if (!windows) _run[@"audioWindows"] = windows = [NSMutableArray array];
        if (windows.count == AudioWindowLimit) [windows removeObjectAtIndex:0];
        [windows addObject:@{@"start":@(start), @"end":@(end), @"summary":summary}];

        NSMutableArray *markers = _run[@"audioEvents"];
        if (!markers) _run[@"audioEvents"] = markers = [NSMutableArray array];
        [markers addObjectsFromArray:events];
        if (markers.count > AudioEventLimit) {
            NSUInteger overflow = markers.count - AudioEventLimit;
            [markers removeObjectsInRange:NSMakeRange(0, overflow)];
            dropped += overflow;
        }
        if (dropped) _run[@"audioEventsDropped"] = @([_run[@"audioEventsDropped"] unsignedIntegerValue] + dropped);
        // The periodic report checkpoints this data together with the frame and audio totals.
    }
}

- (void)recordHeartbeat:(NSString *)summary {
    @synchronized (self) {
        if (![_run[@"state"] isEqualToString:@"実行中"] || !summary.length || summary.length > SampleLimit - 32) return;
        _run[@"heartbeat"] = [NSString stringWithFormat:@"%.3f秒 %@", NSProcessInfo.processInfo.systemUptime - _startedAt, summary];
        [self checkpoint];
    }
}

- (void)recordMixJumps:(NSArray<NSString *> *)rows omitted:(NSUInteger)omitted {
    @synchronized (self) {
        if (!_run || (!rows.count && !omitted)) return;
        NSMutableArray *events = _run[@"mixJumps"];
        if (!events) _run[@"mixJumps"] = events = [NSMutableArray array];
        for (NSString *row in rows) {
            if (row.length > 8500) { ++omitted; continue; }
            if (events.count == 16) {
                [events removeObjectAtIndex:0];
                ++omitted;
            }
            [events addObject:row];
        }
        _run[@"mixJumpsOmitted"] = @([_run[@"mixJumpsOmitted"] unsignedIntegerValue] + omitted);
    }
}

- (void)recordResumeResult:(NSString *)result timing:(NSString *)timing {
    @synchronized (self) {
        if (!_run || !result.length || result.length > SampleLimit || timing.length > SampleLimit) return;
        _run[@"resumeResult"] = result;
        if (timing.length) _run[@"resumeTiming"] = timing;
        [self checkpoint];
    }
}

- (NSURL *)officialHistoryDirectory {
    return [[_url URLByDeletingLastPathComponent] URLByAppendingPathComponent:@"GXXJ01-runs" isDirectory:YES];
}

- (void)recordOfficialJapaneseSummary:(NSString *)summary {
    @synchronized (self) {
        if (!_run || !summary.length || summary.length > JapaneseLimit || [_run[@"official"] isEqual:summary]) return;
        NSURL *directory = [self officialHistoryDirectory];
        if (!OrrePrepareReportDirectory(directory)) return;
        NSString *entry = [NSString stringWithFormat:@"build %@ ／ 実行ID %@\n%@\n",
                           _run[@"build"], _run[@"id"], summary];
        NSURL *file = [directory URLByAppendingPathComponent:[_run[@"id"] stringByAppendingString:@".txt"]];
        if ([entry writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:NULL])
            _run[@"official"] = summary;
    }
}

- (BOOL)writeOfficialHistoryToURL:(NSURL *)url {
    @synchronized (self) {
        NSFileManager *fm = NSFileManager.defaultManager;
        NSArray<NSURL *> *files = [fm contentsOfDirectoryAtURL:[self officialHistoryDirectory]
            includingPropertiesForKeys:@[NSURLFileSizeKey, NSURLIsRegularFileKey]
            options:NSDirectoryEnumerationSkipsHiddenFiles error:NULL];
        if (!files.count || ![fm createFileAtPath:url.path contents:nil attributes:nil]) return NO;
        NSFileHandle *stream = [NSFileHandle fileHandleForWritingToURL:url error:NULL];
        BOOL wrote = NO;
        for (NSURL *source in files) {
            if (![source.pathExtension isEqual:@"txt"] ||
                ![[NSUUID alloc] initWithUUIDString:source.lastPathComponent.stringByDeletingPathExtension]) continue;
            NSNumber *size = nil, *regular = nil;
            if (![source getResourceValue:&regular forKey:NSURLIsRegularFileKey error:NULL] || !regular.boolValue ||
                ![source getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] || size.unsignedLongLongValue > JapaneseLimit * 4 + 256)
                continue;
            NSData *entry = [NSData dataWithContentsOfURL:source];
            if (!entry.length || ![stream writeData:entry error:NULL]) { wrote = NO; break; }
            if (![stream writeData:[NSData dataWithBytes:"\n" length:1] error:NULL]) { wrote = NO; break; }
            wrote = YES;
        }
        [stream closeFile];
        if (!wrote) [fm removeItemAtURL:url error:NULL];
        return wrote;
    }
}

- (void)recordJapaneseSummary:(NSString *)summary {
    @synchronized (self) {
        if (!_run || !summary.length || summary.length > JapaneseLimit ||
            [_run[@"japanese"] isEqualToString:summary]) return;
        _run[@"japanese"] = summary;
        [self checkpoint];
    }
}

- (void)recordPhase:(NSString *)phase {
    @synchronized (self) { [self appendPhase:phase]; }
}

- (void)recordCallFailure:(NSString *)message {
    @synchronized (self) {
        if (!_run || _run[@"callFailure"] || !message.length || message.length > CallFailureLimit) return;
        _run[@"callFailure"] = message;
        [self appendPhase:message];
    }
}

- (void)recordMetalWaitAtStage:(NSUInteger)stage thread:(NSString *)thread function:(NSString *)function {
    @synchronized (self) {
        if (!_run || !thread.length || !function.length) return;
        NSString *wait = [NSString stringWithFormat:@"段階 %lu ／ スレッド %@ ／ 関数 %@",
                          (unsigned long)stage, thread, function];
        if (wait.length > SampleLimit || [_run[@"metalWait"] isEqualToString:wait]) return;
        _run[@"metalWait"] = wait;
        [self checkpoint];
    }
}

- (void)recordVideoSummary:(NSString *)summary {
    @synchronized (self) {
        if (_attempt.length + summary.length < VideoTextLimit) [self appendPhase:summary];
    }
}

- (void)recordQualityTable:(NSArray<NSString *> *)rows {
    @synchronized (self) {
        if (!_run || rows.count != 5) return;
        _run[@"qualityTable"] = [rows copy];
        [self checkpoint];
    }
}

- (void)recordVideoSummaries:(NSArray<NSString *> *)summaries {
    [self recordVideoSummaries:summaries audio:nil timing:nil];
}

- (void)recordVideoSummaries:(NSArray<NSString *> *)summaries audio:(NSString *)audio timing:(NSString *)timing {
    @synchronized (self) {
        if (!_run || !summaries.count) return;
        for (NSString *summary in summaries)
            if (_attempt.length + summary.length + 32 < VideoTextLimit)
                [self appendPhase:summary persist:NO];
        if ((audio.length || timing.length) && audio.length + timing.length + 32 <= LatestDiagnosticLimit)
            _run[@"latestDiagnostics"] = [NSString stringWithFormat:@"%.3f秒\t%@%@%@",
                NSProcessInfo.processInfo.systemUptime - _startedAt, audio ?: @"",
                audio.length && timing.length ? @"\n" : @"", timing ?: @""];
        [self checkpoint];
    }
}

- (void)recordMemorySummary:(NSString *)summary kind:(OrreBootMemorySampleKind)kind {
    @synchronized (self) {
        if (!_run || !summary.length || summary.length > SampleLimit) return;
        NSString *sample = [NSString stringWithFormat:@"%.3f秒　%@", NSProcessInfo.processInfo.systemUptime - _startedAt, summary];
        _run[@"memoryLatest"] = sample;
        if (kind == OrreBootMemoryTransition) _run[@"memoryTransition"] = sample;
        if (kind == OrreBootMemoryGameplay) _run[@"memoryGameplay"] = sample;
        if (kind == OrreBootMemoryWarning) _run[@"memoryWarning"] = sample;
        // 定期計測は直後の映像診断と同じ書き込みにまとめる。
        if (kind != OrreBootMemoryPeriodic || _attempt.length + summary.length + 32 < VideoTextLimit)
            [self appendPhase:summary persist:kind != OrreBootMemoryPeriodic];
    }
}

- (void)recordTimingSummary:(NSString *)summary {
    @synchronized (self) {
        if (!_run || !summary.length || summary.length > SampleLimit) return;
        _run[@"timingSample"] = [NSString stringWithFormat:@"%.3f秒　%@", NSProcessInfo.processInfo.systemUptime - _startedAt, summary];
        [self appendPhase:summary];
    }
}

- (void)recordStartupStage:(NSString *)stage {
    @synchronized (self) {
        _startupStage = [stage copy];
        _run[@"stage"] = stage;
        [self appendPhase:stage];
    }
}

- (void)recordAudioStage:(NSString *)stage {
    @synchronized (self) {
        _audioStage = [stage copy];
        _run[@"audio"] = stage;
        [self appendPhase:stage];
    }
}

- (void)recordGameplayCheckpoint:(NSString *)stage {
    @synchronized (self) {
        if (!_run || !stage.length || stage.length > 120) return;
        NSMutableArray *checkpoints = _run[@"gameplay"];
        if (!checkpoints) _run[@"gameplay"] = checkpoints = [NSMutableArray array];
        if (checkpoints.count >= GameplayLimit || [checkpoints containsObject:stage]) return;
        [checkpoints addObject:stage];
        [self appendPhase:stage];
    }
}

- (void)recordProgressAt:(NSUInteger)seconds video:(NSString *)video continuouslyAdvancing:(BOOL)advancing {
    @synchronized (self) {
        if (seconds == 90 && advancing) _run[@"continuouslyAdvancingAt90"] = @YES;
        [self appendPhase:[NSString stringWithFormat:@"%lu秒時点｜進行 %@｜音声 %@｜映像 %@",
            (unsigned long)seconds, _startupStage ?: @"開始準備中", _audioStage ?: @"初期化前", video]];
    }
}

- (void)recordFrameAt:(NSUInteger)seconds summary:(NSString *)summary jpeg:(NSData *)image {
    @synchronized (self) {
        if (!_run || _frames.count >= FrameLimit) return;
        for (NSDictionary *frame in _frames)
            if ([frame[@"at"] unsignedIntegerValue] == seconds) return;
        NSMutableDictionary *frame = [@{@"at":@(seconds), @"elapsed":@(NSProcessInfo.processInfo.systemUptime - _startedAt),
            @"summary":summary} mutableCopy];
        if (image.length >= 4 && image.length <= JPEGBytes) {
            const unsigned char *bytes = image.bytes;
            if (bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[image.length - 2] == 0xff && bytes[image.length - 1] == 0xd9)
                frame[@"jpeg"] = [image copy];
        }
        [_frames addObject:frame];
        if (![self checkpoint]) [_frames removeLastObject];
    }
}

- (NSString *)text {
    @synchronized (self) { return [self reportTextIncludingColosseumJournal:self.storedRun]; }
}

- (NSString *)lastPhase {
    @synchronized (self) {
        NSDictionary *run = self.storedRun;
        return CallFailure(run) ?: LastPhase(run[@"text"]);
    }
}

- (BOOL)writeSnapshotToURL:(NSURL *)url error:(NSError **)error {
    @synchronized (self) {
        NSDictionary *run = self.storedRun;
        NSString *report = [self reportTextIncludingColosseumJournal:run];
        if (!report) return NO;
        NSMutableString *html = [NSMutableString stringWithString:
            @"<!doctype html><html lang=ja><meta charset=utf-8><meta name=viewport content=\"width=device-width, initial-scale=1\">"
             "<meta http-equiv=Content-Security-Policy content=\"default-src 'none'; img-src data:\">"
             "<title>Orre 原作起動報告</title><h1>Orre 原作起動報告</h1>"];
        NSString *state = !_run && [run[@"state"] isEqual:@"実行中"] ? @"前回の実行が中断" : run[@"state"];
        double elapsed = [run[@"elapsed"] doubleValue];
        [html appendFormat:@"<p>実行状態 %@・経過 %.3f秒</p><h2>ゲームの映像</h2>", EscapeHTML(state ?: @"独立した起動記録を回収"), elapsed];
        for (NSUInteger i = 0; i < sizeof OrreBootReportSeconds / sizeof OrreBootReportSeconds[0]; ++i) {
            NSUInteger seconds = OrreBootReportSeconds[i];
            NSDictionary *frame = nil;
            for (NSDictionary *item in run[@"frames"])
                if ([item[@"at"] unsignedIntegerValue] == seconds) { frame = item; break; }
            if (!frame) {
                [html appendFormat:@"<p>%lu秒枠 %@</p>", (unsigned long)seconds, elapsed >= seconds ? @"画素なし" : @"未到達"];
                continue;
            }
            [html appendFormat:@"<figure><figcaption>%@秒枠（取得 %.3f秒） %@</figcaption>",
                frame[@"at"], [frame[@"elapsed"] doubleValue], EscapeHTML(frame[@"summary"])];
            NSData *image = frame[@"jpeg"];
            if (image) [html appendFormat:@"<img width=160 src=\"data:image/jpeg;base64,%@\" alt=\"ゲーム映像\">",
                [image base64EncodedStringWithOptions:0]];
            [html appendString:@"</figure>"];
        }
        [html appendFormat:@"<h2>起動段階と計測</h2><pre>%@</pre></html>", EscapeHTML(report)];
        NSData *data = [html dataUsingEncoding:NSUTF8StringEncoding];
        return data.length && data.length <= ReportBytes && [data writeToURL:url options:NSDataWritingAtomic error:error];
    }
}
@end
