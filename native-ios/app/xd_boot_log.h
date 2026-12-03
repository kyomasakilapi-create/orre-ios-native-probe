#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface OrreBootLog : NSObject
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithURL:(NSURL *)url;
- (void)beginWithVersion:(NSString *)version build:(NSString *)build;
- (void)recordPhase:(NSString *)phase;
- (void)recordVideoSummary:(NSString *)summary;
- (void)recordStartupStage:(NSString *)stage;
- (void)recordAudioStage:(NSString *)stage;
- (void)recordProgressAt:(NSUInteger)seconds video:(NSString *)video;
- (nullable NSString *)text;
- (nullable NSString *)lastPhase;
- (BOOL)writeSnapshotToURL:(NSURL *)url error:(NSError **)error;
@end

NS_ASSUME_NONNULL_END
