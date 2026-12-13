#import "xd_field_slots.h"
#import <CommonCrypto/CommonDigest.h>
#include "guest_access.h"
#include <string.h>
#include <math.h>

enum { HeaderSize = 92, Format = 2 };

@interface OrreXdFieldSlot ()
- (instancetype)initWithState:(NSData *)state observation:(OrreXdFieldState)observation;
@end

@implementation OrreXdFieldSlot
- (instancetype)initWithState:(NSData *)state observation:(OrreXdFieldState)observation {
    if ((self = [super init])) {
        _state = state;
        _floorID = observation.floor;
        _observation = observation;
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
                          OrreXdFieldState observation, NSData *state, NSError **error) {
    NSURL *url = OrreXdFieldSlotURL(root, slot);
    if (!url || !disc || !build || !observation.floor ||
        !isfinite(observation.x) || !isfinite(observation.y) || !isfinite(observation.z) || !isfinite(observation.yaw) ||
        state.length != ORRE_XD_FIELD_SAVE_BYTES) {
        failure(error, @"フィールドの保存データを作成できませんでした。");
        return NO;
    }
    NSURL *folder = url.URLByDeletingLastPathComponent;
    if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES
                                                attributes:nil error:error] ||
        ![folder setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:error]) return NO;
    unsigned char bytes[HeaderSize], digest[CC_SHA256_DIGEST_LENGTH];
    header(bytes, disc, build);
    orre_write_be32(bytes + 52, observation.floor);
    orre_write_be32(bytes + 56, observation.seed);
    orre_write_be32(bytes + 64, observation.party);
    orre_write_be32(bytes + 68, observation.items);
    orre_write_be32(bytes + 72, observation.flags);
    const float pose[] = {observation.x, observation.y, observation.z, observation.yaw};
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t bits;
        memcpy(&bits, &pose[i], sizeof bits);
        orre_write_be32(bytes + 76 + i * 4, bits);
    }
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
        failure(error, fileSize.unsignedLongLongValue == 64 + ORRE_XD_FIELD_SAVE_BYTES + CC_SHA256_DIGEST_LENGTH
            ? @"build 40の枠には照合用の記録がありません。通常セーブから起動し、新しい枠に保存してください。"
            : @"保存枠のサイズが一致しません。");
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
    // Builds 42 through 47 share the same format and guest layout. The saved Hero already carries the money.
    const uint32_t savedBuild = orre_read_be32(bytes + 12);
    if (memcmp(bytes, expected, 12) || memcmp(bytes + 16, expected + 16, 36) ||
        (savedBuild != build && !(savedBuild >= 42 && savedBuild < build && build <= 47)) ||
        memcmp(bytes + 60, expected + 60, 4)) {
        failure(error, @"保存枠の版番号またはディスクが現在の設定と一致しません。");
        return nil;
    }
    CC_SHA256(bytes, (CC_LONG)size, digest);
    const uint32_t floor = orre_read_be32(bytes + 52);
    if (!floor || memcmp(bytes + size, digest, sizeof digest)) {
        failure(error, @"保存枠の内容を確認できませんでした。");
        return nil;
    }
    float pose[4];
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t bits = orre_read_be32(bytes + 76 + i * 4);
        memcpy(&pose[i], &bits, sizeof bits);
        if (!isfinite(pose[i])) {
            failure(error, @"保存枠の座標を確認できませんでした。");
            return nil;
        }
    }
    const OrreXdFieldState observation = {floor, orre_read_be32(bytes + 56), orre_read_be32(bytes + 64),
        orre_read_be32(bytes + 68), orre_read_be32(bytes + 72), pose[0], pose[1], pose[2], pose[3], orre_xd_field_money(bytes + HeaderSize)};
    return [[OrreXdFieldSlot alloc] initWithState:[file subdataWithRange:NSMakeRange(HeaderSize, ORRE_XD_FIELD_SAVE_BYTES)]
                                      observation:observation];
}
