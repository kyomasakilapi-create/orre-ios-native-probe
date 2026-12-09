#import <Foundation/Foundation.h>
#include <stdint.h>

NS_ASSUME_NONNULL_BEGIN

extern const NSUInteger OrreXdTextPackMaxBytes;

@interface OrreXdTextPack : NSObject

@property(nonatomic, copy, readonly) NSString *packID;
@property(nonatomic, copy, readonly) NSString *version;
@property(nonatomic, readonly) NSUInteger entryCount;
@property(nonatomic, copy, readonly) NSDictionary<NSNumber *, NSArray<NSNumber *> *> *codepointsByFont;

+ (nullable instancetype)packWithData:(NSData *)data error:(NSError * _Nullable * _Nullable)error;
+ (nullable instancetype)packWithData:(NSData *)data
                      normalizedData:(NSData * _Nullable * _Nullable)normalizedData
                               error:(NSError * _Nullable * _Nullable)error;

// 原文バンクのバイト列を渡す。末尾の 00 00 は呼び出し側で一つ除く。
- (nullable NSString *)translationForContext:(NSString *)context
                                       group:(uint32_t)group
                                        font:(uint32_t)font
                                         key:(uint32_t)key
                               originalBytes:(NSData *)originalBytes;

// Resolves an original BE bank before conversion and returns XD's native
// little-endian message bytes including the terminator on an exact match.
- (nullable NSData *)guestTranslationForBank:(NSData *)bank
                                      context:(NSString *)context
                                  combinedKey:(uint32_t)key;

// Live lookups have no archive identifier. Return only unanimous exact-source candidates.
- (BOOL)hasGuestCandidateForKey:(uint32_t)key font:(unsigned)font;
- (NSString *)sourceComparisonForKey:(uint32_t)key font:(unsigned)font originalBytes:(NSData *)original;
// The live iOS renderer consumes big-endian GameCube glyph words.
- (nullable NSData *)guestTranslationForKey:(uint32_t)key font:(unsigned)font
                             originalBytes:(NSData *)original ambiguous:(BOOL *)ambiguous;

@end

NS_ASSUME_NONNULL_END
