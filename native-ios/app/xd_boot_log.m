#import "xd_boot_log.h"

@implementation OrreBootLog {
    NSURL *_url;
    NSMutableString *_attempt;
    NSTimeInterval _startedAt;
    NSString *_startupStage;
    NSString *_audioStage;
}

- (instancetype)initWithURL:(NSURL *)url {
    if ((self = [super init])) _url = url;
    return self;
}

- (void)beginWithVersion:(NSString *)version build:(NSString *)build {
    @synchronized (self) {
        _startedAt = NSProcessInfo.processInfo.systemUptime;
        _startupStage = nil;
        _audioStage = nil;
        _attempt = [NSMutableString stringWithFormat:@"Orre 原作起動ログ\n版 %@ / build %@\n経過秒\t起動段階\n", version, build];
        [_attempt writeToURL:_url atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    }
}

- (void)appendPhase:(NSString *)phase {
    if (!_attempt || phase.length == 0 || _attempt.length >= 131072) return;
    NSTimeInterval elapsed = NSProcessInfo.processInfo.systemUptime - _startedAt;
    [_attempt appendFormat:@"%.3f\t%@\n", elapsed, phase];
    // 次の処理がクラッシュしても、ここまでの履歴を読み直せるようにする。
    [_attempt writeToURL:_url atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}

- (void)recordPhase:(NSString *)phase {
    @synchronized (self) {
        [self appendPhase:phase];
    }
}

- (void)recordVideoSummary:(NSString *)summary {
    @synchronized (self) {
        // 長時間動作しても、異常と起動段階を書き込む余地を残す。
        if (_attempt.length + summary.length < 98304) [self appendPhase:summary];
    }
}

- (void)recordStartupStage:(NSString *)stage {
    @synchronized (self) {
        _startupStage = [stage copy];
        [self appendPhase:stage];
    }
}

- (void)recordAudioStage:(NSString *)stage {
    @synchronized (self) {
        _audioStage = [stage copy];
        [self appendPhase:stage];
    }
}

- (void)recordProgressAt:(NSUInteger)seconds video:(NSString *)video {
    @synchronized (self) {
        [self appendPhase:[NSString stringWithFormat:@"%lu秒時点｜進行 %@｜音声 %@｜映像 %@",
            (unsigned long)seconds, _startupStage ?: @"開始準備中", _audioStage ?: @"初期化前", video]];
    }
}

- (NSString *)text {
    @synchronized (self) {
        return [NSString stringWithContentsOfURL:_url encoding:NSUTF8StringEncoding error:NULL];
    }
}

- (NSString *)lastPhase {
    for (NSString *line in [[[self text] componentsSeparatedByString:@"\n"] reverseObjectEnumerator]) {
        NSRange separator = [line rangeOfString:@"\t"];
        if (separator.location != NSNotFound && ![line hasPrefix:@"経過秒"])
            return [line substringFromIndex:NSMaxRange(separator)];
    }
    return nil;
}

- (BOOL)writeSnapshotToURL:(NSURL *)url error:(NSError **)error {
    NSString *text = self.text;
    return [text writeToURL:url atomically:YES encoding:NSUTF8StringEncoding error:error];
}
@end
