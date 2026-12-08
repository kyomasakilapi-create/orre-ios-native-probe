#import <Foundation/Foundation.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "disc_reader.h"
#ifdef __cplusplus
}
#endif

FOUNDATION_EXPORT NSString *const OrreDiscInboxLocation;

typedef NS_ENUM(NSInteger, OrreDiscRole) {
    OrreDiscRuntime,
    OrreDiscLanguageSource,
    OrreDiscColosseumComparison,
    OrreDiscColosseumRuntime,
};
// Compilers are app-owned and synchronous. The readers are valid only during this call.
typedef NSDictionary<NSString *,NSData *> *(^OrreLanguagePackCompiler)(
    OrreDiscReader *comparison, OrreDiscReader *source, NSProgress *progress, NSError **error);

// Source files must already be in this app's on-device Documents/DiscInbox.
// No file provider, upload, bookmark, game execution or in-place ROM editing.
@interface OrreDiscStore : NSObject
@property(nonatomic,readonly) NSURL *inbox;
@property(nonatomic,readonly) NSURL *root;
- (instancetype)initWithSupport:(NSURL *)support documents:(NSURL *)documents;
- (BOOL)prepare:(NSError **)error;
- (NSArray<NSURL *> *)candidates:(NSError **)error;
- (NSDictionary *)current:(NSError **)error;
- (NSDictionary *)runtimeForGameID:(NSString *)gameID error:(NSError **)error;
- (NSDictionary *)selectedRuntime:(NSError **)error;
- (BOOL)selectRuntimeGameID:(NSString *)gameID error:(NSError **)error;
- (NSDictionary *)currentColosseumComparison:(NSError **)error;
- (BOOL)selectInstalledColosseumForComparison:(NSError **)error;
- (NSDictionary *)currentLanguageSource:(NSError **)error;
// Returns saved receipt fields even if the referenced disc cannot be verified.
// A non-nil error distinguishes a failed check from an absent receipt.
- (NSDictionary *)inspectLanguageSource:(NSError **)error;
- (NSDictionary *)importURL:(NSURL *)source progress:(NSProgress *)progress error:(NSError **)error;
- (NSDictionary *)importURL:(NSURL *)source role:(OrreDiscRole)role progress:(NSProgress *)progress error:(NSError **)error;
- (NSDictionary *)currentLanguagePack:(NSError **)error;
- (NSDictionary *)generateLanguagePackWithRecipe:(NSUInteger)recipe progress:(NSProgress *)progress
                                         compiler:(OrreLanguagePackCompiler)compiler error:(NSError **)error;
@end
