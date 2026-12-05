#import <Foundation/Foundation.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "disc_reader.h"
#ifdef __cplusplus
}
#endif

NS_ASSUME_NONNULL_BEGIN

@class OrreXdTextPack;

@interface OrreXdTextPackStore : NSObject

- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithRoot:(NSURL *)root NS_DESIGNATED_INITIALIZER;

- (nullable OrreXdTextPack *)importFromURL:(NSURL *)source
                                 revision:(const OrreDiscRevision *)revision
                                    error:(NSError * _Nullable * _Nullable)error;
// Return NO to discard the validated staging file. The predicate runs on the importing thread
// under the store lock and must not call the store or wait on a caller that may be using it.
- (nullable OrreXdTextPack *)importFromURL:(NSURL *)source
                                 revision:(const OrreDiscRevision *)revision
                         beforeActivation:(BOOL (^ _Nullable)(void))beforeActivation
                                    error:(NSError * _Nullable * _Nullable)error;
// An empty store returns nil with no error. An existing invalid file returns an error.
- (nullable OrreXdTextPack *)activeForRevision:(const OrreDiscRevision *)revision
                                        error:(NSError * _Nullable * _Nullable)error;

@end

NS_ASSUME_NONNULL_END
