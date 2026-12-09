#import "xd_text_pack.h"
#import "xd_text_pack_store.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "FAIL: XD text pack line %d\n", __LINE__); return 1; } \
    ++checks; \
} while (0)

static NSString * const FirstHash = @"76b0026a3fc36bc1b205f3b78043ee43953778c52964a587525f3cec4dc35e81";
static NSString * const SecondHash = @"39debcac7e452777d2c18462a759890830db0888c0c0e27847f6acb0a4765b85";

static NSDictionary *Entry(NSString *context, NSString *hash, NSString *text) {
    return @{@"group": @17, @"font": @0, @"key": @1234, @"contexts": @[context],
             @"source_sha256": hash, @"jp": text};
}

static NSMutableDictionary *Pack(NSArray *entries) {
    return [@{@"schema": @1, @"format": @"orre-xd-independent-text", @"pack_id": @"fixture.d023",
              @"version": @"0.1.0", @"locale": @"ja-JP", @"translation_kind": @"INDEPENDENT_NOT_OFFICIAL",
              @"target": @{@"game_id": @"GXXE01", @"disc_number": @0, @"revision": @0, @"region": @"US"},
              @"source_hash_encoding": @"GC_MESSAGE_BYTES_WITHOUT_TERMINATOR",
              @"font_recipe": @{@"source_game": @"GC6J01", @"generation": @"ON_DEVICE_REQUIRED",
                                @"codepoints_by_font": @{@"0": @[@0x3042, @0x3044, @0x3046, @0x6210, @0x5408],
                                                         @"1": @[]}},
              @"status": @"fixture", @"entries": entries} mutableCopy];
}

static NSData *JSON(NSDictionary *dictionary) {
    return [NSJSONSerialization dataWithJSONObject:dictionary options:0 error:NULL];
}

static NSString *Lookup(OrreXdTextPack *pack, NSString *context, NSData *original) {
    return [pack translationForContext:context group:17 font:0 key:1234 originalBytes:original];
}

