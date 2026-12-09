#import "xd_text_pack.h"
#include "xd_message_source.h"
#import <CoreFoundation/CoreFoundation.h>
#include <CommonCrypto/CommonDigest.h>
#include <string.h>

const NSUInteger OrreXdTextPackMaxBytes = 8 * 1024 * 1024;

enum {
    MaxEntries = 20000,
    MaxContextsPerEntry = 256,
    MaxSelectors = 100000,
    MaxContextLength = 256,
    MaxTranslationLength = 8192,
    MaxOriginalBytes = 65536,
    MaxGroup = 0xfff,
    MaxKey = 0xfffff
};

static BOOL ExactFields(id object, NSArray<NSString *> *fields) {
    if (![object isKindOfClass:NSDictionary.class] || [object count] != fields.count) return NO;
    for (NSString *field in fields) if (![object objectForKey:field]) return NO;
    return YES;
}

static BOOL IsString(id value, NSString *expected) {
    return [value isKindOfClass:NSString.class] && [value isEqualToString:expected];
}

static BOOL Matches(id value, NSUInteger limit, NSString *pattern) {
    return [value isKindOfClass:NSString.class] && [value length] <= limit &&
           [value rangeOfString:pattern options:NSRegularExpressionSearch].location != NSNotFound;
}

static BOOL Number(id value, uint32_t limit, uint32_t *out) {
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID() ||
        CFNumberIsFloatType((__bridge CFNumberRef)value)) return NO;
    double number = [value doubleValue];
    if (!(number >= 0 && number <= limit)) return NO;
    if (out) *out = (uint32_t)number;
    return YES;
}

static BOOL IsContext(id value) {
    return IsString(value, @"main.dol") || IsString(value, @"common_rel") ||
           Matches(value, MaxContextLength, @"\\A[A-Za-z0-9_-][A-Za-z0-9_.-]*\\.fsys/[A-Za-z0-9_-][A-Za-z0-9_.-]*\\z");
}

static BOOL IsGlyph(uint32_t value) {
    return value >= 0x20 && !(value >= 0x7f && value <= 0x9f) &&
           !(value >= 0xd800 && value <= 0xdfff) && !(value >= 0xfdd0 && value <= 0xfdef) && value <= 0xfffd;
}

static BOOL FontCodepoints(id value) {
    if (![value isKindOfClass:NSArray.class] || [value count] > UINT16_MAX) return NO;
    NSMutableIndexSet *seen = [NSMutableIndexSet indexSet];
    for (id element in value) {
        uint32_t codepoint;
        if (!Number(element, UINT16_MAX, &codepoint) || !IsGlyph(codepoint) || [seen containsIndex:codepoint]) return NO;
        [seen addIndex:codepoint];
    }
    return YES;
}

static NSDictionary<NSNumber *, NSArray<NSNumber *> *> *FontRecipe(id value) {
    if (!ExactFields(value, @[@"source_game", @"generation", @"codepoints_by_font"]) ||
        !IsString(value[@"source_game"], @"GC6J01") || !IsString(value[@"generation"], @"ON_DEVICE_REQUIRED")) return nil;
    id codepoints = value[@"codepoints_by_font"];
    if (!ExactFields(codepoints, @[@"0", @"1"]) || !FontCodepoints(codepoints[@"0"]) || !FontCodepoints(codepoints[@"1"])) return nil;
    return @{@0: codepoints[@"0"], @1: codepoints[@"1"]};
}

