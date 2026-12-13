#import "disc_import.h"

#ifdef __cplusplus
extern "C" {
#endif
#include "disc_reader.h"
#ifdef __cplusplus
}
#endif

typedef NS_ENUM(NSInteger, OrreRetailTitle) {
    OrreRetailTitleXD,
    OrreRetailTitleColosseum,
};

@interface OrreRetailDisc : NSObject
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithStore:(OrreDiscStore *)store error:(NSError **)error;
- (instancetype)initWithStore:(OrreDiscStore *)store gameID:(NSString *)gameID error:(NSError **)error;
@property(nonatomic, readonly) OrreDiscReader *reader;
@property(nonatomic, readonly) OrreRetailTitle title;
@property(nonatomic, readonly) OrreDiscRevision revision;
@end

FOUNDATION_EXPORT NSString *OrreOfficialXdSourceStatus(NSDictionary *receipt, NSError *error);
FOUNDATION_EXPORT NSString *OrreJapaneseSourceStatus(NSDictionary *receipt, NSError *error);
FOUNDATION_EXPORT NSString *OrreJapaneseDisplayStatus(BOOL requested, NSDictionary *receipt, NSError *error);