int main(void) {
    @autoreleasepool {
        unsigned checks = 0;
        // Authored GC-style bytes for two distinct messages including a control opcode.
        static const uint8_t first[] = {0, 0x41, 0xff, 0xff, 2, 0, 0x42, 0, 0};
        static const uint8_t second[] = {0, 0x43, 0xff, 0xff, 2, 0, 0x44};
        NSData *sourceA = [NSData dataWithBytes:first length:sizeof(first) - 2];
        NSData *sourceB = [NSData dataWithBytes:second length:sizeof(second)];
        NSData *sourceWithTerminator = [NSData dataWithBytes:first length:sizeof(first)];
        NSString *archive = @"fixture.fsys/message";
        NSDictionary *firstRow = Entry(@"main.dol", FirstHash, @"合成あ{clear}");
        NSDictionary *archiveRow = Entry(archive, FirstHash, @"合成い{clear}");
        NSDictionary *variantRow = Entry(@"main.dol", SecondHash, @"合成う{clear}");
        NSMutableDictionary *document = Pack(@[firstRow, archiveRow, variantRow]);
        NSData *valid = [NSJSONSerialization dataWithJSONObject:document options:NSJSONWritingPrettyPrinted error:NULL];
        NSError *error = nil;
        OrreXdTextPack *pack = [OrreXdTextPack packWithData:valid error:&error];
        CHECK(pack && !error && pack.entryCount == 3);
        CHECK([pack.packID isEqualToString:@"fixture.d023"] && [pack.version isEqualToString:@"0.1.0"]);
        CHECK([pack.codepointsByFont[@0] containsObject:@0x3042] && !pack.codepointsByFont[@1].count);
        CHECK([Lookup(pack, @"main.dol", sourceA) isEqual:firstRow[@"jp"]]);
        const uint8_t bank[] = {
            0, 17, 0, 0, 0, 1, 'e', 'n', 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 4, 0xd2, 0, 0, 0, 24,
            0, 0x41, 0xff, 0xff, 2, 0, 0x42, 0, 0
        };
        const uint32_t combined = 17u << 20 | 1234u;
        NSData *bankData = [NSData dataWithBytes:bank length:sizeof(bank)];
        const uint8_t expected[] = {0x08, 0x54, 0x10, 0x62, 0x42, 0x30, 0xff, 0xff, 2, 0, 0};
        NSData *translated = [pack guestTranslationForBank:bankData context:@"main.dol" combinedKey:combined];
        CHECK([translated isEqualToData:[NSData dataWithBytes:expected length:sizeof(expected)]]);
        BOOL ambiguous = NO;
        const uint8_t guest[] = {0x54, 0x08, 0x62, 0x10, 0x30, 0x46, 0xff, 0xff, 2, 0, 0};
        NSData *live = [pack guestTranslationForKey:combined font:0 originalBytes:sourceB ambiguous:&ambiguous];
        CHECK([live isEqualToData:[NSData dataWithBytes:guest length:sizeof(guest)]] && !ambiguous);
        CHECK(![pack guestTranslationForKey:combined font:0 originalBytes:sourceA ambiguous:&ambiguous] && ambiguous);
        CHECK([[pack sourceComparisonForKey:combined font:0 originalBytes:sourceB] containsString:SecondHash]);
        CHECK(![pack guestTranslationForBank:bankData context:@"common_rel" combinedKey:combined]);
        CHECK(![pack guestTranslationForBank:bankData context:@"main.dol" combinedKey:combined + 1]);
        NSData *truncated = [NSData dataWithBytes:bank length:sizeof(bank) - 1];
        CHECK(![pack guestTranslationForBank:truncated context:@"main.dol" combinedKey:combined]);
        const uint8_t adjacent[] = {
            0, 17, 0, 0, 0, 2, 'e', 'n', 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 4, 0xd2, 0, 0, 0, 32,
            0, 0, 4, 0xd3, 0, 0, 0, 39,
            0, 0x41, 0xff, 0xff, 2, 0, 0x42, 0, 0
        };
        NSData *adjacentBank = [NSData dataWithBytes:adjacent length:sizeof(adjacent)];
        CHECK(![pack guestTranslationForBank:adjacentBank context:@"main.dol" combinedKey:combined]);
        CHECK([Lookup(pack, archive, sourceA) isEqual:archiveRow[@"jp"]]);
        CHECK([Lookup(pack, @"main.dol", sourceB) isEqual:variantRow[@"jp"]]);
        CHECK(!Lookup(pack, archive, sourceB));
        CHECK(!Lookup(pack, @"common_rel", sourceA));
        CHECK(!Lookup(pack, @"main.dol", sourceWithTerminator));
        CHECK(![pack translationForContext:@"main.dol" group:18 font:0 key:1234 originalBytes:sourceA]);
        CHECK(![pack translationForContext:@"main.dol" group:17 font:1 key:1234 originalBytes:sourceA]);
        CHECK(![pack translationForContext:@"main.dol" group:17 font:0 key:1235 originalBytes:sourceA]);

        NSArray *invalidEntries = @[
            @[firstRow, Entry(@"main.dol", FirstHash, @"合成い{clear}")],
            @[Entry(@"fixture.fsys/../message", FirstHash, @"合成あ{clear}")],
            @[Entry(@"/fixture.fsys/message", FirstHash, @"合成あ{clear}")],
            @[Entry(@"fixture.fsys\\message", FirstHash, @"合成あ{clear}")],
            @[Entry(archive, @"0000", @"合成あ{clear}")],
            @[Entry(archive, FirstHash, @"合成あ{clear")],
            @[Entry(archive, FirstHash, @"合成あ{07:03}")],
            @[Entry(archive, FirstHash, @"合成あ{07:04}")],
            @[Entry(archive, FirstHash, [@"あ" stringByPaddingToLength:8193 withString:@"あ" startingAtIndex:0])],
        ];
        for (NSArray *entries in invalidEntries) {
            error = nil;
            CHECK(![OrreXdTextPack packWithData:JSON(Pack(entries)) error:&error] && error);
        }
        NSMutableDictionary *row = [firstRow mutableCopy];
        row[@"original"] = @"Synthetic forbidden field";
        CHECK(![OrreXdTextPack packWithData:JSON(Pack(@[row])) error:NULL]);
        [row removeObjectForKey:@"original"];
        row[@"font"] = @YES;
        CHECK(![OrreXdTextPack packWithData:JSON(Pack(@[row])) error:NULL]);
        NSMutableDictionary *changed = [document mutableCopy];
        changed[@"original"] = @"Synthetic forbidden field";
        CHECK(![OrreXdTextPack packWithData:JSON(changed) error:NULL]);
        [changed removeObjectForKey:@"original"];
        changed[@"locale"] = @"en-US";
        CHECK(![OrreXdTextPack packWithData:JSON(changed) error:NULL]);
        changed[@"locale"] = @"ja-JP";
        changed[@"target"] = @{@"game_id": @"GC6E01", @"disc_number": @0, @"revision": @0, @"region": @"US"};
        CHECK(![OrreXdTextPack packWithData:JSON(changed) error:NULL]);
        changed[@"target"] = document[@"target"];
        NSMutableDictionary *recipe = [document[@"font_recipe"] mutableCopy];
        recipe[@"font_bitmap"] = @"fixture";
        changed[@"font_recipe"] = recipe;
        CHECK(![OrreXdTextPack packWithData:JSON(changed) error:NULL]);
        CHECK(![OrreXdTextPack packWithData:[NSMutableData dataWithLength:OrreXdTextPackMaxBytes + 1] error:NULL]);

        NSURL *directory = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
            URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
        NSFileManager *files = NSFileManager.defaultManager;
        CHECK([files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:NULL]);
        NSURL *root = [directory URLByAppendingPathComponent:@"store" isDirectory:YES];
        NSURL *input = [directory URLByAppendingPathComponent:@"fixture.json"];
        CHECK([files createDirectoryAtURL:root withIntermediateDirectories:NO attributes:nil error:NULL]);
        NSURL *colosseumSelection = [root URLByAppendingPathComponent:@"active-language-pack.json"];
        NSData *colosseumFixture = JSON(@{@"fixture": @YES});
        CHECK([colosseumFixture writeToURL:colosseumSelection atomically:YES]);
        OrreXdTextPackStore *store = [[OrreXdTextPackStore alloc] initWithRoot:root];
        // Identity metadata exercises the pinned revision predicate without access to a disc.
        OrreDiscRevision revision = {.game_id = "GXXE01", .dol_size = 256,
            .dol_sha1 = {0xff,0x9e,0x75,0x2e,0xad,0x99,0x14,0xaf,0x0b,0x36,
                         0x3a,0xe6,0xc8,0x31,0xa3,0x4c,0xcc,0xe1,0x89,0xd2}};
        OrreDiscRevision wrongRevision = revision;
        wrongRevision.dol_sha1[0] ^= 1;
        CHECK(orre_disc_revision_is_pinned_xd(&revision) && !orre_disc_revision_is_pinned_xd(&wrongRevision));
        CHECK(![store activeForRevision:&revision error:NULL]);
        CHECK([valid writeToURL:input atomically:YES]);
        error = nil;
        CHECK(![store importFromURL:input revision:&wrongRevision error:&error] && error);
        error = nil;
        CHECK([store importFromURL:input revision:&revision error:&error] && !error);
        OrreXdTextPackStore *reopened = [[OrreXdTextPackStore alloc] initWithRoot:root];
        CHECK([Lookup([reopened activeForRevision:&revision error:NULL], archive, sourceA) isEqual:archiveRow[@"jp"]]);
        CHECK(![reopened activeForRevision:&wrongRevision error:NULL]);
        NSNumber *excluded = nil;
        NSURL *xdFolder = [root URLByAppendingPathComponent:@"xd-text-packs" isDirectory:YES];
        CHECK([xdFolder getResourceValue:&excluded forKey:NSURLIsExcludedFromBackupKey error:NULL] && excluded.boolValue);
        NSURL *active = [xdFolder URLByAppendingPathComponent:@"active.json"];
        CHECK([active getResourceValue:&excluded forKey:NSURLIsExcludedFromBackupKey error:NULL] && excluded.boolValue);
        NSData *saved = [NSData dataWithContentsOfURL:active];
        CHECK(saved.length > 0 && saved.length < valid.length);
        CHECK([[NSJSONSerialization JSONObjectWithData:saved options:0 error:NULL] isEqual:document]);

        CHECK([JSON(changed) writeToURL:input atomically:YES]);
        CHECK(![store importFromURL:input revision:&revision error:NULL]);
        CHECK([[[reopened activeForRevision:&revision error:NULL] version] isEqual:@"0.1.0"]);
        document[@"version"] = @"0.1.1";
        CHECK([JSON(document) writeToURL:input atomically:YES]);
        __block BOOL reachedCommitCheck = NO;
        error = nil;
        CHECK(![store importFromURL:input revision:&revision beforeActivation:^BOOL{
            reachedCommitCheck = YES;
            return NO;
        } error:&error]);
        CHECK(reachedCommitCheck && error);
        CHECK([[[reopened activeForRevision:&revision error:NULL] version] isEqual:@"0.1.0"]);

        NSURL *alias = [directory URLByAppendingPathComponent:@"alias.json"];
        CHECK([files createSymbolicLinkAtURL:alias withDestinationURL:input error:NULL]);
        CHECK(![store importFromURL:alias revision:&revision error:NULL]);
        CHECK([[[reopened activeForRevision:&revision error:NULL] version] isEqual:@"0.1.0"]);
        CHECK([[[store importFromURL:input revision:&revision error:NULL] version] isEqual:@"0.1.1"]);
        CHECK([[[reopened activeForRevision:&revision error:NULL] version] isEqual:@"0.1.1"]);
        CHECK([[NSData dataWithContentsOfURL:colosseumSelection] isEqual:colosseumFixture]);
        CHECK([[files contentsOfDirectoryAtURL:xdFolder includingPropertiesForKeys:@[] options:0 error:NULL] count] == 1);
        CHECK([files removeItemAtURL:directory error:NULL]);
        printf("PASS: XD text pack %u checks\n", checks);
        return 0;
    }
}
