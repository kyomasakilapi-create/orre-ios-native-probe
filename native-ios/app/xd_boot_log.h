#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <dispatch/dispatch.h>

NS_ASSUME_NONNULL_BEGIN

static const NSUInteger OrreBootReportSeconds[] = {0, 3, 8, 15, 30, 60, 90};

FOUNDATION_EXPORT void OrreScheduleBootProgress(dispatch_queue_t queue, void (^checkpoint)(NSUInteger));
FOUNDATION_EXPORT void OrreWriteColosseumBootStage(const char *stage);
FOUNDATION_EXPORT void OrreFinishColosseumBootJournal(void);
FOUNDATION_EXPORT BOOL OrrePrepareReportDirectory(NSURL *directory);
FOUNDATION_EXPORT NSData * _Nullable OrreBootReportThumbnail(CGImageRef source);

typedef NS_ENUM(NSUInteger, OrreBootMemorySampleKind) {
    OrreBootMemoryPeriodic,
    OrreBootMemoryLaunch,
    OrreBootMemoryTransition,
    OrreBootMemoryGameplay,
    OrreBootMemoryWarning,
};

@interface OrreBootLog : NSObject
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithURL:(NSURL *)url;
- (BOOL)beginWithVersion:(NSString *)version build:(NSString *)build;
- (BOOL)beginWithVersion:(NSString *)version build:(NSString *)build pins:(NSString *)pins macCoverage:(NSString *)coverage;
- (BOOL)beginColosseumBootJournalForBuild:(NSString *)build;
- (BOOL)hasUnfinishedRunForBuild:(NSString *)build;
- (void)finishWithState:(NSString *)state;
- (void)recordPeriodicSample:(NSString *)sample audioDepth:(nullable NSString *)audioDepth;
- (void)recordAudioWindowFrom:(NSTimeInterval)start to:(NSTimeInterval)end summary:(NSString *)summary
                       events:(NSArray<NSDictionary *> *)events dropped:(NSUInteger)dropped;
- (void)recordMixJumps:(NSArray<NSString *> *)rows omitted:(NSUInteger)omitted;
- (void)recordHeartbeat:(NSString *)summary;
- (void)recordOfficialJapaneseSummary:(NSString *)summary;
- (BOOL)writeOfficialHistoryToURL:(NSURL *)url;
- (void)recordJapaneseSummary:(NSString *)summary;
- (void)recordResumeResult:(NSString *)result timing:(nullable NSString *)timing;
- (void)recordPhase:(NSString *)phase;
- (void)recordQualityTable:(NSArray<NSString *> *)rows;
- (void)recordCallFailure:(NSString *)message;
- (void)recordMetalWaitAtStage:(NSUInteger)stage thread:(NSString *)thread function:(NSString *)function;
- (void)recordVideoSummary:(NSString *)summary;
- (void)recordVideoSummaries:(NSArray<NSString *> *)summaries;
- (void)recordVideoSummaries:(NSArray<NSString *> *)summaries
                      audio:(nullable NSString *)audio timing:(nullable NSString *)timing;
- (void)recordMemorySummary:(NSString *)summary kind:(OrreBootMemorySampleKind)kind;
- (void)recordTimingSummary:(NSString *)summary;
- (void)recordStartupStage:(NSString *)stage;
- (void)recordGameplayCheckpoint:(NSString *)stage;
- (void)recordAudioStage:(NSString *)stage;
- (void)recordProgressAt:(NSUInteger)seconds video:(NSString *)video continuouslyAdvancing:(BOOL)advancing;
- (void)recordFrameAt:(NSUInteger)seconds summary:(NSString *)summary jpeg:(nullable NSData *)image;
- (nullable NSString *)text;
- (nullable NSString *)lastPhase;
- (BOOL)writeSnapshotToURL:(NSURL *)url error:(NSError **)error;
@end

NS_ASSUME_NONNULL_END
