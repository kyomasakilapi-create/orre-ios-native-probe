#import "disc_import.h"
#include "disc_policy.h"
#include <CommonCrypto/CommonDigest.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

NSString *const OrreDiscInboxLocation = @"「ファイル」Appの「このiPhone内」→「OrreAssetFreeProbe」→「DiscInbox」";

static NSError *DiscError(NSString *message) {
    return [NSError errorWithDomain:@"OrreDiscImport" code:1 userInfo:@{NSLocalizedDescriptionKey:message}];
}
static BOOL TestFault(const char *stage) {
#ifdef ORRE_DISC_IMPORT_SELFTEST
    const char *requested=getenv("ORRE_TEST_DISC_FAULT");
    return requested && !strcmp(requested,stage);
#else
    (void)stage; return NO;
#endif
}
static BOOL Exclude(NSURL *url, NSError **error) {
    if (TestFault("backup")) { if (error) *error=DiscError(@"Injected backup exclusion failure"); return NO; }
    if (![url setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:error]) return NO;
    NSNumber *flag = nil;
    return [url getResourceValue:&flag forKey:NSURLIsExcludedFromBackupKey error:error] && flag.boolValue;
}
static BOOL Inside(NSURL *url, NSURL *directory) {
    NSString *base = directory.URLByResolvingSymlinksInPath.path;
    return [url.URLByResolvingSymlinksInPath.path hasPrefix:[base stringByAppendingString:@"/"]];
}
static int ReadAt(void *context, uint64_t offset, void *out, size_t size) {
    int fd = *(int *)context;
    unsigned char *p = out;
    while (size) {
        ssize_t n = pread(fd, p, size, (off_t)offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        size -= (size_t)n; p += n; offset += (uint64_t)n;
    }
    return 1;
}
static NSString *Hex(const unsigned char *bytes, size_t count) {
    NSMutableString *text = [NSMutableString stringWithCapacity:count*2];
    for (size_t i=0; i<count; ++i) [text appendFormat:@"%02x",bytes[i]];
    return text;
}

@implementation OrreDiscStore
- (instancetype)initWithSupport:(NSURL *)support documents:(NSURL *)documents {
    if ((self=[super init])) {
        _root=[support URLByAppendingPathComponent:@"OrreDiscStore" isDirectory:YES];
        _inbox=[documents URLByAppendingPathComponent:@"DiscInbox" isDirectory:YES];
    }
    return self;
}
- (BOOL)prepare:(NSError **)error {
    for (NSURL *url in @[self.root,self.inbox]) {
        if (![NSFileManager.defaultManager createDirectoryAtURL:url withIntermediateDirectories:YES attributes:nil error:error] || !Exclude(url,error)) {
            if (error && !*error) *error=DiscError(@"素材フォルダをバックアップ対象外にできません。");
            return NO;
        }
    }
    return YES;
}
- (NSArray<NSURL *> *)candidates:(NSError **)error {
    if (![self prepare:error]) return nil;
    NSArray *files=[NSFileManager.defaultManager contentsOfDirectoryAtURL:self.inbox includingPropertiesForKeys:@[NSURLIsRegularFileKey,NSURLIsSymbolicLinkKey] options:NSDirectoryEnumerationSkipsHiddenFiles error:error];
    NSMutableArray *result=[NSMutableArray array];
    for (NSURL *url in files) {
        NSNumber *regular=nil,*link=nil;
        if ([url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:nil] && regular.boolValue &&
            [url getResourceValue:&link forKey:NSURLIsSymbolicLinkKey error:nil] && !link.boolValue &&
            [@[@"iso",@"gcm",@"rvz"] containsObject:url.pathExtension.lowercaseString] && Inside(url,self.inbox)) [result addObject:url];
    }
    return [result sortedArrayUsingComparator:^NSComparisonResult(NSURL *a,NSURL *b){return [a.lastPathComponent compare:b.lastPathComponent];}];
}
- (NSDictionary *)current:(NSError **)error {
    if (![self prepare:error]) return nil;
    NSURL *manifest=[self.root URLByAppendingPathComponent:@"active.json"];
    if (![NSFileManager.defaultManager fileExistsAtPath:manifest.path]) return nil;
    NSNumber *size=nil;
    if (![manifest getResourceValue:&size forKey:NSURLFileSizeKey error:error] || size.unsignedLongLongValue>8192) {
        if (error && !*error) *error=DiscError(@"ディスク管理情報の長さが不正です。"); return nil;
    }
    NSData *data=[NSData dataWithContentsOfURL:manifest options:0 error:error];
    id receipt=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:error] : nil;
    if (![receipt isKindOfClass:NSDictionary.class] || ![receipt[@"schema_version"] isEqual:@1] ||
        ![receipt[@"directory"] isKindOfClass:NSString.class] || ![[NSUUID alloc] initWithUUIDString:receipt[@"directory"]] ||
        ![@[@"disc.iso",@"disc.rvz"] containsObject:receipt[@"filename"]] ||
        ![@[@"GC6J01",@"GC6E01",@"GXXE01"] containsObject:receipt[@"game_id"]]) {
        if (error) *error=DiscError(@"ディスク管理情報が不正です。既存ファイルは保持します。"); return nil;
    }
    NSURL *folder=[self.root URLByAppendingPathComponent:receipt[@"directory"] isDirectory:YES];
    NSURL *disc=[folder URLByAppendingPathComponent:receipt[@"filename"]];
    NSNumber *actual=nil;
    if (!Inside(disc,self.root) || ![disc getResourceValue:&actual forKey:NSURLFileSizeKey error:error] ||
        ![actual isEqual:receipt[@"bytes"]] || !Exclude(folder,error) || !Exclude(disc,error)) {
        if (error && !*error) *error=DiscError(@"保持済みディスクの参照が不正です。"); return nil;
    }
    NSMutableDictionary *result=[receipt mutableCopy]; result[@"local_url"]=disc; return result;
}
- (NSDictionary *)importURL:(NSURL *)source progress:(NSProgress *)progress error:(NSError **)error {
    // Serial caller: the UI permits one transaction; old UUID directories remain intact.
    NSFileManager *fm=NSFileManager.defaultManager;
    if (![self prepare:error]) return nil;
    NSNumber *link=nil,*regular=nil;
    if (!Inside(source,self.inbox) || ![source getResourceValue:&link forKey:NSURLIsSymbolicLinkKey error:error] || link.boolValue ||
        ![source getResourceValue:&regular forKey:NSURLIsRegularFileKey error:error] || !regular.boolValue) {
        if (error) *error=DiscError([NSString stringWithFormat:@"%@にコピーした通常ファイルを選んでください。",OrreDiscInboxLocation]); return nil;
    }
    NSError *priorError=nil;
    (void)[self current:&priorError];
    if (priorError) { if (error) *error=priorError; return nil; }
    NSString *identifier=NSUUID.UUID.UUIDString;
    NSURL *stage=[self.root URLByAppendingPathComponent:[@"staging-" stringByAppendingString:identifier] isDirectory:YES];
    NSURL *installed=[self.root URLByAppendingPathComponent:identifier isDirectory:YES];
    int input=-1, output=-1; BOOL published=NO, moved=NO; OrreDiscReader *reader=NULL;
    NSDictionary *receipt=nil; NSError *failure=nil;
    do {
        input=open(source.path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW);
        struct stat before={0},after={0};
        if (input<0 || fstat(input,&before) || !S_ISREG(before.st_mode) || before.st_size<0x440 || before.st_size>UINT64_C(2000000000)) { failure=DiscError(@"入力サイズまたはファイル形式が不正です。"); break; }
        NSNumber *freeBytes=nil;
        if (![self.root getResourceValue:&freeBytes forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:&failure] ||
            freeBytes.longLongValue<before.st_size+64*1024*1024) { if (!failure) failure=DiscError(@"取り込み用の空き容量が不足しています。"); break; }
        if (![fm createDirectoryAtURL:stage withIntermediateDirectories:NO attributes:nil error:&failure] || !Exclude(stage,&failure)) break;
        NSURL *temporary=[stage URLByAppendingPathComponent:@"disc.part"];
        output=open(temporary.path.fileSystemRepresentation,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        if (output<0 || !Exclude(temporary,&failure)) { if (!failure) failure=DiscError(@"一時ファイルを作成できません。"); break; }
        CC_SHA256_CTX hash; CC_SHA256_Init(&hash);
        NSMutableData *buffer=[NSMutableData dataWithLength:1024*1024];
        uint64_t copied=0; progress.totalUnitCount=before.st_size;
        while (copied<(uint64_t)before.st_size && !progress.cancelled) {
            size_t requested=(size_t)MIN((uint64_t)buffer.length,(uint64_t)before.st_size-copied);
            ssize_t n=read(input,buffer.mutableBytes,requested);
            if (n<0 && errno==EINTR) continue;
            if (n<=0) { failure=DiscError(@"入力が途中で切れました。"); break; }
            size_t written=0;
            while (written<(size_t)n) {
                ssize_t part=write(output,(unsigned char *)buffer.mutableBytes+written,(size_t)n-written);
                if (part<0 && errno==EINTR) continue;
                if (part<=0) { failure=DiscError(@"保存中に失敗しました。"); break; }
                written+=(size_t)part;
            }
            if (failure) break;
            CC_SHA256_Update(&hash,buffer.bytes,(CC_LONG)n); copied+=(uint64_t)n; progress.completedUnitCount=(int64_t)copied;
        }
        if (progress.cancelled) failure=DiscError(@"取り込みを中断しました。以前のディスクは維持しています。");
        if (failure) break;
        if (fstat(input,&after) || before.st_size!=after.st_size || before.st_mtimespec.tv_sec!=after.st_mtimespec.tv_sec || before.st_mtimespec.tv_nsec!=after.st_mtimespec.tv_nsec) { failure=DiscError(@"入力が処理中に変更されました。"); break; }
        if (fsync(output)) { failure=DiscError(@"保存内容を確定できません。"); break; }
        close(output); output=-1;
        if (TestFault("after-copy")) { failure=DiscError(@"Injected copy interruption"); break; }
        int candidate=open(temporary.path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW);
        char message[256]={0}; OrreDiscLayout layout={0}; OrreDiscRevision revision={0};
        if (candidate>=0) reader=orre_disc_reader_open(ReadAt,&candidate,copied,message,sizeof(message));
        BOOL valid=reader && orre_disc_reader_inspect(reader,&layout) && orre_disc_reader_revision(reader,&revision) &&
                   orre_import_policy(&layout,&revision,
#ifdef ORRE_DISC_IMPORT_SELFTEST
                   1
#else
                   0
#endif
                   );
        BOOL pinned=valid && orre_disc_revision_is_pinned_xd(&revision);
        if (!valid) failure=DiscError(@"対象GC版・地域・rev0・DOL/FST/RVZ構造を確認できませんでした。旧ディスクを維持します。");
        if (reader) { orre_disc_reader_close(reader); reader=NULL; }
        if (candidate>=0) close(candidate);
        if (!valid || progress.cancelled) { if (!failure) failure=DiscError(@"取り込みを中断しました。"); break; }
        unsigned char digest[CC_SHA256_DIGEST_LENGTH]; CC_SHA256_Final(digest,&hash);
        NSString *filename=layout.rvz ? @"disc.rvz" : @"disc.iso";
        NSURL *stagedDisc=[stage URLByAppendingPathComponent:filename];
        if (![fm moveItemAtURL:temporary toURL:stagedDisc error:&failure] || !Exclude(stagedDisc,&failure) ||
            ![fm moveItemAtURL:stage toURL:installed error:&failure]) break;
        moved=YES;
        if (TestFault("after-move")) { failure=DiscError(@"Injected install interruption"); break; }
        if (!Exclude(installed,&failure) || !Exclude([installed URLByAppendingPathComponent:filename],&failure)) break;
        receipt=@{@"schema_version":@1,@"directory":identifier,@"filename":filename,@"game_id":[NSString stringWithUTF8String:revision.game_id],
                  @"region":revision.game_id[3]=='J' ? @"JP" : @"US",@"revision":@(revision.revision),@"bytes":@(copied),
                  @"sha256":Hex(digest,sizeof(digest)),@"dol_sha1":Hex(revision.dol_sha1,20),@"pinned_xd":@(pinned)};
        NSData *metadata=[NSJSONSerialization dataWithJSONObject:receipt options:0 error:&failure];
        NSURL *pending=[self.root URLByAppendingPathComponent:[identifier stringByAppendingString:@".pending"]];
        if (!metadata || ![metadata writeToURL:pending options:NSDataWritingWithoutOverwriting error:&failure] || !Exclude(pending,&failure)) break;
        int metadataFD=open(pending.path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW);
        BOOL synced=metadataFD>=0 && fsync(metadataFD)==0;
        if (metadataFD>=0) close(metadataFD);
        if (!synced) { failure=DiscError(@"管理情報を確定できません。旧参照は維持しています。"); break; }
        if (TestFault("before-commit")) { failure=DiscError(@"Injected manifest interruption"); break; }
        // Same-volume rename is the sole commit point. No old image is removed.
        if (progress.cancelled || rename(pending.path.fileSystemRepresentation,[[self.root URLByAppendingPathComponent:@"active.json"] path].fileSystemRepresentation)) { failure=DiscError(@"ディスク参照を切り替えられません。旧参照は維持しています。"); break; }
        published=YES;
    } while (0);
    if (input>=0) close(input);
    if (output>=0) close(output);
    if (!published) {
        // Only this transaction's UUID directory is removable; never previous data.
        NSURL *abandoned=moved ? installed : stage;
        if (Inside(abandoned,self.root)) [fm removeItemAtURL:abandoned error:nil];
        if (error) *error=failure ?: DiscError(@"取り込みを完了できませんでした。既存参照は維持しています。");
        return nil;
    }
    return receipt;
}
@end
