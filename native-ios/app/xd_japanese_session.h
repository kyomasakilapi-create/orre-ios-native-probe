#import <Foundation/Foundation.h>
#include "xd_japanese.h"

@class OrreXdTextPack;

@interface OrreXdJapaneseSession : NSObject
- (instancetype)initWithPack:(OrreXdTextPack *)pack source:(NSDictionary *)source;
@property(nonatomic, readonly) OrreXdJapanese *core;
@property(nonatomic, readonly, copy) NSString *fontStatus;
- (NSString *)summaryWithItemIDs:(BOOL)includeIDs;
@end
