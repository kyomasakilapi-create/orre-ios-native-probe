#import "xd_japanese_session.h"
#import "expanded/xd_text_pack.h"
#include "xd_japanese_fonts.h"
#include "xd_message_source.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

extern int orre_xd_native_glyph_width(unsigned font, unsigned code);

static int read_font_bytes(void *context, uint64_t offset, void *destination, size_t size) {
    int fd = *(int *)context;
    uint8_t *next = destination;
    for (; size;) {
        ssize_t count = pread(fd, next, size, (off_t)offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return 0;
        offset += (size_t)count;
        next += count;
        size -= (size_t)count;
    }
    return 1;
}

@interface OrreXdJapaneseSession ()
- (void *)translateKey:(uint32_t)key font:(unsigned)font source:(const uint8_t *)source extent:(size_t)extent;
@end

static void *translate(void *context, uint32_t key, unsigned font, const uint8_t *source, size_t extent) {
    @autoreleasepool {
        return [(__bridge OrreXdJapaneseSession *)context translateKey:key font:font source:source extent:extent];
    }
}

@implementation OrreXdJapaneseSession {
    OrreXdTextPack *_pack;
    OrreXdJapaneseFonts _fonts;
    OrreXdJapanese _core;
    NSMutableDictionary<NSData *, NSValue *> *_text;
    NSMutableDictionary<NSNumber *, NSString *> *_sourceComparisons;
    NSMutableIndexSet *_translated;
    NSMutableIndexSet *_unlisted;
    NSMutableDictionary<NSNumber *, NSMutableIndexSet *> *_fallback;
    NSString *_lastTranslation;
    NSString *_lastFallback;
}

- (instancetype)initWithPack:(OrreXdTextPack *)pack source:(NSDictionary *)source {
    if (!(self = [super init])) return nil;
    _pack = pack;
    _text = [NSMutableDictionary dictionary];
    _sourceComparisons = [NSMutableDictionary dictionary];
    _translated = [NSMutableIndexSet indexSet];
    _unlisted = [NSMutableIndexSet indexSet];
    _fallback = [NSMutableDictionary dictionary];
    NSArray<NSNumber *> *firstCodes = pack.codepointsByFont[@0];
    NSArray<NSNumber *> *secondCodes = pack.codepointsByFont[@1];
    __attribute__((objc_precise_lifetime)) NSMutableData *first = [NSMutableData dataWithLength:firstCodes.count * sizeof(uint16_t)];
    __attribute__((objc_precise_lifetime)) NSMutableData *second = [NSMutableData dataWithLength:secondCodes.count * sizeof(uint16_t)];
    uint16_t *firstCode = first.mutableBytes;
    uint16_t *secondCode = second.mutableBytes;
    for (NSNumber *code in firstCodes) *firstCode++ = code.unsignedShortValue;
    for (NSNumber *code in secondCodes) *secondCode++ = code.unsignedShortValue;
    const uint16_t *codes[2] = {first.bytes, second.bytes};
    size_t counts[2] = {firstCodes.count, secondCodes.count};
    _fonts.wanted[0] = counts[0];
    _fonts.wanted[1] = counts[1];

    NSURL *url = source[@"local_url"];
    int fd = url ? open(url.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    struct stat info;
    if (fd >= 0 && !fstat(fd, &info) && S_ISREG(info.st_mode) &&
        (uint64_t)info.st_size == [source[@"bytes"] unsignedLongLongValue]) {
        OrreDiscReader *reader = orre_disc_reader_open(read_font_bytes, &fd, (uint64_t)info.st_size, NULL, 0);
        if (reader) {
            orre_xd_japanese_fonts_read(reader, codes, counts, &_fonts);
            orre_disc_reader_close(reader);
        }
    }
    if (fd >= 0) close(fd);
    _core.context = (__bridge void *)self;
    _core.translate = translate;
    for (unsigned font=0; font<2; ++font) {
        _core.banks[font] = _fonts.bank[font].bytes;
        _core.sizes[font] = _fonts.bank[font].size;
    }
    return self;
}

- (OrreXdJapanese *)core { return _fonts.found[0] || _fonts.found[1] ? &_core : NULL; }

- (NSString *)fontStatus {
    const size_t found = _fonts.found[0]+_fonts.found[1], wanted = _fonts.wanted[0]+_fonts.wanted[1];
    return [NSString stringWithFormat:@"GC6J01 字形 %@ ／ フォント0 %zu/%zu字 ／ フォント1 %zu/%zu字",
        !found ? @"読込失敗" : found == wanted ? @"読込成功" : @"一部読込",
        _fonts.found[0], _fonts.wanted[0], _fonts.found[1], _fonts.wanted[1]];
}

- (void)dealloc { orre_xd_japanese_fonts_free(&_fonts); }

static NSString *reasonLabel(NSNumber *reason) {
    switch (reason.intValue) {
        case ORRE_XD_JP_FORMAT: return @"原文形式";
        case ORRE_XD_JP_CONTROL: return @"制御コード差分";
        case ORRE_XD_JP_GLYPH: return @"字形不足";
        case ORRE_XD_JP_WIDTH: return @"行幅超過または測定不可";
        case 5: return @"訳文候補が複数";
        case 6: return @"原文照合不一致";
        default: return @"メモリー";
    }
}

static NSString *itemLabel(NSUInteger index) {
    return [NSString stringWithFormat:@"%08X/f%u",(unsigned)(index >> 1),(unsigned)(index & 1)];
}

- (void *)translateKey:(uint32_t)key font:(unsigned)font source:(const uint8_t *)source extent:(size_t)extent {
    NSUInteger index = ((NSUInteger)key << 1) | font;
    if (![_pack hasGuestCandidateForKey:key font:font]) {
        @synchronized (self) {
            if (_unlisted.count < 100000) [_unlisted addIndex:index];
        }
        return NULL;
    }
    size_t length = orre_xd_japanese_payload_size(source, extent);
    NSNumber *reason = @(ORRE_XD_JP_FORMAT);
    void *out = NULL;
    NSData *be = nil;
    if (length) {
        be = [NSData dataWithBytesNoCopy:(void *)source length:length freeWhenDone:NO];
        BOOL ambiguous = NO;
        NSData *bytes = [_pack guestTranslationForKey:key font:font originalBytes:be ambiguous:&ambiguous];
        if (!bytes) reason = ambiguous ? @5 : @6;
        else {
            OrreXdJapaneseResult fit = orre_xd_japanese_fit(source, length+2, bytes.bytes, bytes.length, font,
                                                          orre_xd_native_glyph_width);
            if (fit != ORRE_XD_JP_OK) reason = @(fit);
            else {
                out = [_text[bytes] pointerValue];
                if (!out) {
                    out = orre_xd_japanese_text_alloc(bytes.bytes, bytes.length);
                    if (out) _text[bytes] = [NSValue valueWithPointer:out];
                }
                if (!out) reason = @7;
            }
        }
    }
    @synchronized (self) {
        if (out) {
            [_translated addIndex:index];
            _lastTranslation = itemLabel(index);
        } else {
            NSMutableIndexSet *items = _fallback[reason];
            if (!items) _fallback[reason] = items = [NSMutableIndexSet indexSet];
            [items addIndex:index];
            if (reason.intValue == 6 && _sourceComparisons.count < 10 && !_sourceComparisons[@(index)]) {
                NSMutableArray<NSString *> *controls = [NSMutableArray array];
                unsigned count = 0;
                for (size_t at = 0; at < length;) {
                    if (source[at] == 0xff && source[at + 1] == 0xff) {
                        uint8_t code = source[at + 2];
                        if (++count <= 32) [controls addObject:[NSString stringWithFormat:@"%02X@%zu",code,at]];
                        at += 3 + (size_t)orre_xd_message_control_payload(code);
                    } else {
                        at += 2;
                    }
                }
                _sourceComparisons[@(index)] = [NSString stringWithFormat:
                    @"%@ ／ %zuバイト（終端の位置 %zu） ／ 制御 %u個 %@ ／ %@",
                    itemLabel(index),length,length,count,[controls componentsJoinedByString:@","],
                    [_pack sourceComparisonForKey:key font:font originalBytes:be]];
            }
            _lastFallback = [NSString stringWithFormat:@"%@（%@）",itemLabel(index),reasonLabel(reason)];
        }
    }
    return out;
}

- (NSString *)summaryWithItemIDs:(BOOL)includeIDs {
    @synchronized (self) {
        NSMutableIndexSet *all = [NSMutableIndexSet indexSet];
        NSMutableArray<NSString *> *reasons = [NSMutableArray array];
        for (NSNumber *reason in [[_fallback allKeys] sortedArrayUsingSelector:@selector(compare:)]) {
            NSIndexSet *items = _fallback[reason];
            [all addIndexes:items];
            [reasons addObject:[NSString stringWithFormat:@"%@ %lu件",reasonLabel(reason),(unsigned long)items.count]];
        }
        NSMutableString *summary = [NSMutableString stringWithFormat:@"%@\n日本語差し替え %lu件 ／ 英語へ戻した候補 %lu件 ／ 訳文なし %lu件",
            self.fontStatus,(unsigned long)_translated.count,(unsigned long)all.count,(unsigned long)_unlisted.count];
        if (reasons.count) [summary appendFormat:@"\n理由別 %@",[reasons componentsJoinedByString:@" ／ "]];
        [summary appendFormat:@"\n最終差し替えID %@ ／ 最終復帰ID %@",_lastTranslation ?: @"なし",_lastFallback ?: @"なし"];
        if (includeIDs) {
            if (_sourceComparisons.count) {
                [summary appendString:@"\n原文照合の差分（先着10項目、位置は0始まり）"];
                for (NSNumber *item in [[_sourceComparisons allKeys] sortedArrayUsingSelector:@selector(compare:)])
                    [summary appendFormat:@"\n%@", _sourceComparisons[item]];
            }
            NSIndexSet *widths = _fallback[@(ORRE_XD_JP_WIDTH)];
            if (widths.count) {
                [summary appendString:@"\n行幅のため英語に戻したID"];
                [widths enumerateIndexesUsingBlock:^(NSUInteger item, BOOL *stop) {
                    if (summary.length > 58000) { *stop = YES; return; }
                    [summary appendFormat:@" %@",itemLabel(item)];
                }];
            }
        }
        return summary;
    }
}
@end
