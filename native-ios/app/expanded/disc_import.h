#import <Foundation/Foundation.h>

FOUNDATION_EXPORT NSString *const OrreDiscInboxLocation;

// Source files must already be in this app's on-device Documents/DiscInbox.
// No file provider, upload, bookmark, game execution or in-place ROM editing.
@interface OrreDiscStore : NSObject
@property(nonatomic,readonly) NSURL *inbox;
@property(nonatomic,readonly) NSURL *root;
- (instancetype)initWithSupport:(NSURL *)support documents:(NSURL *)documents;
- (BOOL)prepare:(NSError **)error;
- (NSArray<NSURL *> *)candidates:(NSError **)error;
- (NSDictionary *)current:(NSError **)error;
- (NSDictionary *)importURL:(NSURL *)source progress:(NSProgress *)progress error:(NSError **)error;
@end
