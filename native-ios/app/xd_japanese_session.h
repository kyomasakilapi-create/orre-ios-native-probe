#import <Foundation/Foundation.h>
#include "xd_japanese.h"

@class OrreXdTextPack;

@interface OrreXdJapaneseSession : NSObject
- (instancetype)initWithPack:(OrreXdTextPack *)pack source:(NSDictionary *)source
                        official:(NSDictionary *)official runtime:(NSDictionary *)runtime;
@property(nonatomic, readonly) OrreXdJapanese *core;
@property(nonatomic, readonly, copy) NSString *fontStatus;
- (NSString *)officialSummaryWithIDs:(BOOL)includeIDs;
- (NSString *)summaryWithItemIDs:(BOOL)includeIDs;
@end
