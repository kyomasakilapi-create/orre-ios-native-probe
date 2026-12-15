#import "xd_japanese_session.h"
#import "expanded/xd_text_pack.h"
#import <CoreFoundation/CoreFoundation.h>
#import <dispatch/dispatch.h>
#include "xd_japanese_fonts.h"
#include "xd_message_source.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <math.h>
#include <string.h>

extern int orre_xd_native_glyph_width(unsigned font, unsigned code);
extern uint32_t orre_xd_native_glyph_metric(unsigned font, unsigned code);
extern uint32_t orre_xd_native_box_digit_metric(unsigned font);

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

enum { OfficialNone, OfficialControls, OfficialMissing, OfficialWide, OfficialGlyph,
       OfficialAllocation, OfficialIssueCount };
typedef struct { uintptr_t start; size_t length; uint32_t key; unsigned font, spacing; } OfficialDrawRange;

static OrreDiscReader *open_disc(NSDictionary *receipt, int *fd) {
    *fd = -1;
    NSURL *url = receipt[@"local_url"];
    if (!url) return NULL;
    *fd = open(url.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat info;
    if (*fd < 0 || fstat(*fd, &info) || !S_ISREG(info.st_mode) ||
        (uint64_t)info.st_size != [receipt[@"bytes"] unsignedLongLongValue]) return NULL;
    return orre_disc_reader_open(read_font_bytes, fd, (uint64_t)info.st_size, NULL, 0);
}

extern int orre_xd_native_move_type_ready(void);
extern void orre_xd_startup_diagnostic(const char *message);
extern int orre_xd_native_official_glyph_width(unsigned font, unsigned code);

@interface OrreXdJapaneseSession ()
- (void *)translateKey:(uint32_t)key font:(unsigned)font source:(const uint8_t *)source extent:(size_t)extent
                   box:(OrreXdTextBox)box bank:(const void *)bank;
- (void *)trainerNameIn:(const void *)table row:(unsigned)row originalKey:(unsigned)key textBank:(const void *)bank original:(const uint8_t *)original;
- (void)replaceTitleImages:(const OrreXdTextOrigin *)origin data:(void *)data extent:(size_t)size;
- (void)registerBank:(const void *)bank origin:(const OrreXdTextOrigin *)origin;
- (OfficialDrawRange)drawRangeAt:(const void *)cursor;
- (void)recordDrawAt:(const void *)cursor;
- (NSString *)selectionSummaryWithIDs:(BOOL)includeIDs;
@end

static void *translate(void *context, uint32_t key, unsigned font, const uint8_t *source, size_t extent, OrreXdTextBox box, const void *bank) {
    @autoreleasepool {
        return [(__bridge OrreXdJapaneseSession *)context translateKey:key font:font source:source extent:extent box:box bank:bank];
    }
}

static void register_origin(void *context, const void *bank, const OrreXdTextOrigin *origin) {
    @autoreleasepool { [(__bridge OrreXdJapaneseSession *)context registerBank:bank origin:origin]; }
}

static void official_drawn(void *context, const void *cursor) {
    [(__bridge OrreXdJapaneseSession *)context recordDrawAt:cursor];
}

static uint64_t official_label(void *context, const void *cursor, unsigned font) {
    const OfficialDrawRange range = [(__bridge OrreXdJapaneseSession *)context drawRangeAt:cursor];
    return range.start == (uintptr_t)cursor
        ? orre_xd_official_label_rows(cursor, range.length, font, orre_xd_native_official_glyph_width) : 0;
}

static unsigned official_spacing(void *context, const void *cursor) {
    const OfficialDrawRange range = [(__bridge OrreXdJapaneseSession *)context drawRangeAt:cursor];
    return range.spacing;
}

static void *official_trainer_name(void *context, const void *table, unsigned row, unsigned key, const void *bank, const void *original) {
    @autoreleasepool {
        return [(__bridge OrreXdJapaneseSession *)context trainerNameIn:table row:row originalKey:key textBank:bank original:original];
    }
}

static void official_title_images(void *context, const OrreXdTextOrigin *origin, void *data, size_t size) {
    @autoreleasepool {
        [(__bridge OrreXdJapaneseSession *)context replaceTitleImages:origin data:data extent:size];
    }
}

static BOOL boundedInteger(id value, int minimum, int maximum) {
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) return NO;
    const double number = [value doubleValue];
    return isfinite(number) && number >= minimum && number <= maximum && number == trunc(number);
}

static NSArray *fontLocations(OrreXdFontLocation entries[OrreXdFontSourceCapacity], NSString **note) {
    NSURL *docs = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    NSURL *url = [docs URLByAppendingPathComponent:@"GC6J01-font-locations.json"];
    NSNumber *size = nil;
    if (![url getResourceValue:&size forKey:NSURLFileSizeKey error:nil]) {
        *note = @"未指定";
        return nil;
    }
    *note = @"形式またはサイズ不一致";
    if (!size.unsignedLongLongValue || size.unsignedLongLongValue > 32768) return nil;
    NSData *data = [NSData dataWithContentsOfURL:url options:0 error:nil];
    if (!data.length || data.length > 32768) return nil;
    id json = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![json isKindOfClass:NSDictionary.class] || [json count] != 3 ||
        ![json[@"schema"] isEqual:@1] || ![json[@"disc"] isEqual:@"GC6J01"]) return nil;
    NSArray *rows = json[@"banks"];
    if (![rows isKindOfClass:NSArray.class] || !rows.count || rows.count > OrreXdFontSourceCapacity) return nil;
    NSSet *fields = [NSSet setWithArray:@[@"file", @"entry", @"member", @"resource", @"section", @"offset", @"bank", @"glyphs"]];
    for (NSUInteger i = 0; i < rows.count; ++i) {
        NSDictionary *row = rows[i];
        if (![row isKindOfClass:NSDictionary.class] || ![[NSSet setWithArray:row.allKeys] isEqual:fields]) return nil;
        NSString *file = row[@"file"];
        const char *name = [file isKindOfClass:NSString.class] ? file.UTF8String : NULL;
        if (!name || strlen(name) >= sizeof entries[i].source.file || strchr(name, '/') ||
            strlen(name) != [file lengthOfBytesUsingEncoding:NSUTF8StringEncoding] ||
            !boundedInteger(row[@"entry"], 0, INT32_MAX) || !boundedInteger(row[@"member"], -1, 8191) ||
            !boundedInteger(row[@"resource"], 0, INT32_MAX) || !boundedInteger(row[@"section"], -1, 254) ||
            !boundedInteger(row[@"offset"], 0, 32 * 1024 * 1024) || !boundedInteger(row[@"bank"], 0, 65534) ||
            !boundedInteger(row[@"glyphs"], 1, 20000)) return nil;
        int member = [row[@"member"] intValue], section = [row[@"section"] intValue];
        BOOL dol = [file isEqualToString:@"main.dol"];
        if (dol ? member != -1 || section < 7 || section > 17 :
            member < 0 || ![file.lowercaseString hasSuffix:@".fsys"]) return nil;
        OrreXdFontLocation *item = &entries[i];
        memcpy(item->source.file, name, strlen(name) + 1);
        item->source.entry = [row[@"entry"] unsignedIntValue];
        item->source.member = member;
        item->source.section = section;
        item->source.offset = [row[@"offset"] unsignedIntValue];
        item->source.bank = [row[@"bank"] intValue];
        item->resource = [row[@"resource"] unsignedIntValue];
        item->glyphs = [row[@"glyphs"] unsignedIntValue];
    }
    *note = @"受付";
    return rows;
}

