#import "disc_import.h"

#ifdef __cplusplus
extern "C" {
#endif
#include "disc_reader.h"
#ifdef __cplusplus
}
#endif

@interface OrreRetailDisc : NSObject
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithStore:(OrreDiscStore *)store error:(NSError **)error;
@property(nonatomic, readonly) OrreDiscReader *reader;
@end