static int Hex(unichar c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int ReadControl(NSString *text, NSUInteger start, NSUInteger length, uint8_t operands[4]) {
    NSRange range = NSMakeRange(start, length);
    if (length == 5 && [text compare:@"clear" options:NSLiteralSearch range:range] == NSOrderedSame) return 2;
    if (length == 4 && [text compare:@"page" options:NSLiteralSearch range:range] == NSOrderedSame) return 3;
    if (length < 2) return -1;
    int high = Hex([text characterAtIndex:start]);
    int low = Hex([text characterAtIndex:start + 1]);
    if (high < 0 || low < 0) return -1;
    int code = high * 16 + low;
    int payload = orre_xd_message_control_payload((uint8_t)code);
    if (payload == 0) return length == 2 ? code : -1;
    if (payload < 0 || length != 3 + (NSUInteger)payload * 2 || [text characterAtIndex:start + 2] != ':') return -1;
    for (int i = 0; i < payload; ++i) {
        const NSUInteger digit = start + 3 + (NSUInteger)i * 2;
        const int a = Hex([text characterAtIndex:digit]), b = Hex([text characterAtIndex:digit + 1]);
        if (a < 0 || b < 0) return -1;
        operands[i] = (uint8_t)(a * 16 + b);
    }
    if (code == 0x07 && operands[0] > 1) return -1;
    return code;
}

static void AppendCodeUnit(NSMutableData *output, uint16_t value, BOOL bigEndian) {
    const uint8_t high = value >> 8, low = (uint8_t)value;
    const uint8_t bytes[] = {bigEndian ? high : low, bigEndian ? low : high};
    [output appendBytes:bytes length:sizeof bytes];
}

static BOOL TransformTranslation(id value, NSMutableData *output, BOOL bigEndian) {
    if (![value isKindOfClass:NSString.class]) return NO;
    NSString *text = value;
    NSUInteger length = text.length;
    if (length == 0 || length > MaxTranslationLength) return NO;
    int rubyNext = 0;
    NSUInteger rubyGlyphs = 0;
    for (NSUInteger i = 0; i < length; i++) {
        unichar c = [text characterAtIndex:i];
        if (!IsGlyph(c) || c == '}') return NO;
        int code = -1;
        uint8_t operands[4] = {0};
        if (c == '\\') {
            if (++i == length) return NO;
            unichar escape = [text characterAtIndex:i];
            if (escape == 'n') code = 0;
            else if (escape == 'u') {
                if (length - i <= 4) return NO;
                uint32_t glyph = 0;
                for (NSUInteger digit = 0; digit < 4; digit++) {
                    int hex = Hex([text characterAtIndex:++i]);
                    if (hex < 0) return NO;
                    glyph = glyph * 16 + (uint32_t)hex;
                }
                if (!IsGlyph(glyph)) return NO;
                c = (unichar)glyph;
            } else if (escape != '{' && escape != '}' && escape != '\\') {
                return NO;
            } else c = escape;
        } else if (c == '{') {
            NSRange remainder = NSMakeRange(i + 1, MIN(length - i - 1, 12));
            NSRange close = [text rangeOfString:@"}" options:NSLiteralSearch range:remainder];
            if (close.location == NSNotFound) return NO;
            code = ReadControl(text, i + 1, close.location - i - 1, operands);
            if (code < 0) return NO;
            i = close.location;
        }
        // XD はルビの左右の字数を 8 ビットで保持する。途中の制御コードも読ませない。
        if (rubyNext != 0) {
            if (code < 0) {
                if (++rubyGlyphs > UINT8_MAX) return NO;
            } else {
                if (rubyNext != code || rubyGlyphs == 0) return NO;
                rubyNext = code == 5 ? 6 : 0;
                rubyGlyphs = 0;
            }
        } else if (code == 4) rubyNext = 5;
        else if (code == 5 || code == 6) return NO;
        if (output) {
            if (code < 0) AppendCodeUnit(output, c, bigEndian);
            else {
                AppendCodeUnit(output, UINT16_MAX, bigEndian);
                const uint8_t opcode = (uint8_t)code;
                [output appendBytes:&opcode length:1];
                const int payload = orre_xd_message_control_payload(opcode);
                if (payload > 0) [output appendBytes:operands length:(NSUInteger)payload];
            }
        }
    }
    if (rubyNext != 0) return NO;
    if (output) AppendCodeUnit(output, 0, bigEndian);
    return YES;
}

static NSString *Selector(NSString *context, uint32_t group, uint32_t font, uint32_t key) {
    return [NSString stringWithFormat:@"%@:%u:%u:%u", context, group, font, key];
}

typedef NSDictionary<NSString *, NSString *> TranslationVariants;

@interface OrreXdTextPack ()
@property(nonatomic, copy, readwrite) NSString *packID;
@property(nonatomic, copy, readwrite) NSString *version;
@property(nonatomic, readwrite) NSUInteger entryCount;
@property(nonatomic, copy, readwrite) NSDictionary<NSNumber *, NSArray<NSNumber *> *> *codepointsByFont;
@property(nonatomic, copy) NSDictionary<NSString *, TranslationVariants *> *translations;
@property(nonatomic, copy) NSDictionary<NSNumber *, NSDictionary<NSString *, id> *> *liveTranslations;
@end

static NSString *SourceHash(NSData *original) {
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(original.bytes, (CC_LONG)original.length, digest);
    static const char hex[] = "0123456789abcdef";
    char hash[CC_SHA256_DIGEST_LENGTH * 2];
    for (NSUInteger i = 0; i < sizeof(digest); i++) {
        hash[i * 2] = hex[digest[i] >> 4];
        hash[i * 2 + 1] = hex[digest[i] & 15];
    }
    return [[NSString alloc] initWithBytes:hash length:sizeof(hash) encoding:NSASCIIStringEncoding];
}

@implementation OrreXdTextPack

+ (instancetype)packWithData:(NSData *)data error:(NSError **)error {
    return [self packWithData:data normalizedData:NULL error:error];
}

+ (instancetype)packWithData:(NSData *)data normalizedData:(NSData **)normalizedData error:(NSError **)error {
    if (error) *error = nil;
    if (normalizedData) *normalizedData = nil;
    NSString *reason = @"XD翻訳パックのUTF-8 JSONを読み取れません。";
    do {
        if (data.length == 0 || data.length > OrreXdTextPackMaxBytes) {
            reason = @"XD翻訳パックのファイルサイズが範囲外です。";
            break;
        }
        if (memchr(data.bytes, 0, data.length) || ![[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]) break;
        id pack = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
        reason = @"XD翻訳パックの形式または対象版を確認できません。";
        if (!ExactFields(pack, @[@"schema", @"format", @"pack_id", @"version", @"locale", @"translation_kind",
                                 @"target", @"source_hash_encoding", @"font_recipe", @"status", @"entries"]) ||
            !Number(pack[@"schema"], 1, NULL) || ![pack[@"schema"] isEqual:@1] ||
            !IsString(pack[@"format"], @"orre-xd-independent-text") || !IsString(pack[@"locale"], @"ja-JP") ||
            !IsString(pack[@"translation_kind"], @"INDEPENDENT_NOT_OFFICIAL") ||
            !IsString(pack[@"source_hash_encoding"], @"GC_MESSAGE_BYTES_WITHOUT_TERMINATOR") ||
            !Matches(pack[@"pack_id"], 128, @"\\A[A-Za-z0-9][A-Za-z0-9_.-]*\\z") ||
            !Matches(pack[@"version"], 32, @"\\A(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\z") ||
            !Matches(pack[@"status"], 128, @"\\A[A-Za-z0-9][A-Za-z0-9_.-]*\\z")) break;
        id target = pack[@"target"];
        if (!ExactFields(target, @[@"game_id", @"disc_number", @"revision", @"region"]) ||
            !IsString(target[@"game_id"], @"GXXE01") || !IsString(target[@"region"], @"US") ||
            !Number(target[@"disc_number"], 0, NULL) || !Number(target[@"revision"], 0, NULL)) break;
        reason = @"XD翻訳パックの字形レシピを確認できません。";
        NSDictionary<NSNumber *, NSArray<NSNumber *> *> *codepoints = FontRecipe(pack[@"font_recipe"]);
        if (!codepoints) break;
        id records = pack[@"entries"];
        reason = @"XD翻訳パックの件数が範囲外です。";
        if (![records isKindOfClass:NSArray.class] || [records count] == 0 || [records count] > MaxEntries) break;
        NSMutableDictionary<NSString *, NSMutableDictionary<NSString *, NSString *> *> *table = [NSMutableDictionary dictionary];
        NSMutableDictionary<NSNumber *, NSMutableDictionary<NSString *, id> *> *live = [NSMutableDictionary dictionary];
        NSUInteger selectorCount = 0;
        for (id record in records) {
            @autoreleasepool {
                reason = @"XD翻訳パックに形式が不正な翻訳項目があります。";
                uint32_t group, font, key;
                if (!ExactFields(record, @[@"group", @"font", @"key", @"source_sha256", @"contexts", @"jp"]) ||
                    !Number(record[@"group"], MaxGroup, &group) || !Number(record[@"font"], 1, &font) ||
                    !Number(record[@"key"], MaxKey, &key) || (group == 0 && key == 0) ||
                    !Matches(record[@"source_sha256"], 64, @"\\A[0-9a-f]{64}\\z") ||
                    !TransformTranslation(record[@"jp"], nil, NO)) goto rejected;
                id contexts = record[@"contexts"];
                if (![contexts isKindOfClass:NSArray.class] || [contexts count] == 0 || [contexts count] > MaxContextsPerEntry ||
                    [contexts count] > MaxSelectors - selectorCount) goto rejected;
                selectorCount += [contexts count];
                NSString *hash = record[@"source_sha256"];
                NSNumber *liveKey = @(((((uint64_t)group << 20) | key) << 1) | font);
                NSMutableDictionary<NSString *, id> *choices = live[liveKey];
                if (!choices) live[liveKey] = choices = [NSMutableDictionary dictionary];
                id previous = choices[hash];
                if (!previous) choices[hash] = record[@"jp"];
                else if (![previous isEqual:record[@"jp"]]) choices[hash] = NSNull.null;
                for (id context in contexts) {
                    if (!IsContext(context)) goto rejected;
                    NSString *selector = Selector(context, group, font, key);
                    NSMutableDictionary<NSString *, NSString *> *variants = table[selector];
                    if (!variants) table[selector] = variants = [NSMutableDictionary dictionary];
                    if (variants[hash]) {
                        reason = @"XD翻訳パックに重複した照合条件があります。";
                        goto rejected;
                    }
                    variants[hash] = record[@"jp"];
                }
            }
        }
        if (normalizedData) {
            reason = @"検査済みのXD翻訳パックを保存形式に変換できません。";
            NSData *normalized = [NSJSONSerialization dataWithJSONObject:pack options:NSJSONWritingWithoutEscapingSlashes error:NULL];
            if (normalized.length == 0 || normalized.length > OrreXdTextPackMaxBytes) break;
            *normalizedData = normalized;
        }
        OrreXdTextPack *result = [[self alloc] init];
        result.packID = pack[@"pack_id"];
        result.version = pack[@"version"];
        result.entryCount = [records count];
        result.codepointsByFont = codepoints;
        result.translations = (NSDictionary<NSString *, TranslationVariants *> *)table;
        result.liveTranslations = (NSDictionary<NSNumber *, NSDictionary<NSString *, id> *> *)live;
        return result;
    } while (0);
rejected:
    if (error) *error = [NSError errorWithDomain:@"OrreXdTextPack" code:1 userInfo:@{NSLocalizedDescriptionKey: reason}];
    return nil;
}

- (NSString *)translationForContext:(NSString *)context group:(uint32_t)group font:(uint32_t)font key:(uint32_t)key
                       originalBytes:(NSData *)originalBytes {
    if (!context || context.length > MaxContextLength || group > MaxGroup || font > 1 || key > MaxKey ||
        !originalBytes || originalBytes.length > MaxOriginalBytes) return nil;
    TranslationVariants *variants = self.translations[Selector(context, group, font, key)];
    if (!variants) return nil;
    return variants[SourceHash(originalBytes)];
}

- (NSData *)guestTranslationForBank:(NSData *)bank context:(NSString *)context combinedKey:(uint32_t)key {
    OrreXdMessageSource source;
    if (!orre_xd_message_source(bank.bytes, bank.length, key, &source)) return nil;
    NSData *original = [NSData dataWithBytes:source.bytes length:source.length];
    NSString *translation = [self translationForContext:context group:source.group font:source.font
                                                  key:source.key originalBytes:original];
    if (!translation) return nil;
    NSMutableData *encoded = [NSMutableData data];
    return TransformTranslation(translation, encoded, NO) ? encoded : nil;
}

- (BOOL)hasGuestCandidateForKey:(uint32_t)key font:(unsigned)font {
    return font <= 1 && self.liveTranslations[@(((uint64_t)key << 1) | font)] != nil;
}

- (NSString *)sourceComparisonForKey:(uint32_t)key font:(unsigned)font originalBytes:(NSData *)original {
    NSArray *hashes = [[self.liveTranslations[@(((uint64_t)key << 1) | font)] allKeys] sortedArrayUsingSelector:@selector(compare:)];
    NSArray *shown = [hashes subarrayWithRange:NSMakeRange(0, MIN(hashes.count, 4))];
    return [NSString stringWithFormat:@"実機 SHA-256 %@ ／ パック候補 %lu件 %@",SourceHash(original),
        (unsigned long)hashes.count,[shown componentsJoinedByString:@", "]];
}

- (NSData *)guestTranslationForKey:(uint32_t)key font:(unsigned)font
                     originalBytes:(NSData *)original ambiguous:(BOOL *)ambiguous {
    *ambiguous = NO;
    if (font > 1 || !original.length || original.length > MaxOriginalBytes) return nil;
    id value = self.liveTranslations[@(((uint64_t)key << 1) | font)][SourceHash(original)];
    if (!value) return nil;
    if (value == NSNull.null) {
        *ambiguous = YES;
        return nil;
    }
    NSMutableData *encoded = [NSMutableData data];
    return TransformTranslation(value, encoded, YES) ? encoded : nil;
}

@end
