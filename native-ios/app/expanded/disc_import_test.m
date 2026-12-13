// Mac Foundation host test. All disk contents are self-authored tiny fixtures.
// The small-image exception and fault injection are compiled out of the app.
#include "disc_import.m"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL: disc transaction line %d\n",__LINE__); return 1; } ++checks; } while(0)

static NSData *FixtureMember(OrreDiscReader *reader) {
    OrreDiscFile file;
    unsigned char bytes[4];
    if (!orre_disc_reader_find(reader,"fixture.dat",&file) || file.directory || file.size!=sizeof(bytes) ||
        !orre_disc_reader_read_file(reader,file.entry,0,bytes,sizeof(bytes))) return nil;
    return [NSData dataWithBytes:bytes length:sizeof(bytes)];
}

int main(int argc,char **argv) { @autoreleasepool {
    if (argc!=2) return 2;
    unsigned checks=0; NSError *error=nil;
    NSURL *base=[[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    NSURL *support=[base URLByAppendingPathComponent:@"support" isDirectory:YES];
    NSURL *documents=[base URLByAppendingPathComponent:@"documents" isDirectory:YES];
    OrreDiscStore *store=[[OrreDiscStore alloc] initWithSupport:support documents:documents];
    NSArray<NSURL *> *empty = [store candidates:&error];
    CHECK(empty && !empty.count && !error);
    CHECK(![store inspectLanguageSource:&error] && !error);
    setenv("ORRE_TEST_DISC_FAULT","backup",1);
    CHECK(![store candidates:&error] && error);
    unsetenv("ORRE_TEST_DISC_FAULT");
    error=nil;
    empty = [store candidates:&error];
    CHECK(empty && !empty.count && !error);
    NSData *fixture=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
    CHECK(fixture.length>0);
    NSMutableData *xdFixture=[fixture mutableCopy];
    memcpy(xdFixture.mutableBytes,"GXXE01",6);
    NSURL *source=[store.inbox URLByAppendingPathComponent:@"dummy.iso"];
    CHECK([xdFixture writeToURL:source options:NSDataWritingWithoutOverwriting error:&error]);
    CHECK([[store candidates:&error].firstObject.lastPathComponent isEqualToString:source.lastPathComponent] && !error);
    NSDictionary *first=[store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    CHECK([first[@"game_id"] isEqual:@"GXXE01"] && !error);
    CHECK([[store current:&error][@"sha256"] isEqual:first[@"sha256"]]);
    CHECK([[NSData dataWithContentsOfURL:source] isEqual:xdFixture]);
    for (NSString *fault in @[@"after-copy",@"after-move",@"before-commit"]) {
        setenv("ORRE_TEST_DISC_FAULT",fault.UTF8String,1); error=nil;
        CHECK(![store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
        CHECK([[store current:nil][@"directory"] isEqual:first[@"directory"]]);
    }
    unsetenv("ORRE_TEST_DISC_FAULT");
    setenv("ORRE_TEST_DISC_FAULT","backup",1); error=nil;
    CHECK(![store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    unsetenv("ORRE_TEST_DISC_FAULT");
    CHECK([[store current:nil][@"directory"] isEqual:first[@"directory"]]);
    NSProgress *cancelled=[NSProgress progressWithTotalUnitCount:1]; [cancelled cancel]; error=nil;
    CHECK(![store importURL:source progress:cancelled error:&error] && error);
    CHECK([[store current:nil][@"directory"] isEqual:first[@"directory"]]);
    NSMutableData *bad=[xdFixture mutableCopy]; ((unsigned char *)bad.mutableBytes)[7]=1;
    NSURL *broken=[store.inbox URLByAppendingPathComponent:@"wrong-revision.iso"];
    CHECK([bad writeToURL:broken options:0 error:nil]); error=nil;
    CHECK(![store importURL:broken progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    CHECK([[store current:nil][@"directory"] isEqual:first[@"directory"]]);
    NSURL *external=[base URLByAppendingPathComponent:@"outside.iso"];
    CHECK([fixture writeToURL:external options:0 error:nil]); error=nil;
    CHECK(![store importURL:external progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    CHECK([error.localizedDescription containsString:@"「ファイル」Appの「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」"]);
    NSURL *symlink=[store.inbox URLByAppendingPathComponent:@"link.iso"];
    CHECK([NSFileManager.defaultManager createSymbolicLinkAtURL:symlink withDestinationURL:external error:nil]); error=nil;
    CHECK(![store importURL:symlink progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    OrreDiscStore *reopened=[[OrreDiscStore alloc] initWithSupport:support documents:documents];
    NSDictionary *current=[reopened current:nil];
    CHECK([current[@"directory"] isEqual:first[@"directory"]]);
    for (NSURL *url in @[store.root,store.inbox,current[@"local_url"]]) {
        NSNumber *flag=nil; CHECK([url getResourceValue:&flag forKey:NSURLIsExcludedFromBackupKey error:nil] && flag.boolValue);
    }

    // Reopen a v1 installation exactly as an app update would find it.
    NSURL *legacy=[store.root URLByAppendingPathComponent:@"active.json"];
    NSURL *runtimeManifest=[store.root URLByAppendingPathComponent:@"active-xd.json"];
    NSURL *save=[support URLByAppendingPathComponent:@"test-save.bin"];
    NSData *saved=[@"fixture save" dataUsingEncoding:NSUTF8StringEncoding];
    CHECK([saved writeToURL:save options:0 error:nil]);
    NSMutableDictionary *old=[first mutableCopy];
    old[@"schema_version"]=@1;
    [old removeObjectsForKeys:@[@"role",@"disc_number"]];
    NSData *oldBytes=[NSJSONSerialization dataWithJSONObject:old options:0 error:nil];
    CHECK([oldBytes writeToURL:legacy options:0 error:nil]);
    CHECK([NSFileManager.defaultManager removeItemAtURL:runtimeManifest error:nil]);
    setenv("ORRE_TEST_DISC_FAULT","before-commit",1); error=nil;
    CHECK(![reopened current:&error] && error && !ReferenceExists(runtimeManifest));
    CHECK([[NSData dataWithContentsOfURL:legacy] isEqual:oldBytes]);
    unsetenv("ORRE_TEST_DISC_FAULT"); error=nil;
    current=[reopened current:&error];
    CHECK([current[@"schema_version"] isEqual:@2] && [current[@"role"] isEqual:@"runtime"] && !error);
    CHECK([current[@"directory"] isEqual:first[@"directory"]]);
    CHECK([[NSData dataWithContentsOfURL:legacy] isEqual:oldBytes]);
    CHECK([[NSData dataWithContentsOfURL:save] isEqual:saved]);
    CHECK(![reopened currentLanguageSource:&error] && !error);
    CHECK(![reopened currentColosseumComparison:&error] && !error);

    NSMutableData *jpFixture=[fixture mutableCopy];
    memcpy(jpFixture.mutableBytes,"GC6J01",6);
    memcpy((unsigned char *)jpFixture.mutableBytes+0x2400,"CD34",4);
    NSURL *jpSource=[store.inbox URLByAppendingPathComponent:@"jp-fixture.iso"];
    CHECK([jpFixture writeToURL:jpSource options:0 error:nil]);
    CHECK(![store importURL:jpSource progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    CHECK(![store importURL:source role:OrreDiscLanguageSource progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    CHECK([error.localizedDescription containsString:@"GXXE01"] && [error.localizedDescription containsString:@"GC6J01"]);
    error=nil;
    CHECK(![store importURL:source role:OrreDiscColosseumComparison progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    CHECK(![store importURL:jpSource role:OrreDiscColosseumComparison progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    NSDictionary *jp=[store importURL:jpSource role:OrreDiscLanguageSource progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    CHECK([jp[@"game_id"] isEqual:@"GC6J01"] && [jp[@"role"] isEqual:@"language-source"] && !error);
    NSDictionary *selected=[reopened currentLanguageSource:&error];
    CHECK([selected[@"directory"] isEqual:jp[@"directory"]] && !error);
    CHECK([[selected[@"local_url"] pathComponents] containsObject:@"language-sources"]);
    NSDictionary *inspected=[reopened inspectLanguageSource:&error];
    CHECK(!error && [inspected[@"game_id"] isEqual:@"GC6J01"] && [inspected[@"directory"] isEqual:jp[@"directory"]]);
    CHECK([inspected[@"filename"] isEqual:@"disc.iso"] && [inspected[@"original_filename"] isEqual:@"jp-fixture.iso"]);
    NSMutableData *xdJpFixture=[fixture mutableCopy];
    memcpy(xdJpFixture.mutableBytes,"GXXJ01",6);
    NSURL *xdJpURL=[store.inbox URLByAppendingPathComponent:@"xd-jp-fixture.iso"];
    CHECK([xdJpFixture writeToURL:xdJpURL options:0 error:nil]);
    CHECK(![store importURL:xdJpURL progress:nil error:&error] && error);
    CHECK(![store runtimeForGameID:@"GXXJ01" error:NULL]);
    error=nil;
    NSDictionary *xdJp=[store importURL:xdJpURL role:OrreDiscXdOfficialSource progress:nil error:&error];
    CHECK([xdJp[@"game_id"] isEqual:@"GXXJ01"] && [xdJp[@"role"] isEqual:@"xd-official-source"] && !error);
    CHECK([[reopened inspectOfficialXdSource:&error][@"directory"] isEqual:xdJp[@"directory"]] && !error);
    CHECK([[reopened inspectLanguageSource:&error][@"directory"] isEqual:jp[@"directory"]] && !error);
    CHECK([[reopened current:&error][@"directory"] isEqual:first[@"directory"]] && !error);
    NSURL *registeredFile=inspected[@"local_url"];
    NSMutableData *wrongDOL=[jpFixture mutableCopy];
    ((unsigned char *)wrongDOL.mutableBytes)[0x1100] ^= 1;
    CHECK([wrongDOL writeToURL:registeredFile options:0 error:nil]);
    inspected=[reopened inspectLanguageSource:&error];
    CHECK(error && [inspected[@"filename"] isEqual:@"disc.iso"] && [inspected[@"game_id"] isEqual:@"GC6J01"]);
    CHECK([jpFixture writeToURL:registeredFile options:0 error:nil]);
    error=nil;
    CHECK([reopened inspectLanguageSource:&error] && !error);
    NSData *runtimeBytes=[NSData dataWithContentsOfURL:runtimeManifest];
    CHECK(runtimeBytes && [[[reopened current:nil] objectForKey:@"directory"] isEqual:first[@"directory"]]);
    for (NSString *fault in @[@"backup",@"after-copy",@"after-move",@"before-commit"]) {
        setenv("ORRE_TEST_DISC_FAULT",fault.UTF8String,1); error=nil;
        CHECK(![store importURL:jpSource role:OrreDiscLanguageSource progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
        unsetenv("ORRE_TEST_DISC_FAULT");
        CHECK([[[store currentLanguageSource:nil] objectForKey:@"directory"] isEqual:jp[@"directory"]]);
        CHECK([[NSData dataWithContentsOfURL:runtimeManifest] isEqual:runtimeBytes]);
    }
    CHECK(![store importURL:jpSource role:OrreDiscLanguageSource progress:cancelled error:&error] && error);
    CHECK([[NSData dataWithContentsOfURL:save] isEqual:saved]);
    CHECK([[NSData dataWithContentsOfURL:selected[@"local_url"]] isEqual:jpFixture]);
    for (NSURL *url in @[[store directoryForRole:OrreDiscLanguageSource],selected[@"local_url"]]) {
        NSNumber *flag=nil; CHECK([url getResourceValue:&flag forKey:NSURLIsExcludedFromBackupKey error:nil] && flag.boolValue);
    }

    // A v1 Japanese selection becomes a source and keeps its original file.
    OrreDiscStore *oldJPStore=[[OrreDiscStore alloc] initWithSupport:[base URLByAppendingPathComponent:@"legacy-jp"] documents:documents];
    CHECK([oldJPStore prepare:nil]);
    NSMutableDictionary *oldJP=[jp mutableCopy];
    oldJP[@"schema_version"]=@1;
    [oldJP removeObjectsForKeys:@[@"role",@"disc_number"]];
    NSURL *oldFolder=[oldJPStore.root URLByAppendingPathComponent:oldJP[@"directory"] isDirectory:YES];
    CHECK([NSFileManager.defaultManager createDirectoryAtURL:oldFolder withIntermediateDirectories:NO attributes:nil error:nil]);
    NSURL *oldDisc=[oldFolder URLByAppendingPathComponent:oldJP[@"filename"]];
    CHECK([jpFixture writeToURL:oldDisc options:0 error:nil]);
    CHECK([[NSJSONSerialization dataWithJSONObject:oldJP options:0 error:nil]
        writeToURL:[oldJPStore.root URLByAppendingPathComponent:@"active.json"] options:0 error:nil]);
    error=nil;
    CHECK(![oldJPStore current:&error] && !error);
    CHECK([[[oldJPStore currentLanguageSource:&error] objectForKey:@"local_url"] isEqual:oldDisc] && !error);
    CHECK([oldJPStore importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && !error);
    CHECK([[[oldJPStore currentLanguageSource:&error] objectForKey:@"local_url"] isEqual:oldDisc] && !error);

    NSURL *comparisonURL=[store.inbox URLByAppendingPathComponent:@"us-comparison.iso"];
    CHECK([fixture writeToURL:comparisonURL options:0 error:nil]);
    CHECK(![store importURL:comparisonURL progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    CHECK(![store importURL:comparisonURL role:OrreDiscLanguageSource progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    NSDictionary *comparisonWrite=[store importURL:comparisonURL role:OrreDiscColosseumComparison
        progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    NSDictionary *comparison=[reopened currentColosseumComparison:&error];
    CHECK([comparison[@"game_id"] isEqual:@"GC6E01"] && [comparison[@"role"] isEqual:@"colosseum-comparison"] && !error);
    CHECK([comparison[@"directory"] isEqual:comparisonWrite[@"directory"]] &&
        [[NSData dataWithContentsOfURL:comparison[@"local_url"]] isEqual:fixture] &&
        [[NSData dataWithContentsOfURL:runtimeManifest] isEqual:runtimeBytes]);

    // Runtime title selection and both pack input references are independent.
    CHECK([[reopened selectedRuntime:&error][@"directory"] isEqual:first[@"directory"]] && !error);
    CHECK(![store selectRuntimeGameID:@"GC6E01" error:&error] && error);
    error=nil;
    NSDictionary *colosseum=[store importURL:comparisonURL role:OrreDiscColosseumRuntime
        progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    CHECK([colosseum[@"game_id"] isEqual:@"GC6E01"] && !error);
    CHECK([[reopened selectedRuntime:nil][@"game_id"] isEqual:@"GXXE01"]);
    CHECK([store selectRuntimeGameID:@"GC6E01" error:&error] && !error);
    CHECK([[reopened selectedRuntime:nil][@"directory"] isEqual:colosseum[@"directory"]]);
    CHECK([[reopened currentColosseumComparison:nil][@"directory"] isEqual:comparison[@"directory"]]);
    setenv("ORRE_TEST_DISC_FAULT","before-commit",1);
    CHECK(![store selectRuntimeGameID:@"GXXE01" error:&error] && error);
    CHECK([[reopened selectedRuntime:nil][@"game_id"] isEqual:@"GC6E01"]);
    unsetenv("ORRE_TEST_DISC_FAULT");
    error=nil;
    CHECK([store selectRuntimeGameID:@"GXXE01" error:&error] && !error);
    CHECK([store selectInstalledColosseumForComparison:&error] && !error);
    CHECK([[reopened currentColosseumComparison:nil][@"local_url"] isEqual:
        [reopened runtimeForGameID:@"GC6E01" error:nil][@"local_url"]]);
    CHECK([[reopened selectedRuntime:nil][@"directory"] isEqual:first[@"directory"]]);
    CHECK(![store selectRuntimeGameID:@"GC6J01" error:&error] && error);
    error=nil;
    CHECK([store importURL:comparisonURL role:OrreDiscColosseumComparison progress:[NSProgress progressWithTotalUnitCount:1] error:&error]);
    CHECK([[reopened runtimeForGameID:@"GC6E01" error:&error][@"directory"] isEqual:colosseum[@"directory"]] && !error);
    comparison=[reopened currentColosseumComparison:&error];

    // The old experimental US reference may coexist with the released XD reference.
    OrreDiscStore *bothLegacy=[[OrreDiscStore alloc] initWithSupport:[base URLByAppendingPathComponent:@"legacy-us"] documents:documents];
    CHECK([bothLegacy prepare:nil]);
    NSURL *oldUSFolder=[bothLegacy.root URLByAppendingPathComponent:comparisonWrite[@"directory"] isDirectory:YES];
    NSURL *oldXDFolder=[bothLegacy.root URLByAppendingPathComponent:old[@"directory"] isDirectory:YES];
    CHECK([NSFileManager.defaultManager createDirectoryAtURL:oldUSFolder withIntermediateDirectories:NO attributes:nil error:nil]);
    CHECK([NSFileManager.defaultManager createDirectoryAtURL:oldXDFolder withIntermediateDirectories:NO attributes:nil error:nil]);
    NSURL *oldUSDisc=[oldUSFolder URLByAppendingPathComponent:comparisonWrite[@"filename"]];
    CHECK([fixture writeToURL:oldUSDisc options:0 error:nil]);
    CHECK([xdFixture writeToURL:[oldXDFolder URLByAppendingPathComponent:old[@"filename"]] options:0 error:nil]);
    NSMutableDictionary *oldUS=[comparisonWrite mutableCopy];
    oldUS[@"role"]=@"runtime";
    NSData *oldUSReceipt=[NSJSONSerialization dataWithJSONObject:oldUS options:0 error:nil];
    NSURL *oldUSManifest=[bothLegacy.root URLByAppendingPathComponent:@"active-runtime.json"];
    CHECK([oldUSReceipt writeToURL:oldUSManifest options:0 error:nil]);
    CHECK([oldBytes writeToURL:[bothLegacy.root URLByAppendingPathComponent:@"active.json"] options:0 error:nil]);
    NSDictionary *migratedXD=[bothLegacy current:&error];
    CHECK([migratedXD[@"sha256"] isEqual:first[@"sha256"]] && !error);
    setenv("ORRE_TEST_DISC_FAULT","before-commit",1);
    CHECK(![bothLegacy currentColosseumComparison:&error] && error);
    CHECK([[NSData dataWithContentsOfURL:oldUSManifest] isEqual:oldUSReceipt]);
    unsetenv("ORRE_TEST_DISC_FAULT"); error=nil;
    NSDictionary *migratedUS=[bothLegacy currentColosseumComparison:&error];
    CHECK([migratedUS[@"local_url"] isEqual:oldUSDisc] && [migratedUS[@"sha256"] isEqual:comparison[@"sha256"]] && !error);
    CHECK([[NSData dataWithContentsOfURL:oldUSManifest] isEqual:oldUSReceipt] &&
        [[[bothLegacy current:&error] objectForKey:@"sha256"] isEqual:first[@"sha256"]] && !error);

    // The compiler exercises the read-only native readers with authored bytes.
    CHECK(![reopened currentLanguagePack:&error] && !error);
    __block unsigned compiledCount=0;
    __weak OrreDiscStore *weakStore=store;
    __block BOOL refusedConcurrent=NO;
    OrreLanguagePackCompiler compile=^NSDictionary *(OrreDiscReader *us, OrreDiscReader *jp, NSProgress *progress, NSError **problem) {
        NSData *original=FixtureMember(us), *japanese=FixtureMember(jp);
        if (![original isEqual:[@"AB12" dataUsingEncoding:NSUTF8StringEncoding]] ||
            ![japanese isEqual:[@"CD34" dataUsingEncoding:NSUTF8StringEncoding]]) {
            if (problem) *problem=DiscError(@"Fixture input mismatch");
            return nil;
        }
        ++compiledCount;
        NSError *busy=nil;
        refusedConcurrent=![weakStore generateLanguagePackWithRecipe:3 progress:progress compiler:nil error:&busy] &&
            [busy.localizedDescription containsString:@"生成中"];
        return @{@"text.txt":japanese,@"font.bin":original};
    };
    CHECK(![oldJPStore generateLanguagePackWithRecipe:1 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error] && error && !compiledCount);
    error=nil;
    NSDictionary *pack=[store generateLanguagePackWithRecipe:1 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error];
    CHECK(pack && !error && compiledCount==1 && refusedConcurrent);
    CHECK([pack[@"inputs"][@"comparison_sha256"] isEqual:comparison[@"sha256"]] &&
        [pack[@"inputs"][@"comparison_game_id"] isEqual:@"GC6E01"] &&
        [pack[@"inputs"][@"source_sha256"] isEqual:jp[@"sha256"]] &&
        [pack[@"inputs"][@"source_game_id"] isEqual:@"GC6J01"] && !pack[@"inputs"][@"runtime_sha256"]);
    CHECK([[reopened currentLanguagePack:&error][@"directory"] isEqual:pack[@"directory"]] && !error);
    NSURL *packFolder=[[store packDirectory] URLByAppendingPathComponent:pack[@"directory"] isDirectory:YES];
    CHECK([[NSData dataWithContentsOfURL:[packFolder URLByAppendingPathComponent:@"text.txt"]] isEqual:[@"CD34" dataUsingEncoding:NSUTF8StringEncoding]]);
    for (NSURL *url in @[[store packDirectory],packFolder,[store packManifest]]) {
        NSNumber *flag=nil; CHECK([url getResourceValue:&flag forKey:NSURLIsExcludedFromBackupKey error:nil] && flag.boolValue);
    }
    CHECK([[[store generateLanguagePackWithRecipe:1 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error]
        objectForKey:@"directory"] isEqual:pack[@"directory"]] && compiledCount==1 && !error);
    NSData *activePack=[NSData dataWithContentsOfURL:[store packManifest]];
    for (NSString *fault in @[@"after-pack-output",@"before-pack-commit"]) {
        setenv("ORRE_TEST_DISC_FAULT",fault.UTF8String,1); error=nil;
        CHECK(![store generateLanguagePackWithRecipe:2 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error] && error);
        unsetenv("ORRE_TEST_DISC_FAULT");
        CHECK([[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack]);
    }
    OrreLanguagePackCompiler cancel=^NSDictionary *(OrreDiscReader *us, OrreDiscReader *jp, NSProgress *progress, NSError **problem) {
        NSDictionary *result=compile(us,jp,progress,problem);
        [progress cancel];
        return result;
    };
    error=nil;
    CHECK(![store generateLanguagePackWithRecipe:2 progress:[NSProgress progressWithTotalUnitCount:1] compiler:cancel error:&error] && error);
    CHECK([[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack]);
    OrreLanguagePackCompiler oversized=^NSDictionary *(OrreDiscReader *us, OrreDiscReader *jp, NSProgress *progress, NSError **problem) {
        (void)us; (void)jp; (void)progress; (void)problem;
        NSData *tooLarge=[NSMutableData dataWithLength:PackFileLimit+1];
        return @{@"text.txt":tooLarge,@"font.bin":tooLarge};
    };
    error=nil;
    CHECK(![store generateLanguagePackWithRecipe:2 progress:[NSProgress progressWithTotalUnitCount:1] compiler:oversized error:&error] && error);
    CHECK([[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack]);
    NSMutableData *tampered=[jpFixture mutableCopy];
    ((unsigned char *)tampered.mutableBytes)[0x2400]^=1;
    CHECK([tampered writeToURL:selected[@"local_url"] options:0 error:nil]);
    unsigned beforeTamper=compiledCount;
    error=nil;
    CHECK(![store generateLanguagePackWithRecipe:1 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error] && error);
    CHECK(compiledCount==beforeTamper && [[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack]);
    CHECK([jpFixture writeToURL:selected[@"local_url"] options:0 error:nil]);
    NSMutableData *changedComparison=[fixture mutableCopy];
    ((unsigned char *)changedComparison.mutableBytes)[0x2500]^=1;
    CHECK([changedComparison writeToURL:comparison[@"local_url"] options:0 error:nil]);
    error=nil;
    CHECK(![store generateLanguagePackWithRecipe:1 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error] && error);
    CHECK(compiledCount==beforeTamper && [[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack]);
    CHECK([fixture writeToURL:comparison[@"local_url"] options:0 error:nil]);

    NSURL *nextComparisonURL=[store.inbox URLByAppendingPathComponent:@"changed-comparison.iso"];
    CHECK([changedComparison writeToURL:nextComparisonURL options:0 error:nil]);
    __block BOOL switched=NO;
    OrreLanguagePackCompiler changeSelection=^NSDictionary *(OrreDiscReader *us, OrreDiscReader *jp, NSProgress *progress, NSError **problem) {
        NSDictionary *output=compile(us,jp,progress,problem);
        switched=[weakStore importURL:nextComparisonURL role:OrreDiscColosseumComparison
            progress:[NSProgress progressWithTotalUnitCount:1] error:problem]!=nil;
        return output;
    };
    error=nil;
    CHECK(![store generateLanguagePackWithRecipe:2 progress:[NSProgress progressWithTotalUnitCount:1] compiler:changeSelection error:&error] && error && switched);
    CHECK([[NSData dataWithContentsOfURL:[store packManifest]] isEqual:activePack] &&
        [[NSData dataWithContentsOfURL:runtimeManifest] isEqual:runtimeBytes]);
    CHECK([store importURL:comparisonURL role:OrreDiscColosseumComparison progress:[NSProgress progressWithTotalUnitCount:1] error:nil]);
    error=nil;
    NSDictionary *nextPack=[store generateLanguagePackWithRecipe:2 progress:[NSProgress progressWithTotalUnitCount:1] compiler:compile error:&error];
    CHECK(nextPack && !error && ![nextPack[@"directory"] isEqual:pack[@"directory"]]);
    CHECK(IsDirectory(packFolder) && [[NSData dataWithContentsOfURL:save] isEqual:saved] &&
        [[NSData dataWithContentsOfURL:runtimeManifest] isEqual:runtimeBytes]);

    // Both receipt and material paths reject links, including links to a sibling inside the store.
    NSURL *selectedURL=selected[@"local_url"];
    NSURL *originalURL=[selectedURL.URLByDeletingLastPathComponent URLByAppendingPathComponent:@"held.iso"];
    CHECK([NSFileManager.defaultManager moveItemAtURL:selectedURL toURL:originalURL error:nil]);
    CHECK([NSFileManager.defaultManager createSymbolicLinkAtURL:selectedURL withDestinationURL:originalURL error:nil]);
    error=nil;
    CHECK(![reopened currentLanguageSource:&error] && error);
    CHECK([[[reopened current:nil] objectForKey:@"directory"] isEqual:first[@"directory"]]);
    CHECK([[NSData dataWithContentsOfURL:save] isEqual:saved]);
    // The Files path only consumes the explicit URL, even when both runtime roles and comparison already exist.
    NSURL *pickedXD=[documents URLByAppendingPathComponent:@"picked-xd.iso"];
    NSURL *pickedJP=[documents URLByAppendingPathComponent:@"selected-from-files.gcm"];
    NSURL *unreadableID=[documents URLByAppendingPathComponent:@"broken-image.iso"];
    CHECK([xdFixture writeToURL:pickedXD options:0 error:nil]);
    CHECK([jpFixture writeToURL:pickedJP options:0 error:nil]);
    CHECK([[NSMutableData dataWithLength:0x440] writeToURL:unreadableID options:0 error:nil]);
    CHECK(!Inside(pickedJP,store.inbox));
    NSURL *jpManifest=[store manifestForRole:OrreDiscLanguageSource];
    NSData *oldJPManifest=[NSData dataWithContentsOfURL:jpManifest];
    NSArray<NSURL *> *otherManifests=@[runtimeManifest,[store manifestForRole:OrreDiscColosseumRuntime],
        [store manifestForRole:OrreDiscColosseumComparison],[store.root URLByAppendingPathComponent:@"selected-runtime-game.json"]];
    NSMutableArray<NSData *> *oldOtherManifests=[NSMutableArray array];
    for (NSURL *url in otherManifests) {
        NSData *data=[NSData dataWithContentsOfURL:url];
        CHECK(data.length);
        [oldOtherManifests addObject:data];
    }
    error=nil;
    CHECK(![store importPickedLanguageSourceURL:pickedXD progress:[NSProgress progressWithTotalUnitCount:1] error:&error]);
    CHECK([error.localizedDescription containsString:@"picked-xd.iso"] &&
        [error.localizedDescription containsString:@"ディスクID GXXE01"]);
    error=nil;
    CHECK(![store importPickedLanguageSourceURL:unreadableID progress:[NSProgress progressWithTotalUnitCount:1] error:&error]);
    CHECK([error.localizedDescription containsString:@"broken-image.iso"] &&
        [error.localizedDescription containsString:@"ディスクID 読取不可"]);
    CHECK([[NSData dataWithContentsOfURL:jpManifest] isEqual:oldJPManifest]);
    error=nil;
    CHECK(![store importURL:pickedJP progress:[NSProgress progressWithTotalUnitCount:1] error:&error] && error);
    error=nil;
    NSDictionary *filesReceipt=[store importPickedLanguageSourceURL:pickedJP
        progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    CHECK(filesReceipt && !error && [filesReceipt[@"role"] isEqual:@"language-source"]);
    OrreDiscStore *afterFiles=[[OrreDiscStore alloc] initWithSupport:support documents:documents];
    NSDictionary *filesSelection=[afterFiles inspectLanguageSource:&error];
    CHECK(!error && [filesSelection[@"game_id"] isEqual:@"GC6J01"] &&
        [filesSelection[@"directory"] isEqual:filesReceipt[@"directory"]] &&
        [filesSelection[@"original_filename"] isEqual:@"selected-from-files.gcm"]);
    CHECK([[NSData dataWithContentsOfURL:pickedJP] isEqual:jpFixture]);
    CHECK([[NSData dataWithContentsOfURL:filesSelection[@"local_url"]] isEqual:jpFixture]);
    for (NSUInteger i=0;i<otherManifests.count;++i)
        CHECK([[NSData dataWithContentsOfURL:otherManifests[i]] isEqual:oldOtherManifests[i]]);
    CHECK([[NSData dataWithContentsOfURL:save] isEqual:saved]);
    printf("PASS: disc import %u checks\n",checks);
    // Only our unique temporary fixture directory is removed.
    CHECK([NSFileManager.defaultManager removeItemAtURL:base error:nil]);
    return 0;
} }
