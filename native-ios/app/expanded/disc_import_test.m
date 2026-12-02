// Mac Foundation host test. All disk contents are self-authored tiny fixtures.
// The small-image exception and fault injection are compiled out of the app.
#include "disc_import.m"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL: disc transaction line %d\n",__LINE__); return 1; } ++checks; } while(0)
int main(int argc,char **argv) { @autoreleasepool {
    if (argc!=2) return 2;
    unsigned checks=0; NSError *error=nil;
    NSURL *base=[[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    NSURL *support=[base URLByAppendingPathComponent:@"support" isDirectory:YES];
    NSURL *documents=[base URLByAppendingPathComponent:@"documents" isDirectory:YES];
    OrreDiscStore *store=[[OrreDiscStore alloc] initWithSupport:support documents:documents];
    NSArray<NSURL *> *empty = [store candidates:&error];
    CHECK(empty && !empty.count && !error);
    setenv("ORRE_TEST_DISC_FAULT","backup",1);
    CHECK(![store candidates:&error] && error);
    unsetenv("ORRE_TEST_DISC_FAULT");
    error=nil;
    empty = [store candidates:&error];
    CHECK(empty && !empty.count && !error);
    NSData *fixture=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
    CHECK(fixture.length>0);
    NSURL *source=[store.inbox URLByAppendingPathComponent:@"dummy.iso"];
    CHECK([fixture writeToURL:source options:NSDataWritingWithoutOverwriting error:&error]);
    CHECK([[store candidates:&error].firstObject.lastPathComponent isEqualToString:source.lastPathComponent] && !error);
    NSDictionary *first=[store importURL:source progress:[NSProgress progressWithTotalUnitCount:1] error:&error];
    CHECK(first && !error);
    CHECK([[store current:&error][@"sha256"] isEqual:first[@"sha256"]]);
    CHECK([[NSData dataWithContentsOfURL:source] isEqual:fixture]);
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
    NSMutableData *bad=[fixture mutableCopy]; ((unsigned char *)bad.mutableBytes)[7]=1;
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
    printf("PASS: disc import %u checks\n",checks);
    // Only our unique temporary fixture directory is removed.
    CHECK([NSFileManager.defaultManager removeItemAtURL:base error:nil]);
    return 0;
} }