static NSString *const DialogueDimensionsCache = @"OrreXdDialogueDimensionsV1";

typedef struct {
    const OrreXdFontBank *banks;
    __unsafe_unretained NSMutableDictionary<NSNumber *, NSNumber *> *characters, *pixels, *rows;
    unsigned unmeasurable;
} DialogueCounts;

static void countDimension(NSMutableDictionary<NSNumber *, NSNumber *> *histogram, unsigned value) {
    NSNumber *key = @(value);
    histogram[key] = @([histogram[key] unsignedIntValue] + 1);
}

static int dialogueAdvance(void *context, unsigned font, unsigned code) {
    DialogueCounts *counts = context;
    return font < 2 ? orre_xd_font_bank_advance(&counts->banks[font], code) : -1;
}

static void dialogueLine(void *context, unsigned characters, int pixels) {
    DialogueCounts *counts = context;
    countDimension(counts->characters, characters);
    if (pixels >= 0) countDimension(counts->pixels, (unsigned)pixels);
    else ++counts->unmeasurable;
}

static void dialoguePage(void *context, unsigned rows) {
    countDimension(((DialogueCounts *)context)->rows, rows);
}

static NSString *dialogueDistribution(NSDictionary<NSNumber *, NSNumber *> *histogram) {
    NSArray<NSNumber *> *values = [[histogram allKeys] sortedArrayUsingSelector:@selector(compare:)];
    NSUInteger total = 0;
    for (NSNumber *n in values) total += histogram[n].unsignedIntegerValue;
    const NSUInteger ranks[] = {(total + 1) / 2, total / 2 + 1, (total * 9 + 9) / 10};
    unsigned selected[3] = {0}, next = 0;
    NSUInteger seen = 0;
    for (NSNumber *n in values) {
        seen += histogram[n].unsignedIntegerValue;
        while (next < 3 && seen >= ranks[next]) selected[next++] = n.unsignedIntValue;
    }
    return [NSString stringWithFormat:@"%lu件 %.1f / %u / %u", (unsigned long)total,
        (selected[0] + selected[1]) / 2.0, selected[2], values.lastObject.unsignedIntValue];
}

static NSString *measureDialogue(NSDictionary<NSArray *, NSData *> *samples,
                                  const OrreXdFontBank banks[2], NSUInteger dropped) {
    NSMutableDictionary *characters = [NSMutableDictionary dictionary], *pixels = [NSMutableDictionary dictionary];
    NSMutableDictionary *rows = [NSMutableDictionary dictionary];
    NSMutableIndexSet *widths = [NSMutableIndexSet indexSet];
    DialogueCounts counts = {banks, characters, pixels, rows, 0};
    unsigned kinds[4] = {0};
    for (NSArray *identity in samples) {
        NSData *bytes = samples[identity];
        unsigned flags;
        if (orre_xd_japanese_dialogue_samples(bytes.bytes, bytes.length, [identity[1] unsignedIntValue],
                dialogueAdvance, dialogueLine, dialoguePage, &counts, &flags)) {
            ++kinds[flags];
            [widths addIndex:[identity[3] unsignedIntegerValue]];
        }
    }
    if (!widths.count) return nil;
    NSMutableArray *boxes = [NSMutableArray array];
    [widths enumerateIndexesUsingBlock:^(NSUInteger value, BOOL *stop) {
        [boxes addObject:[@(value) stringValue]];
        if (boxes.count == 32) *stop = YES;
    }];
    return [NSString stringWithFormat:
        @"GXXJ01 会話寸法｜行文字数 %@ ／ 行幅 px %@ ／ ページ行数 %@（中央値 / 90%% / 最大）"
        @"\n会話枠実測 px %@ ／ 幅未計測 %u行 ／ 採取上限 %lu件"
        @"\n会話文の件数（ルビ / その他の制御）｜無 / 無 %u ／ 有 / 無 %u ／ 無 / 有 %u ／ 有 / 有 %u",
        dialogueDistribution(characters), dialogueDistribution(pixels), dialogueDistribution(rows),
        [boxes componentsJoinedByString:@", "], counts.unmeasurable, (unsigned long)dropped,
        kinds[0], kinds[1], kinds[2], kinds[3]];
}

@implementation OrreXdJapaneseSession {
    OrreXdTextPack *_pack;
    OrreXdJapaneseFonts _fonts, _officialFonts;
    int _jpFD, _usFD;
    OrreDiscReader *_jp, *_us;
    NSCache<NSString *,NSData *> *_officialCache;
    NSMutableDictionary<NSValue *,NSData *> *_origins;
    NSCache<NSString *,NSArray<NSData *> *> *_decks;
    NSMutableSet<NSString *> *_missingDecks;
    NSMutableDictionary<NSString *,NSValue *> *_trainerNames;
    NSUInteger _trainerNamesApplied, _trainerNamesFallback;
    NSString *_titleImageSummary;
    BOOL _dialogueCaptureEnabled;
    NSString *_dialogueImport, *_dialogueSummary;
    NSMutableDictionary<NSArray *, NSData *> *_dialogueSamples;
    NSUInteger _dialogueBytes, _dialogueDropped;
    dispatch_group_t _dialogueJob;
    uint64_t _selected[4][ORRE_XD_TEXT_CHOICES], _officialIssues[4][OfficialIssueCount];
    NSMutableDictionary<NSNumber *, NSMutableIndexSet *> *_reportedOfficialIDs;
    NSMutableIndexSet *_officialSelectedIDs[4];
    NSMutableData *_officialDrawRanges;
    OfficialDrawRange _lastDrawRange;
    NSMutableSet<NSString *> *_missingGlyphs;
    NSMutableDictionary<NSNumber *,NSMutableArray<NSString *> *> *_officialExamples;
    NSMutableSet<NSString *> *_noBank;
    NSMutableDictionary<NSArray *,NSValue *> *_officialText;
    OrreXdJapanese _core;
    NSMutableDictionary<NSData *, NSValue *> *_text;
    NSMutableDictionary<NSNumber *, NSString *> *_sourceComparisons;
    NSMutableDictionary<NSNumber *, NSString *> *_widthComparisons;
    NSMutableDictionary<NSNumber *, NSString *> *_widthGlyphs;
    NSMutableArray<NSNumber *> *_widthGlyphOrder;
    OrreXdTextBox _observedText[ORRE_TEXT_KIND_COUNT][2];
    NSMutableIndexSet *_unlisted;
    NSMutableDictionary<NSNumber *, NSMutableIndexSet *> *_fallback;
    NSString *_fontLocationStatus;
}

