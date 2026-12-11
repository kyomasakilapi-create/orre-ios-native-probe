#import "xd_field_slots.h"
#import <CommonCrypto/CommonDigest.h>
#include "guest_access.h"
#include <string.h>

enum { HeaderSize = 64, Format = 1 };

@interface OrreXdFieldSlot ()
- (instancetype)initWithState:(NSData *)state floor:(uint32_t)floor seed:(uint32_t)seed;
@end

@implementation OrreXdFieldSlot
- (instancetype)initWithState:(NSData *)state floor:(uint32_t)floor seed:(uint32_t)seed {
    if ((self = [super init])) {
        _state = state;
        _floorID = floor;
        _seed = seed;
    }
    return self;
}
@end

NSURL *OrreXdFieldSlotURL(NSURL *root, NSUInteger slot) {
    if (slot < 1 || slot > ORRE_XD_FIELD_SAVE_SLOTS) return nil;
    NSURL *folder = [root URLByAppendingPathComponent:@"XDFieldSlots" isDirectory:YES];
    return [folder URLByAppendingPathComponent:[NSString stringWithFormat:@"%lu.orre", (unsigned long)slot]];
}

static void header(unsigned char bytes[HeaderSize], const OrreDiscRevision *disc, uint32_t build) {
    memcpy(bytes, "ORREFLDS", 8);
    orre_write_be32(bytes + 8, Format);
    orre_write_be32(bytes + 12, build);
    memcpy(bytes + 16, disc->game_id, 6);
    bytes[22] = disc->disc_number;
    bytes[23] = disc->revision;
    memcpy(bytes + 24, disc->dol_sha1, sizeof disc->dol_sha1);
    orre_write_be32(bytes + 44, (uint32_t)(disc->dol_size >> 32));
    orre_write_be32(bytes + 48, (uint32_t)disc->dol_size);
    orre_write_be32(bytes + 60, ORRE_XD_FIELD_SAVE_BYTES);
}

static void failure(NSError **error, NSString *message) {
    if (error) *error = [NSError errorWithDomain:@"OrreXdFieldSlot" code:1
        userInfo:@{NSLocalizedDescriptionKey: message}];
}

BOOL OrreXdFieldSlotWrite(NSURL *root, NSUInteger slot, const OrreDiscRevision *disc, uint32_t build,
                          uint32_t floorID, uint32_t seed, NSData *state, NSError **error) {
    NSURL *url = OrreXdFieldSlotURL(root, slot);
    if (!url || !disc || !build || !floorID || state.length != ORRE_XD_FIELD_SAVE_BYTES) {
        failure(error, @"フィールドの保存データを作成できませんでした。");
        return NO;
    }
    NSURL *folder = url.URLByDeletingLastPathComponent;
    if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES
                                                attributes:nil error:error] ||
        ![folder setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:error]) return NO;
    unsigned char bytes[HeaderSize], digest[CC_SHA256_DIGEST_LENGTH];
    header(bytes, disc, build);
    orre_write_be32(bytes + 52, floorID);
    orre_write_be32(bytes + 56, seed);
    NSMutableData *file = [NSMutableData dataWithBytes:bytes length:sizeof bytes];
    [file appendData:state];
    CC_SHA256(file.bytes, (CC_LONG)file.length, digest);
    [file appendBytes:digest length:sizeof digest];
    return [file writeToURL:url options:NSDataWritingAtomic error:error];
}

OrreXdFieldSlot *OrreXdFieldSlotRead(NSURL *root, NSUInteger slot, const OrreDiscRevision *disc,
                                    uint32_t build, NSError **error) {
    NSURL *url = OrreXdFieldSlotURL(root, slot);
    if (!url || !disc || !build) {
        failure(error, @"保存枠を開けませんでした。");
        return nil;
    }
    const NSUInteger size = HeaderSize + ORRE_XD_FIELD_SAVE_BYTES;
    NSNumber *fileSize;
    if (![url getResourceValue:&fileSize forKey:NSURLFileSizeKey error:error]) return nil;
    if (fileSize.unsignedLongLongValue != size + CC_SHA256_DIGEST_LENGTH) {
        failure(error, @"保存枠のサイズが一致しません。");
        return nil;
    }
    NSData *file = [NSData dataWithContentsOfURL:url options:0 error:error];
    if (!file) return nil;
    if (file.length != size + CC_SHA256_DIGEST_LENGTH) {
        failure(error, @"保存枠のサイズが一致しません。");
        return nil;
    }
    unsigned char expected[HeaderSize], digest[CC_SHA256_DIGEST_LENGTH];
    header(expected, disc, build);
    const unsigned char *bytes = file.bytes;
    if (memcmp(bytes, expected, 52) || memcmp(bytes + 60, expected + 60, 4)) {
        failure(error, @"保存枠の版番号またはディスクが現在の設定と一致しません。");
        return nil;
    }
    CC_SHA256(bytes, (CC_LONG)size, digest);
    const uint32_t floor = orre_read_be32(bytes + 52);
    if (!floor || memcmp(bytes + size, digest, sizeof digest)) {
        failure(error, @"保存枠の内容を確認できませんでした。");
        return nil;
    }
    return [[OrreXdFieldSlot alloc] initWithState:[file subdataWithRange:NSMakeRange(HeaderSize, ORRE_XD_FIELD_SAVE_BYTES)]
                                            floor:floor seed:orre_read_be32(bytes + 56)];
}