- (instancetype)initWithPack:(OrreXdTextPack *)pack source:(NSDictionary *)source
                        official:(NSDictionary *)official runtime:(NSDictionary *)runtime diagnostics:(BOOL)diagnostics {
    if (!(self = [super init])) return nil;
    _pack = pack;
    _jp = open_disc(official, &_jpFD);
    _usFD = -1;
    if (_jp) {
        _us = open_disc(runtime, &_usFD);
        _decks = [NSCache new];
        _decks.totalCostLimit = 8 * 1024 * 1024;
        _decks.countLimit = 12;
        _missingDecks = [NSMutableSet set];
        _trainerNames = [NSMutableDictionary dictionary];
        _officialCache = [NSCache new];
        _officialCache.totalCostLimit = 20 * 1024 * 1024;
        _officialCache.countLimit = 48;
        _noBank = [NSMutableSet set];
        _origins = [NSMutableDictionary dictionary];
        _officialText = [NSMutableDictionary dictionary];
        _officialExamples = [NSMutableDictionary dictionary];
        _missingGlyphs = [NSMutableSet set];
        _reportedOfficialIDs = [NSMutableDictionary dictionary];
        _officialDrawRanges = [NSMutableData data];
        const size_t all[2] = {0, 0};
        orre_xd_japanese_fonts_read(_jp, NULL, all, &_officialFonts);
        if (diagnostics && [official[@"directory"] isKindOfClass:NSString.class]) {
            _dialogueImport = [official[@"directory"] copy];
            NSDictionary *cached = [NSUserDefaults.standardUserDefaults dictionaryForKey:DialogueDimensionsCache];
            NSString *summary = cached[@"summary"];
            if ([cached[@"import"] isEqual:_dialogueImport] && [summary isKindOfClass:NSString.class] &&
                summary.length && summary.length <= 2048) _dialogueSummary = summary;
            else {
                _dialogueCaptureEnabled = YES;
                _dialogueSamples = [NSMutableDictionary dictionary];
            }
        }
    }
    _text = [NSMutableDictionary dictionary];
    _sourceComparisons = [NSMutableDictionary dictionary];
    _widthComparisons = [NSMutableDictionary dictionary];
    _widthGlyphs = [NSMutableDictionary dictionary];
    _widthGlyphOrder = [NSMutableArray array];
    _fonts.shared_rel_member = -1;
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
    OrreXdFontLocation locations[OrreXdFontSourceCapacity] = {0};
    NSString *locationStatus = nil;
    const NSUInteger locationCount = fontLocations(locations, &locationStatus).count;
    _fontLocationStatus = locationStatus;

    NSURL *url = source[@"local_url"];
    int fd = url ? open(url.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    struct stat info;
    if (fd >= 0 && !fstat(fd, &info) && S_ISREG(info.st_mode) &&
        (uint64_t)info.st_size == [source[@"bytes"] unsignedLongLongValue]) {
        OrreDiscReader *reader = orre_disc_reader_open(read_font_bytes, &fd, (uint64_t)info.st_size, NULL, 0);
        if (reader) {
            orre_xd_japanese_fonts_read_locations(reader, codes, counts, locations, locationCount, &_fonts);
            orre_disc_reader_close(reader);
        }
    }
    if (fd >= 0) close(fd);
    _core.context = (__bridge void *)self;
    _core.translate = translate;
    _core.origin = _jp ? register_origin : NULL;
    _core.drawn = _jp ? official_drawn : NULL;
    _core.label = _jp ? official_label : NULL;
    _core.spacing = _jp ? official_spacing : NULL;
    _core.trainer_name = _jp && _us ? official_trainer_name : NULL;
    _core.title_images = _jp && _us ? official_title_images : NULL;
    for (unsigned font=0; font<2; ++font) {
        _core.banks[font] = _fonts.bank[font].bytes;
        _core.sizes[font] = _fonts.bank[font].size;
        _core.official_banks[font] = _officialFonts.bank[font].bytes;
        _core.official_sizes[font] = _officialFonts.bank[font].size;
    }
    return self;
}

- (OrreXdJapanese *)core { return _jp || _fonts.found[0] || _fonts.found[1] ? &_core : NULL; }

- (NSString *)fontStatus {
    const size_t found = _fonts.found[0]+_fonts.found[1], wanted = _fonts.wanted[0]+_fonts.wanted[1];
    return [NSString stringWithFormat:@"GC6J01 字形 %@ ／ フォント0 %zu/%zu字 ／ フォント1 %zu/%zu字",
        !found ? @"読込失敗" : found == wanted ? @"読込成功" : @"一部読込",
        _fonts.found[0], _fonts.wanted[0], _fonts.found[1], _fonts.wanted[1]];
}

static NSUInteger glyphClass(uint16_t code) {
    if (code >= 0x3040 && code <= 0x309f) return 0;
    if ((code >= 0x30a0 && code <= 0x30ff) || (code >= 0x31f0 && code <= 0x31ff) ||
        (code >= 0xff66 && code <= 0xff9f)) return 1;
    if ((code >= 0x3400 && code <= 0x4dbf) || (code >= 0x4e00 && code <= 0x9fff) ||
        (code >= 0xf900 && code <= 0xfaff)) return 2;
    if ((code >= 0x41 && code <= 0x5a) || (code >= 0x61 && code <= 0x7a) ||
        (code >= 0x30 && code <= 0x39)) return 3;
    return 4;
}

- (void)appendFontDiagnostics:(NSMutableString *)summary {
    [summary appendFormat:@"\nGC6J01 フォント場所の記録 %@ ／ 照合 %zu/%zu件（記録順）",
        _fontLocationStatus, _fonts.locations_validated, _fonts.locations_expected];
    [summary appendFormat:@"\n読込で認識したフォント列の総エントリー数（重複を含む） f0 %zu ／ f1 %zu",
        _fonts.registered_entries[0], _fonts.registered_entries[1]];
    if (_fonts.shared_rel_member >= 0)
        [summary appendFormat:@"\n共有REL common.fsys メンバー %d（%@）", _fonts.shared_rel_member,
            _fonts.shared_rel_named ? @"資源名で照合" : @"先頭資源"];
    else
        [summary appendString:@"\n共有REL common.fsys 読込不可"];
    [summary appendString:@"\n字形の束ごとの読込・除外"];
    if (!_fonts.found[0] && !_fonts.found[1]) [summary appendString:@" なし"];
    for (size_t i = 0; i < _fonts.source_count; ++i) {
        const OrreXdFontSource *source = &_fonts.sources[i];
        NSString *file = [NSString stringWithUTF8String:source->file] ?:
            [NSString stringWithCString:source->file encoding:NSShiftJISStringEncoding] ?: @"名前の復号不可";
        [summary appendFormat:@"\n%@", file];
        if (source->member >= 0) [summary appendFormat:@" FST %u メンバー %d", source->entry, source->member];
        if (source->section >= 0) [summary appendFormat:@" セクション %d", source->section];
        if (source->bank >= 0) [summary appendFormat:@" バンク %d", source->bank];
        else [summary appendString:@" バンク番号なし"];
        NSArray<NSString *> *reasons = @[@"", @"字形コード順", @"字形寸法", @"画像の範囲"];
        [summary appendFormat:@" +0x%X ／ 全%u・空白除外%u ／ f0 %zu・f1 %zu",
            source->offset, source->entries, source->blank, source->used[0], source->used[1]];
        if (source->rejection)
            [summary appendFormat:@" ／ 束を除外 %u字（%@）", source->entries, reasons[source->rejection]];
        else
            [summary appendFormat:@" ／ 読込 %u字（うち採用は上記）", source->entries - source->blank];
    }
    if (_fonts.sources_omitted)
        [summary appendFormat:@"\n記録上限を超えた束 %zu個", _fonts.sources_omitted];
    if (_fonts.untracked[0] || _fonts.untracked[1])
        [summary appendFormat:@"\n出所の記録上限を超えた字形 f0 %zu・f1 %zu", _fonts.untracked[0], _fonts.untracked[1]];
    NSArray<NSString *> *categories = @[@"ひらがな", @"カタカナ", @"漢字", @"英数字", @"記号・その他"];
    for (unsigned f = 0; f < 2; ++f) {
        size_t counts[5] = {0};
        for (size_t i = 0; i < _fonts.missing_count[f]; ++i)
            ++counts[glyphClass(_fonts.missing_codes[f][i])];
        if (!_fonts.missing_count[f]) {
            [summary appendFormat:@"\nf%u 未取得の字形 %@", f,
                _fonts.wanted[f] == _fonts.found[f] ? @"なし" : @"コード未計測"];
            continue;
        }
        [summary appendFormat:@"\nf%u 未取得の字形", f];
        for (NSUInteger cat = 0; cat < categories.count; ++cat)
            [summary appendFormat:@" %@ %zu", categories[cat], counts[cat]];
        [summary appendString:@" ／"];
        const uint16_t *codes = _fonts.missing_codes[f];
        for (size_t i = 0; i < _fonts.missing_count[f];) {
            const unsigned first = codes[i++];
            unsigned last = first;
            while (i < _fonts.missing_count[f] && codes[i] == last + 1) last = codes[i++];
            [summary appendFormat:@" %04X", first];
            if (last != first) [summary appendFormat:@"–%04X", last];
        }
    }
}

- (void)sampleDialogue:(OrreXdMessageSource)entry origin:(NSData *)origin box:(OrreXdTextBox)box {
    if (!_dialogueCaptureEnabled || box.kind != ORRE_TEXT_DIALOGUE ||
        !box.width || box.width > 2048 || !origin) return;
    @synchronized (self) {
        if (!_dialogueSamples) return;
        NSArray *identity = @[origin, @(entry.font), @(entry.key | (entry.group << 20)), @(box.width)];
        if (_dialogueSamples[identity]) return;
        const NSUInteger bytes = entry.length + 2;
        if (_dialogueSamples.count >= 4096 || bytes > 2 * 1024 * 1024 - _dialogueBytes) {
            ++_dialogueDropped;
            return;
        }
        _dialogueSamples[identity] = [NSData dataWithBytes:entry.bytes length:bytes];
        _dialogueBytes += bytes;
    }
}

- (void)finishDialogueDimensions:(void (^)(void))completion {
    dispatch_group_t job;
    @synchronized (self) {
        if (_dialogueSamples.count) {
            NSDictionary *samples = _dialogueSamples;
            const NSUInteger dropped = _dialogueDropped;
            _dialogueSamples = nil;
            _dialogueJob = dispatch_group_create();
            dispatch_group_async(_dialogueJob, dispatch_get_global_queue(QOS_CLASS_BACKGROUND, 0), ^{
                NSString *summary = measureDialogue(samples, self->_officialFonts.bank, dropped);
                if (!summary) return;
                [NSUserDefaults.standardUserDefaults setObject:@{@"import":self->_dialogueImport, @"summary":summary}
                                                        forKey:DialogueDimensionsCache];
                @synchronized (self) { self->_dialogueSummary = summary; }
            });
        }
        job = _dialogueJob;
    }
    if (!completion) return;
    if (job) dispatch_group_notify(job, dispatch_get_main_queue(), completion);
    else completion();
}

- (void)dealloc {
    orre_xd_japanese_fonts_free(&_fonts);
    orre_xd_japanese_fonts_free(&_officialFonts);
    if (_jp) orre_disc_reader_close(_jp);
    if (_us) orre_disc_reader_close(_us);
    if (_jpFD >= 0) close(_jpFD);
    if (_usFD >= 0) close(_usFD);
}

enum {
    AmbiguousSource = ORRE_XD_JP_ORIGINAL_GLYPH + 1,
    SourceMismatch,
    TextAllocationFailed
};

static NSString *reasonLabel(NSNumber *reason) {
    switch (reason.intValue) {
        case ORRE_XD_JP_FORMAT: return @"原文形式";
        case ORRE_XD_JP_CONTROL: return @"制御コード差分";
        case ORRE_XD_JP_GLYPH: return @"字形がなく測定不可（訳文）";
        case ORRE_XD_JP_ORIGINAL_GLYPH: return @"字形がなく測定不可（原文）";
        case ORRE_XD_JP_WIDTH: return @"行幅超過";
        case AmbiguousSource: return @"訳文候補が複数";
        case SourceMismatch: return @"原文照合不一致";
        default: return @"メモリー";
    }
}

static NSString *itemLabel(NSUInteger index) {
    return [NSString stringWithFormat:@"%08X/f%u",(unsigned)(index >> 1),(unsigned)(index & 1)];
}

typedef struct {
    __unsafe_unretained NSMutableString *line;
    unsigned ordinal;
} GlyphMetrics;

static void appendGlyphMetric(void *context, unsigned font, unsigned code) {
    GlyphMetrics *metrics = context;
    const unsigned ordinal = ++metrics->ordinal;
    if (ordinal > 120) return;
    const uint32_t metric = orre_xd_native_glyph_metric(font, code);
    const unsigned origin = metric >> 16, width = metric & 0xffff;
    NSString *label = origin == 1 ? @"X" : origin == 2 ? @"J" : origin == 3 ? @"S" : origin == 4 ? @"O" : @"未計測";
    [metrics->line appendFormat:@" %u/f%u:%u/%@", ordinal, font, width, label];
}

- (void *)translatePackKey:(uint32_t)key font:(unsigned)font source:(const uint8_t *)source extent:(size_t)extent box:(OrreXdTextBox)box {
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
    NSData *be = nil, *translation = nil;
    OrreXdJapaneseWidths widths = {0};
    unsigned measured = 0;
    unsigned wrappedFrom = 0;
    uint32_t boxDigits = 0;
    if (length) {
        be = [NSData dataWithBytesNoCopy:(void *)source length:length freeWhenDone:NO];
        BOOL ambiguous = NO;
        NSData *bytes = translation = [_pack guestTranslationForKey:key font:font originalBytes:be ambiguous:&ambiguous];
        if (!bytes) reason = @(ambiguous ? AmbiguousSource : SourceMismatch);
        else {
            OrreXdTextBox *observed = &_observedText[box.kind][font];
            if (key == 0x3b39 && font == 1) boxDigits = orre_xd_native_box_digit_metric(font);
            // The original PC box name buffer has eight usable GSchar slots and a terminator.
            const OrreXdBoxDigits digits = {font, boxDigits & 0xffff, boxDigits >> 16,
                                            key == 0x3b39 && font == 1 ? 16 : 0};
            OrreXdJapaneseResult fit = orre_xd_japanese_layout_box_digits(source, length+2,
                bytes.bytes, bytes.length, font, orre_xd_native_glyph_width, box, observed, &widths, digits);
            if (key == 0x9c4c && font == 0 && fit == ORRE_XD_JP_WIDTH && widths.line_over && box.lines >= 2) {
                NSMutableData *wrapped = [NSMutableData dataWithLength:bytes.length + 3];
                size_t wrappedSize = orre_xd_japanese_wrap_dialogue(bytes.bytes, bytes.length, font,
                    orre_xd_native_glyph_width, box, wrapped.mutableBytes, wrapped.length);
                OrreXdJapaneseWidths after;
                if (wrappedSize && orre_xd_japanese_layout(source, length+2, wrapped.bytes, wrappedSize, font,
                        orre_xd_native_glyph_width, box, observed, &after) == ORRE_XD_JP_OK) {
                    wrappedFrom = widths.translated;
                    widths = after;
                    bytes = wrapped;
                    fit = ORRE_XD_JP_OK;
                }
            }
            measured = widths.limit != 0;
            if (fit != ORRE_XD_JP_OK) reason = @(fit);
            else {
                out = [_text[bytes] pointerValue];
                if (!out) {
                    out = orre_xd_japanese_text_alloc(bytes.bytes, bytes.length);
                    if (out) _text[bytes] = [NSValue valueWithPointer:out];
                }
                if (!out) reason = @(TextAllocationFailed);
            }
        }
    }
    @synchronized (self) {
        if (reason.intValue == ORRE_XD_JP_WIDTH && measured && translation &&
            !_widthGlyphs[@(index)] && _widthGlyphOrder.count < 10) {
            NSMutableString *glyphLine = [NSMutableString stringWithFormat:
                @"%@ 枠 %u px ／ 訳文最大 %u px ／ 差し込み見積り超過 %u px ／ %u/%u行",
                itemLabel(index), widths.limit, widths.translated, widths.control_over, widths.lines, widths.line_limit];
            GlyphMetrics metrics = {glyphLine, 0};
            orre_xd_japanese_glyphs(translation.bytes, translation.length, font, appendGlyphMetric, &metrics);
            if (metrics.ordinal > 120) [glyphLine appendFormat:@" ／ 残り %u字省略", metrics.ordinal - 120];
            _widthGlyphs[@(index)] = glyphLine;
            [_widthGlyphOrder addObject:@(index)];
        }
        if (measured && (widths.legacy_over || widths.line_over || widths.control_over || widths.line_count_over ||
                         widths.storage_over || boxDigits || wrappedFrom)) {
            if (_widthComparisons[@(index)] || _widthComparisons.count < 128) {
                NSArray *kinds = @[@"部品未特定", @"会話", @"メニュー項目", @"ボタン"];
                NSMutableString *details = [NSMutableString string];
                if (out && widths.margin) [details appendFormat:@" ／ 余裕採用 +%upx", widths.margin];
                if (boxDigits) [details appendFormat:@" ／ ボックス番号を原作で展開 %u字・%u px ／ 展開後 %u px（従来見積り %u px）",
                                boxDigits >> 16, boxDigits & 0xffff, widths.expanded, widths.estimate];
                if (widths.storage_over) [details appendFormat:@" ／ ボックス名の格納上限超過 %uバイト", widths.storage_over];
                if (out && wrappedFrom) [details appendFormat:@" ／ 同一ページ内の折返し %u→%u px", wrappedFrom, widths.translated];
                _widthComparisons[@(index)] = [NSString stringWithFormat:
                    @"%@ %@ 原文 %u px ／ 訳文 %u px ／ 上限 %u px（%@） %u/%u行 ／ 幅超過 %u px ／ 差し込み見積り超過 %u px ／ 行数超過 %u%@",
                    itemLabel(index), kinds[box.kind], widths.original, widths.translated, widths.limit,
                    widths.box_limit ? @"描画枠" : @"同種・同フォントで観測した原文最大",
                    widths.lines, widths.line_limit, widths.line_over, widths.control_over, widths.line_count_over,
                    details];
            }
        }
        if (out) {
            for (NSMutableIndexSet *items in _fallback.allValues) [items removeIndex:index];
        } else {
            NSMutableIndexSet *items = _fallback[reason];
            if (!items) _fallback[reason] = items = [NSMutableIndexSet indexSet];
            [items addIndex:index];
            if (reason.intValue == SourceMismatch && _sourceComparisons.count < 10 && !_sourceComparisons[@(index)]) {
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
        }
    }
    return out;
}

- (void)registerBank:(const void *)bank origin:(const OrreXdTextOrigin *)origin {
    NSValue *index = [NSValue valueWithPointer:bank];
    if (origin->kind == ORRE_XD_ORIGIN_UNKNOWN) [_origins removeObjectForKey:index];
    else _origins[index] = [NSData dataWithBytes:origin length:sizeof *origin];
}

- (NSData *)officialBankFor:(OrreXdTextOrigin)origin key:(uint32_t)key font:(unsigned)font {
    NSString *index = [NSString stringWithFormat:@"%u/%u/%s/%u/%u",
                       origin.kind, origin.resource, origin.archive, key >> 20, font];
    NSData *bank = [_officialCache objectForKey:index];
    if (!bank && ![_noBank containsObject:index]) {
        size_t length = 0;
        void *bytes = orre_xd_official_banks(_jp, _us, &origin, key >> 20, font, &length);
        if (bytes) {
            bank = [NSData dataWithBytesNoCopy:bytes length:length freeWhenDone:YES];
            [_officialCache setObject:bank forKey:index cost:length];
        } else if (_noBank.count < 4096) [_noBank addObject:index];
    }
    return bank;
}

- (NSArray<NSData *> *)trainerDeck:(OrreXdTextOrigin)origin index:(NSString *)index {
    NSArray<NSData *> *pair = [_decks objectForKey:index];
    if (pair || [_missingDecks containsObject:index]) return pair;
    uint8_t *english = NULL;
    size_t usLength, jpLength;
    void *japanese = orre_xd_paired_member(_jp, _us, origin.archive, origin.resource,
                                         &english, &usLength, &jpLength);
    if (!japanese) {
        if (_missingDecks.count < 128) [_missingDecks addObject:index];
        return nil;
    }
    pair = @[[NSData dataWithBytesNoCopy:english length:usLength freeWhenDone:YES],
             [NSData dataWithBytesNoCopy:japanese length:jpLength freeWhenDone:YES]];
    [_decks setObject:pair forKey:index cost:usLength + jpLength];
    return pair;
}

static BOOL sameTrainerName(const uint8_t *original, NSData *candidate) {
    if (!original || !candidate) return NO;
    const uint8_t *bytes = candidate.bytes;
    for (size_t i = 0; i + 1 < candidate.length; i += 2) {
        if (original[i] != bytes[i] || original[i + 1] != bytes[i + 1]) return NO;
        if (!bytes[i] && !bytes[i + 1]) return YES;
    }
    return NO;
}

static BOOL kanaInTrainerName(NSData *name) {
    const uint8_t *bytes = name.bytes;
    for (NSUInteger i = 0; i + 1 < name.length; i += 2) {
        const unsigned glyph = (unsigned)bytes[i] << 8 | bytes[i + 1];
        if ((glyph >= 0x3041 && glyph <= 0x30ff) || (glyph >= 0x3400 && glyph <= 0x9fff)) return YES;
    }
    return NO;
}

static NSData *kanaTrainerName(NSData *candidate, const uint8_t *original) {
    const uint8_t *bytes = candidate ? candidate.bytes : original;
    if (!bytes) return nil;
    unsigned count = 0;
    for (; count <= 10; ++count) {
        if (candidate && 2 * count + 2 > candidate.length) return nil;
        if (!bytes[2 * count] && !bytes[2 * count + 1]) break;
    }
    if (!count || count > 10) return nil;
    NSString *name = [[NSString alloc] initWithBytes:bytes length:2 * count encoding:NSUTF16BigEndianStringEncoding];
    NSMutableString *latin = [[[name precomposedStringWithCompatibilityMapping] lowercaseString] mutableCopy];
    if (!latin.length || [latin rangeOfCharacterFromSet:
            [[NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyz"] invertedSet]].location != NSNotFound)
        return nil;
    if (!CFStringTransform((__bridge CFMutableStringRef)latin, NULL, CFSTR("Latin-Katakana"), NO) ||
        !latin.length || latin.length > 10) return nil;
    for (NSUInteger i = 0; i < latin.length; ++i) {
        const unsigned glyph = [latin characterAtIndex:i];
        if (glyph < 0x30a1 || glyph > 0x30fe || orre_xd_native_official_glyph_width(0, glyph) <= 0)
            return nil;
    }
    NSMutableData *output = [[latin dataUsingEncoding:NSUTF16BigEndianStringEncoding] mutableCopy];
    [output increaseLengthBy:2];
    return output;
}

- (NSData *)trainerNameText:(uint32_t)key preferred:(OrreXdTextOrigin)origin
                  original:(const uint8_t *)original sawUnchanged:(BOOL *)sawUnchanged {
    NSData *answer = nil;
    // Use the registered source of the original name. Without it, require an unambiguous shared name.
    OrreXdTextOrigin shared[] = {{.kind = ORRE_XD_ORIGIN_DOL}, {.kind = ORRE_XD_ORIGIN_REL}};
    const OrreXdTextOrigin *origins = origin.kind ? &origin : shared;
    const unsigned count = origin.kind ? 1 : 2;
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned font = 0; font < 2; ++font) {
            __attribute__((objc_precise_lifetime)) NSData *bank = [self officialBankFor:origins[i] key:key font:font];
            OrreXdMessageSource found;
            if (!bank || !orre_xd_official_message(bank.bytes, bank.length, key, &found)) continue;
            if (!orre_xd_plain_name(found.bytes, found.length + 2, 10)) return nil;
            NSData *name = [NSData dataWithBytes:found.bytes length:found.length + 2];
            if (sameTrainerName(original, name)) {
                *sawUnchanged = YES;
                continue;
            }
            if (answer && ![answer isEqualToData:name]) return nil;
            answer = name;
        }
    }
    return answer;
}

- (void *)trainerNameIn:(const void *)table row:(unsigned)row originalKey:(unsigned)key textBank:(const void *)bank original:(const uint8_t *)original {
    NSData *registered = _origins[[NSValue valueWithPointer:table]];
    if (!registered || row >= 5000) return NULL;
    OrreXdTextOrigin origin;
    [registered getBytes:&origin length:sizeof origin];
    if (origin.kind != ORRE_XD_ORIGIN_FSYS) return NULL;
    NSString *index = [NSString stringWithFormat:@"%s/%08X", origin.archive, origin.resource];
    OrreXdTextOrigin nameOrigin = {0};
    NSData *source = _origins[[NSValue valueWithPointer:bank]];
    if (source) [source getBytes:&nameOrigin length:sizeof nameOrigin];
    NSString *item = [NSString stringWithFormat:@"%@/%u/%u/%u/%s/%08X",
                      index, row, key, nameOrigin.kind, nameOrigin.archive, nameOrigin.resource];
    NSValue *cached = _trainerNames[item];
    if (cached) return cached.pointerValue;
    NSArray<NSData *> *decks = [self trainerDeck:origin index:index];
    const uint32_t localized = orre_xd_trainer_name_key(decks.firstObject.bytes, decks.firstObject.length,
        decks.lastObject.bytes, decks.lastObject.length, row, key);
    BOOL sawUnchanged = NO;
    NSData *text = localized
        ? [self trainerNameText:localized preferred:nameOrigin original:original sawUnchanged:&sawUnchanged] : nil;
    if (!text && localized && nameOrigin.kind)
        text = [self trainerNameText:localized preferred:(OrreXdTextOrigin){0}
                          original:original sawUnchanged:&sawUnchanged];
    const BOOL virtualTrainer = localized == 0x1991 && key == 0x1991;
    BOOL phonetic = NO;
    if (virtualTrainer && !kanaInTrainerName(text)) {
        NSData *kana = kanaTrainerName(text, original);
        if (kana) {
            text = kana;
            phonetic = YES;
        }
    }
    void *name = text ? orre_xd_official_text_alloc(text.bytes, text.length) : NULL;
    NSString *reason = name ? (phonetic ? @"照合したローマ字名から実行時にカナ表記を生成" : @"日本版の名前") :
        !decks ? @"同じデッキを照合できない" :
        !localized ? @"同じ行のトレーナー種別・モデル・元のキーを照合できない" :
        sawUnchanged ? @"同じ番号の候補は実行版と同じ表記" :
        @"同じ番号の名前が見つからない、または名前欄に収まらない";
    if (_trainerNames.count < 24) {
        NSString *trace = [NSString stringWithFormat:@"名前表 DECK/DTNR｜%@ ／ 行 %u ／ 英キー %04X ／ 日キー %04X ／ %@",
                           index, row, key, localized, reason];
        orre_xd_startup_diagnostic(trace.UTF8String);
    }
    if (name || !virtualTrainer) _trainerNames[item] = [NSValue valueWithPointer:name];
    @synchronized (self) {
        if (name) ++_trainerNamesApplied;
        else ++_trainerNamesFallback;
    }
    return name;
}

- (void)replaceTitleImages:(const OrreXdTextOrigin *)origin data:(void *)data extent:(size_t)size {
    uint8_t *english = NULL;
    size_t englishSize, japaneseSize;
    uint8_t *japanese = orre_xd_paired_member(_jp, _us, origin->archive, origin->resource,
                                             &english, &englishSize, &japaneseSize);
    OrreXdTitleImageReport report = {0};
    NSString *reason = nil;
    if (!japanese) reason = @"同名・同形式のメンバーを照合できない";
    else if (englishSize > size) reason = @"実行版の領域サイズ不一致";
    else {
        OrreXdTitleImageResult result = orre_xd_title_images(data, size, english, englishSize, japanese, japaneseSize, &report);
        if (result == ORRE_TITLE_IMAGE_LAYOUT) reason = @"実行版の画像目録を確認できない";
        if (result == ORRE_TITLE_IMAGE_COUNT) reason = @"日本版の画像目録を確認できない";
    }
    free(english);
    free(japanese);
    NSMutableString *line = [NSMutableString stringWithFormat:@"GXXJ01 絵｜タイトル %08X ／ 差し替え %u枚 ／ 英語のまま %u枚",
        origin->resource, report.replaced, report.english_count - report.replaced];
    if (reason) [line appendFormat:@" ／ %@", reason];
    NSArray<NSString *> *results = @[@"対応する描画用途・形式・縦横比なし", @"対応候補が複数",
        @"描画形式・画像範囲または拡縮条件の不一致", @"同じ画像の差し替え",
        @"絵と塗り図形を差し替え", @"寸法変更：図形との対応・領域またはGSWの互換性を確認できない",
        @"互換性を確認した日本版タイトルGSW", @"実行版の図形へ合わせて拡縮",
        @"拡縮不可：テクスチャ形式またはパレット形式が異なる", @"拡縮不可：画像領域を検証できない"];
    for (unsigned version = 0; version < 2; ++version) {
        const unsigned count = version ? report.japanese_count : report.english_count;
        const OrreXdTitleImageInfo *catalog = version ? report.japanese : report.english;
        for (unsigned i = 0; i < count; ++i) {
            const OrreXdTitleImageInfo *image = &catalog[i];
            [line appendFormat:@"\nタイトル絵 %@ %04X ／ tag %u 形式 %02X ／ %u×%u",
                version ? @"日" : @"英", image->id, image->tag, image->format, image->width, image->height];
            if (image->fills)
                [line appendFormat:@" ／ 図形 %04X ほか塗り %u箇所", image->shape, image->fills];
            else [line appendString:@" ／ 参照図形未特定"];
            if (!version) {
                [line appendFormat:@" ／ %@", results[image->result]];
                if (image->matched_id) [line appendFormat:@" 日%04X", image->matched_id];
            }
        }
    }
    @synchronized (self) { _titleImageSummary = [line copy]; }
}

- (OfficialDrawRange)drawRangeAt:(const void *)cursor {
    const uintptr_t address = (uintptr_t)cursor;
    if (address - _lastDrawRange.start < _lastDrawRange.length) return _lastDrawRange;
    const OfficialDrawRange *ranges = _officialDrawRanges.bytes;
    NSUInteger lo = 0, hi = _officialDrawRanges.length / sizeof *ranges;
    while (lo < hi) {
        const NSUInteger mid = lo + (hi - lo) / 2;
        if (address < ranges[mid].start) hi = mid;
        else if (address - ranges[mid].start >= ranges[mid].length) lo = mid + 1;
        else return ranges[mid];
    }
    return (OfficialDrawRange){0};
}

- (void)recordDrawAt:(const void *)cursor {
    if ((uintptr_t)cursor - _lastDrawRange.start < _lastDrawRange.length) return;
    const OfficialDrawRange range = [self drawRangeAt:cursor];
    if (range.length) @synchronized (self) { _lastDrawRange = range; }
}

typedef struct {
    __unsafe_unretained NSMutableSet<NSString *> *codes;
} MissingOfficialGlyphs;

static void recordMissingGlyph(void *context, unsigned font, unsigned code) {
    MissingOfficialGlyphs *glyphs = context;
    if (orre_xd_native_official_glyph_width(font, code) <= 0 && glyphs->codes.count < 65536)
        [glyphs->codes addObject:[NSString stringWithFormat:@"%u/%u", font, code]];
}

static NSString *controlDifferenceLabel(const OrreXdControlDifference *difference) {
    if (difference->malformed) return @"制御形式不正";
    NSMutableString *label = [NSMutableString stringWithString:@"制御不一致（英→日）"];
    for (unsigned code = 0; code < ORRE_XD_CONTROL_COUNT; ++code) {
        if (difference->original[code] != difference->candidate[code])
            [label appendFormat:@" %02X:%u→%u", code, difference->original[code], difference->candidate[code]];
        else if (difference->arguments_differ[code]) [label appendFormat:@" %02X:引数違い", code];
    }
    return label;
}

- (void *)translateKey:(uint32_t)key font:(unsigned)font source:(const uint8_t *)source extent:(size_t)extent
                   box:(OrreXdTextBox)box bank:(const void *)bank {
    OrreXdTextOrigin origin = {0};
    NSData *registered = _origins[[NSValue valueWithPointer:bank]];
    if (registered) [registered getBytes:&origin length:sizeof origin];
    const unsigned kind = origin.kind;
    __attribute__((objc_precise_lifetime)) NSData *fromDisc = _jp ? [self officialBankFor:origin key:key font:font] : nil;
    OrreXdMessageSource entry;
    OrreXdJapaneseWidths widths = {0};
    unsigned issue = _jp ? OfficialMissing : OfficialNone;
    NSString *reason = kind ? @"該当バンク・番号なし、または出所内で重複" : @"出所未確定";
    void *output = NULL;
    if (fromDisc && orre_xd_official_message(fromDisc.bytes, fromDisc.length, key, &entry)) {
        OrreXdControlDifference difference;
        const BOOL same = orre_xd_official_same_controls(source, extent, entry.bytes, entry.length + 2, &difference);
        if (!same && !(orre_xd_official_move_type_difference(key, font, &difference) && orre_xd_native_move_type_ready())) {
            issue = OfficialControls;
            reason = controlDifferenceLabel(&difference);
        } else {
            const OrreXdJapaneseResult fit = orre_xd_official_layout(entry.bytes, entry.length + 2, font,
                                                                   orre_xd_native_official_glyph_width, box, &widths);
            if (fit == ORRE_XD_JP_GLYPH) {
                issue = OfficialGlyph;
                reason = @"表示に使える字形なし";
                @synchronized (self) {
                    MissingOfficialGlyphs glyphs = {_missingGlyphs};
                    orre_xd_japanese_glyphs(entry.bytes, entry.length + 2, font, recordMissingGlyph, &glyphs);
                }
            } else if (fit == ORRE_XD_JP_OK) {
                NSData *text = [NSData dataWithBytes:entry.bytes length:entry.length + 2];
                unsigned spacing = 0;
                if (widths.line_over && box.lines && box.kind != ORRE_TEXT_BUTTON) {
                    NSMutableData *wrap = [NSMutableData dataWithLength:text.length + 96];
                    const size_t reflowed = orre_xd_official_reflow(entry.bytes, text.length, font,
                        orre_xd_native_official_glyph_width, box, wrap.mutableBytes, wrap.length, &spacing);
                    if (reflowed) {
                        wrap.length = reflowed;
                        text = wrap;
                        orre_xd_official_layout(text.bytes, text.length, font, orre_xd_native_official_glyph_width, box, &widths);
                    }
                }
                NSArray *identity = @[@(key), @(font), @(spacing), text];
                output = [_officialText[identity] pointerValue];
                if (!output) {
                    output = orre_xd_official_text_alloc(text.bytes, text.length);
                    if (output) {
                        _officialText[identity] = [NSValue valueWithPointer:output];
                        const OfficialDrawRange added = {(uintptr_t)output, text.length, key, font, spacing};
                        [_officialDrawRanges appendBytes:&added length:sizeof added];
                    }
                }
                if (output) [self sampleDialogue:entry origin:registered box:box];
                issue = output ? OfficialNone : OfficialAllocation;
                reason = output ? nil : @"文章用メモリー上限";
                if (output && (widths.line_over || widths.line_count_over) && !spacing) {
                    issue = OfficialWide;
                    reason = [NSString stringWithFormat:@"はみ出し（表示継続）枠 %u px／実測 %u px／超過 %u px・%u行",
                              widths.limit, widths.translated, widths.line_over, widths.line_count_over];
                }
            } else {
                issue = OfficialControls;
                reason = @"正式文の制御形式不正";
            }
        }
    }
    void *fallback = output ? NULL : [self translatePackKey:key font:font source:source extent:extent box:box];
    @synchronized (self) {
        const NSUInteger item = ((NSUInteger)key << 1) | font;
        if (issue != OfficialNone) {
            NSNumber *group = @(kind * OfficialIssueCount + issue);
            NSMutableIndexSet *reported = _reportedOfficialIDs[group];
            if (!reported) _reportedOfficialIDs[group] = reported = [NSMutableIndexSet indexSet];
            if (![reported containsIndex:item]) {
                [reported addIndex:item];
                ++_officialIssues[kind][issue];
                NSNumber *index = @(issue);
                NSMutableArray *examples = _officialExamples[index];
                if (!examples) _officialExamples[index] = examples = [NSMutableArray array];
                if (examples.count < 30)
                    [examples addObject:[NSString stringWithFormat:@"%@ %@", itemLabel(item), reason]];
            }
        }
        if (output) {
            if (!_officialSelectedIDs[kind]) _officialSelectedIDs[kind] = [NSMutableIndexSet indexSet];
            [_officialSelectedIDs[kind] addIndex:item];
        }
        return orre_xd_count_translation(output, fallback, _selected[kind]);
    }
}

- (NSString *)officialSummaryWithIDs:(BOOL)includeIDs {
    if (!_jp) return nil;
    @synchronized (self) {
        NSString *summary = [self selectionSummaryWithIDs:includeIDs];
        return _dialogueSummary ? [summary stringByAppendingFormat:@"\n%@", _dialogueSummary] : summary;
    }
}

- (NSString *)selectionSummaryWithIDs:(BOOL)includeIDs {
    @synchronized (self) {
        NSMutableString *summary = [NSMutableString stringWithFormat:@"最後に描画した正式文 %@", _lastDrawRange.length ?
            itemLabel(((NSUInteger)_lastDrawRange.key << 1) | _lastDrawRange.font) : @"なし"];
        if (_jp) [summary appendFormat:
            @"\nGXXJ01 字形｜採用束 %zu（記録上限外 %zu）／ f0 %zu字・f1 %zu字 ／ 使用時の欠字 %lu字",
            _officialFonts.adopted_sources, _officialFonts.sources_omitted, _officialFonts.found[0], _officialFonts.found[1],
            (unsigned long)_missingGlyphs.count];
        if (_jp && includeIDs) {
            [summary appendString:@"\nGXXJ01 字形候補（最大10束、形式欄はヘッダー+2の値）"];
            unsigned emitted = 0;
            for (unsigned pass = 0; pass < 3 && emitted < 10; ++pass) {
                for (size_t i = 0; i < _officialFonts.source_count && emitted < 10; ++i) {
                    const OrreXdFontSource *source = &_officialFonts.sources[i];
                    const unsigned rank = source->rejection ? 2 : source->used[0] || source->used[1] ? 0 : 1;
                    if (rank != pass) continue;
                    NSString *file = [NSString stringWithUTF8String:source->file] ?:
                        [NSString stringWithCString:source->file encoding:NSShiftJISStringEncoding] ?: @"名前の復号不可";
                    [summary appendFormat:@"\n%@ セクション %d／メンバー %d／束 %d +0x%X ／ %u字 ／ セル %ux%u ／ 形式欄 %04X ／ 先頭 %04X ／ 使用 f0 %zu・f1 %zu",
                        file, source->section, source->member, source->bank, source->offset, source->entries,
                        source->cell_width, source->cell_height, source->format, source->first_code, source->used[0], source->used[1]];
                    if (source->rejection) {
                        NSArray *reasons = @[@"", @"字形コード順", @"字形寸法または空白のみ", @"画像の範囲"];
                        [summary appendFormat:@" ／ 除外 %@", reasons[source->rejection]];
                    }
                    ++emitted;
                }
            }
        }
        if (includeIDs && _jp)
            [summary appendFormat:@"\n%@", _titleImageSummary ?: @"GXXJ01 絵｜タイトル未照合"];
        if (includeIDs && _jp)
            [summary appendFormat:@"\nGXXJ01 名前表 DECK/DTNR｜差し替え %lu件 ／ 従来の名前 %lu件",
                (unsigned long)_trainerNamesApplied, (unsigned long)_trainerNamesFallback];
        NSArray *origins = @[@"出所未確定", @"DOL", @"common_rel", @"FSYS"];
        for (unsigned kind = 0; kind < origins.count; ++kind) {
            const uint64_t *chosen = _selected[kind], *issues = _officialIssues[kind];
            if (!chosen[0] && !chosen[1] && !chosen[2] && kind) continue;
            [summary appendFormat:@"\n%@｜正式文 %llu（%lu ID）／ 自前パック %llu ／ 英語 %llu",
                origins[kind], (unsigned long long)chosen[ORRE_XD_TEXT_OFFICIAL],
                (unsigned long)_officialSelectedIDs[kind].count,
                (unsigned long long)chosen[ORRE_XD_TEXT_PACK], (unsigned long long)chosen[ORRE_XD_TEXT_ENGLISH]];
            if (includeIDs && _jp) [summary appendFormat:
                @"\n  正式文の判定（出所別のID数）｜制御不一致 %llu ／ 該当なし %llu ／ はみ出し %llu ／ 欠字 %llu ／ 格納不可 %llu",
                (unsigned long long)issues[OfficialControls], (unsigned long long)issues[OfficialMissing],
                (unsigned long long)issues[OfficialWide], (unsigned long long)issues[OfficialGlyph],
                (unsigned long long)issues[OfficialAllocation]];
        }
        if (includeIDs)
            for (NSNumber *kind in @[@(OfficialControls), @(OfficialMissing), @(OfficialWide), @(OfficialGlyph), @(OfficialAllocation)])
                if (_officialExamples[kind].count)
                    [summary appendFormat:@"\n%@", [_officialExamples[kind] componentsJoinedByString:@"\n"]];
        return summary;
    }
}

- (NSString *)summaryWithItemIDs:(BOOL)includeIDs {
    @synchronized (self) {
        NSMutableString *summary = [[self selectionSummaryWithIDs:includeIDs] mutableCopy];
        [summary appendFormat:@"\n%@", self.fontStatus];
        if (includeIDs) {
            [self appendFontDiagnostics:summary];
            if (_sourceComparisons.count) {
                [summary appendString:@"\n原文照合の差分（先着10項目、位置は0始まり）"];
                for (NSNumber *item in [[_sourceComparisons allKeys] sortedArrayUsingSelector:@selector(compare:)])
                    [summary appendFormat:@"\n%@", _sourceComparisons[item]];
            }
            if (_widthComparisons.count) {
                [summary appendString:@"\n実測行幅（自前パック、最大128項目）"];
                for (NSNumber *item in [[_widthComparisons allKeys] sortedArrayUsingSelector:@selector(compare:)])
                    [summary appendFormat:@"\n%@", _widthComparisons[item]];
            }
            if (_widthGlyphOrder.count) {
                [summary appendString:@"\n行幅超過の字ごとの幅（先着10項目、字順/f: px / X=XD字形・J=GC6J01補助字形・S=空白送り・O=GXXJ01字形）"];
                for (NSNumber *item in _widthGlyphOrder)
                    [summary appendFormat:@"\n%@", _widthGlyphs[item]];
            }
            NSArray<NSNumber *> *fitReasons = @[@(ORRE_XD_JP_ORIGINAL_GLYPH), @(ORRE_XD_JP_GLYPH), @(ORRE_XD_JP_WIDTH)];
            for (NSNumber *reason in fitReasons) {
                NSIndexSet *items = _fallback[reason];
                if (!items.count) continue;
                [summary appendFormat:@"\n自前パックで%@になったID", reasonLabel(reason)];
                [items enumerateIndexesUsingBlock:^(NSUInteger item, BOOL *stop) {
                    if (summary.length > 54000) { *stop = YES; return; }
                    [summary appendFormat:@" %@", itemLabel(item)];
                }];
            }
            if (_unlisted.count) {
                [summary appendString:@"\n訳文なしのID（最大128件）"];
                __block unsigned recorded = 0;
                [_unlisted enumerateIndexesUsingBlock:^(NSUInteger item, BOOL *stop) {
                    if (recorded++ == 128) { *stop = YES; return; }
                    [summary appendFormat:@" %@", itemLabel(item)];
                }];
            }
        }
        return summary;
    }
}
@end
