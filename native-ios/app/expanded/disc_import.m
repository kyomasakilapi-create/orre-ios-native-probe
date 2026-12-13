#import "disc_import.h"
#include "disc_policy.h"
#include <CommonCrypto/CommonDigest.h>
#include <dispatch/dispatch.h>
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
static NSString *PickedDiscError(NSString *filename, NSString *gameID, NSError *error) {
    return [NSString stringWithFormat:@"ファイル名 %@ ／ ディスクID %@\n%@",
        filename, gameID ?: @"読取不可", error.localizedDescription ?: @"素材用ディスクを登録できません。"];
}

static NSString *DiscHeaderID(int *descriptor, uint64_t bytes) {
    OrreDiscReader *reader=orre_disc_reader_open(ReadAt,descriptor,bytes,NULL,0);
    unsigned char header[0x20];
    NSString *gameID=nil;
    if (reader && orre_disc_reader_read(reader,0,header,sizeof header) &&
        !memcmp(header+0x1c,"\xc2\x33\x9f\x3d",4)) {
        BOOL valid=YES;
        for (unsigned i=0;i<6;++i)
            valid=valid && ((header[i]>='A' && header[i]<='Z') || (header[i]>='0' && header[i]<='9'));
        if (valid) gameID=[[NSString alloc] initWithBytes:header length:6 encoding:NSASCIIStringEncoding];
    }
    if (reader) orre_disc_reader_close(reader);
    return gameID;
}

static NSString *Hex(const unsigned char *bytes, size_t count) {
    NSMutableString *text = [NSMutableString stringWithCapacity:count*2];
    for (size_t i=0; i<count; ++i) [text appendFormat:@"%02x",bytes[i]];
    return text;
}
static BOOL IsDigest(id value, NSUInteger length) {
    if (![value isKindOfClass:NSString.class] || [value length]!=length) return NO;
    return [value rangeOfCharacterFromSet:
        [[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"] invertedSet]].location==NSNotFound;
}

static NSString *RoleName(OrreDiscRole role) {
    switch (role) {
        case OrreDiscRuntime: return @"runtime";
        case OrreDiscLanguageSource: return @"language-source";
        case OrreDiscXdOfficialSource: return @"xd-official-source";
        case OrreDiscColosseumComparison: return @"colosseum-comparison";
        case OrreDiscColosseumRuntime: return @"colosseum-runtime";
    }
    return nil;
}
static NSString *GameForRole(OrreDiscRole role) {
    switch (role) {
        case OrreDiscRuntime: return @"GXXE01";
        case OrreDiscLanguageSource: return @"GC6J01";
        case OrreDiscXdOfficialSource: return @"GXXJ01";
        case OrreDiscColosseumComparison:
        case OrreDiscColosseumRuntime: return @"GC6E01";
    }
    return nil;
}
static BOOL IsLanguageSource(OrreDiscRole role) {
    return role == OrreDiscLanguageSource || role == OrreDiscXdOfficialSource;
}
static BOOL IsDirectory(NSURL *url) {
    struct stat info;
    return lstat(url.fileSystemRepresentation,&info)==0 && S_ISDIR(info.st_mode);
}
static BOOL ReferenceExists(NSURL *url) {
    struct stat info;
    return lstat(url.fileSystemRepresentation,&info)==0 || errno!=ENOENT;
}
static NSDictionary *ReadReceipt(NSURL *url, NSError **error) {
    int fd=open(url.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if (fd<0 && errno==ENOENT) return nil;
    struct stat info;
    NSData *data=nil;
    if (fd>=0) {
        if (!fstat(fd,&info) && S_ISREG(info.st_mode) && info.st_size>0 && info.st_size<=8192) {
            NSMutableData *bytes=[NSMutableData dataWithLength:(NSUInteger)info.st_size];
            if (ReadAt(&fd,0,bytes.mutableBytes,bytes.length)) data=bytes;
        }
        close(fd);
    }
    id receipt=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:error] : nil;
    if (![receipt isKindOfClass:NSDictionary.class]) {
        if (error && !*error) *error=DiscError(@"ディスク管理情報を確認できません。");
        return nil;
    }
    return receipt;
}
static BOOL PublishReceipt(NSDictionary *receipt, NSURL *manifest, NSProgress *progress, NSError **error) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:receipt options:0 error:error];
    NSURL *pending=[manifest.URLByDeletingLastPathComponent URLByAppendingPathComponent:
        [NSUUID.UUID.UUIDString stringByAppendingString:@".pending"]];
    if (!data || data.length>8192 || ![data writeToURL:pending options:NSDataWritingWithoutOverwriting error:error]) return NO;
    BOOL published=NO;
    if (Exclude(pending,error)) {
        int fd=open(pending.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW);
        BOOL synced=fd>=0 && fsync(fd)==0;
        if (fd>=0) close(fd);
        published=synced && !progress.cancelled && !TestFault("before-commit") &&
            rename(pending.fileSystemRepresentation,manifest.fileSystemRepresentation)==0;
    }
    if (!published) {
        [NSFileManager.defaultManager removeItemAtURL:pending error:nil];
        if (error && !*error) *error=DiscError(@"ディスク参照を切り替えられません。以前の選択を維持します。");
    }
    return published;
}

enum { PackFileLimit = 16 * 1024 * 1024 };
static NSArray<NSString *> *PackFiles(void) { return @[@"text.txt",@"font.bin"]; }

static NSString *HashDescriptor(int fd, uint64_t size, NSProgress *progress) {
    if (fd<0) return nil;
    struct stat before,after;
    NSString *hash=nil;
    if (!fstat(fd,&before) && S_ISREG(before.st_mode) && before.st_size>0 && (uint64_t)before.st_size==size) {
        CC_SHA256_CTX sha;
        CC_SHA256_Init(&sha);
        NSMutableData *buffer=[NSMutableData dataWithLength:(NSUInteger)MIN(size,1024*1024)];
        uint64_t offset=0;
        while (offset<size && !progress.cancelled) {
            size_t amount=(size_t)MIN(buffer.length,size-offset);
            if (!ReadAt(&fd,offset,buffer.mutableBytes,amount)) break;
            CC_SHA256_Update(&sha,buffer.bytes,(CC_LONG)amount);
            offset+=amount;
        }
        if (offset==size && !progress.cancelled && !fstat(fd,&after) &&
            before.st_size==after.st_size && before.st_mtimespec.tv_sec==after.st_mtimespec.tv_sec &&
            before.st_mtimespec.tv_nsec==after.st_mtimespec.tv_nsec) {
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256_Final(digest,&sha);
            hash=Hex(digest,sizeof(digest));
        }
    }
    return hash;
}
static NSString *HashFile(NSURL *url, uint64_t size, NSProgress *progress) {
    int fd=open(url.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    NSString *hash=HashDescriptor(fd,size,progress);
    if (fd>=0) close(fd);
    return hash;
}

static OrreDiscReader *OpenPackInput(NSDictionary *receipt, OrreDiscRole role, NSProgress *progress, int *fd) {
    NSURL *path=receipt[@"local_url"];
    const uint64_t size=[receipt[@"bytes"] unsignedLongLongValue];
    *fd=open(path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (![HashDescriptor(*fd,size,progress) isEqual:receipt[@"sha256"]]) return NULL;
    OrreDiscReader *reader=orre_disc_reader_open(ReadAt,fd,size,NULL,0);
    OrreDiscRevision revision;
    if (reader && orre_disc_reader_revision(reader,&revision) && !revision.disc_number && !revision.revision) {
        NSString *gameID=[NSString stringWithUTF8String:revision.game_id];
        if ([gameID isEqual:GameForRole(role)] && [gameID isEqual:receipt[@"game_id"]] &&
            [Hex(revision.dol_sha1,sizeof(revision.dol_sha1)) isEqual:receipt[@"dol_sha1"]]) return reader;
    }
    if (reader) orre_disc_reader_close(reader);
    return NULL;
}

@interface OrreDiscStore ()
- (NSURL *)directoryForRole:(OrreDiscRole)role;
- (NSDictionary *)performImport:(NSURL *)source role:(OrreDiscRole)role pickedName:(NSString *)pickedName
                         progress:(NSProgress *)progress error:(NSError **)error;
- (NSDictionary *)generateWithRecipe:(NSUInteger)recipe progress:(NSProgress *)progress
                              compiler:(OrreLanguagePackCompiler)compiler error:(NSError **)error;
@end

@implementation OrreDiscStore
- (instancetype)initWithSupport:(NSURL *)support documents:(NSURL *)documents {
    if ((self=[super init])) {
        _root=[support URLByAppendingPathComponent:@"OrreDiscStore" isDirectory:YES];
        _inbox=[documents URLByAppendingPathComponent:@"DiscInbox" isDirectory:YES];
    }
    return self;
}
- (BOOL)prepare:(NSError **)error {
    NSURL *sources=[self directoryForRole:OrreDiscLanguageSource];
    for (NSURL *url in @[self.root,self.inbox,sources,[self directoryForRole:OrreDiscXdOfficialSource]]) {
        if (![NSFileManager.defaultManager createDirectoryAtURL:url withIntermediateDirectories:YES attributes:nil error:error] ||
            !IsDirectory(url) || !Exclude(url,error)) {
            if (error && !*error) *error=DiscError(@"素材フォルダをバックアップ対象外にできません。");
            return NO;
        }
    }
    return YES;
}
- (NSURL *)directoryForRole:(OrreDiscRole)role {
    return role==OrreDiscRuntime || role==OrreDiscColosseumRuntime ? self.root :
        [self.root URLByAppendingPathComponent:(role == OrreDiscXdOfficialSource ? @"xd-official-source" : @"language-sources") isDirectory:YES];
}
- (NSURL *)manifestForRole:(OrreDiscRole)role {
    NSString *name;
    switch (role) {
        case OrreDiscRuntime: name=@"active-xd.json"; break;
        case OrreDiscLanguageSource: name=@"selected-source.json"; break;
        case OrreDiscXdOfficialSource: name=@"selected-xd-jp.json"; break;
        case OrreDiscColosseumComparison: name=@"selected-comparison.json"; break;
        case OrreDiscColosseumRuntime: name=@"active-colosseum.json"; break;
        default: return nil;
    }
    return [[self directoryForRole:role] URLByAppendingPathComponent:name];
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
- (NSDictionary *)resolveReceipt:(NSDictionary *)receipt role:(OrreDiscRole)role error:(NSError **)error {
    if (![receipt[@"schema_version"] isEqual:@2] ||
        ![receipt[@"role"] isEqual:RoleName(role)] || ![receipt[@"disc_number"] isEqual:@0] ||
        (receipt[@"legacy_root"] && (role==OrreDiscRuntime || role==OrreDiscColosseumRuntime || role==OrreDiscXdOfficialSource ||
         ![receipt[@"legacy_root"] isEqual:@YES])) ||
        ![receipt[@"directory"] isKindOfClass:NSString.class] || ![[NSUUID alloc] initWithUUIDString:receipt[@"directory"]] ||
        ![@[@"disc.iso",@"disc.rvz"] containsObject:receipt[@"filename"]] ||
        !IsDigest(receipt[@"sha256"],64) || !IsDigest(receipt[@"dol_sha1"],40) ||
        ![receipt[@"bytes"] isKindOfClass:NSNumber.class] || [receipt[@"bytes"] unsignedLongLongValue]>UINT64_C(2000000000) ||
        ![GameForRole(role) isEqual:receipt[@"game_id"]] || ![receipt[@"revision"] isEqual:@0] ||
        ![receipt[@"region"] isEqual:(IsLanguageSource(role) ? @"JP" : @"US")]) {
        if (error) *error=DiscError(@"ディスク管理情報が不正です。既存ファイルは保持します。"); return nil;
    }
    NSURL *base=receipt[@"legacy_root"] ? self.root : [self directoryForRole:role];
    NSURL *folder=[base URLByAppendingPathComponent:receipt[@"directory"] isDirectory:YES];
    NSURL *disc=[folder URLByAppendingPathComponent:receipt[@"filename"]];
    struct stat info;
    if (!Inside(disc,base) || !IsDirectory(folder) || lstat(disc.fileSystemRepresentation,&info) ||
        !S_ISREG(info.st_mode) || ![@(info.st_size) isEqual:receipt[@"bytes"]] || !Exclude(folder,error) || !Exclude(disc,error)) {
        if (error && !*error) *error=DiscError(@"保持済みディスクの参照が不正です。"); return nil;
    }
    NSMutableDictionary *result=[receipt mutableCopy]; result[@"local_url"]=disc; return result;
}
- (NSDictionary *)migrateLegacyForRole:(OrreDiscRole)role error:(NSError **)error {
    // The experimental v2 active reference had both US titles. Prefer it for
    // its own role, then check the released app's v1 reference for this role.
    NSArray<NSString *> *names=role==OrreDiscLanguageSource ? @[@"active.json"] : @[@"active-runtime.json",@"active.json"];
    for (NSString *name in names) {
        NSURL *legacy=[self.root URLByAppendingPathComponent:name];
        if (!ReferenceExists(legacy)) continue;
        NSDictionary *receipt=ReadReceipt(legacy,error);
        if (!receipt) return nil;
        if (![GameForRole(role) isEqual:receipt[@"game_id"]]) continue;
        BOOL versionOne=[name isEqual:@"active.json"];
        if (![receipt[@"schema_version"] isEqual:(versionOne ? @1 : @2)] || receipt[@"legacy_root"] ||
            (!versionOne && (![receipt[@"role"] isEqual:@"runtime"] || ![receipt[@"disc_number"] isEqual:@0]))) {
            if (error) *error=DiscError(@"以前のディスク管理情報を確認できません。既存ファイルは保持します。");
            return nil;
        }
        NSMutableDictionary *updated=[receipt mutableCopy];
        updated[@"schema_version"]=@2;
        updated[@"disc_number"]=@0;
        updated[@"role"]=RoleName(role);
        if (role==OrreDiscLanguageSource || role==OrreDiscColosseumComparison) updated[@"legacy_root"]=@YES;
        NSDictionary *resolved=[self resolveReceipt:updated role:role error:error];
        // Keep the old reference and disc in place for a downgrade.
        if (resolved && PublishReceipt(updated,[self manifestForRole:role],nil,error)) return resolved;
        return nil;
    }
    return nil;
}
- (NSDictionary *)currentForRole:(OrreDiscRole)role error:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        if (![self prepare:error]) return nil;
        NSURL *manifest=[self manifestForRole:role];
        if (!ReferenceExists(manifest)) return role == OrreDiscXdOfficialSource ? nil : [self migrateLegacyForRole:role error:error];
        NSDictionary *receipt=ReadReceipt(manifest,error);
        return receipt ? [self resolveReceipt:receipt role:role error:error] : nil;
    }
}
- (NSDictionary *)current:(NSError **)error {
    return [self currentForRole:OrreDiscRuntime error:error];
}
- (NSDictionary *)runtimeForGameID:(NSString *)gameID error:(NSError **)error {
    if ([gameID isEqual:@"GXXE01"]) return [self currentForRole:OrreDiscRuntime error:error];
    if ([gameID isEqual:@"GC6E01"]) return [self currentForRole:OrreDiscColosseumRuntime error:error];
    if (error) *error=DiscError(@"このディスクIDは実行用に選択できません。");
    return nil;
}
- (NSURL *)runtimeSelection {
    return [self.root URLByAppendingPathComponent:@"selected-runtime-game.json"];
}
- (NSDictionary *)selectedRuntime:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        if (![self prepare:error]) return nil;
        NSURL *selection=[self runtimeSelection];
        if (!ReferenceExists(selection)) {
            NSError *readError=nil;
            NSDictionary *xd=[self current:&readError];
            if (readError) {
                if (error) *error=readError;
                return nil;
            }
            return xd ?: [self runtimeForGameID:@"GC6E01" error:error];
        }
        NSDictionary *record=ReadReceipt(selection,error);
        if (!record || ![record[@"schema_version"] isEqual:@1]) {
            if (error && !*error) *error=DiscError(@"実行用ディスクの選択情報が不正です。");
            return nil;
        }
        NSDictionary *receipt=[self runtimeForGameID:record[@"game_id"] error:error];
        if (!receipt && error && !*error) *error=DiscError(@"選択した実行用ディスクが見つかりません。");
        return receipt;
    }
}
- (BOOL)selectRuntimeGameID:(NSString *)gameID error:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        if (![self runtimeForGameID:gameID error:error]) {
            if (error && !*error) *error=DiscError(@"実行用ディスクを先に取り込んでください。");
            return NO;
        }
        return PublishReceipt(@{@"schema_version":@1,@"game_id":gameID},[self runtimeSelection],nil,error);
    }
}
- (NSDictionary *)currentColosseumComparison:(NSError **)error {
    return [self currentForRole:OrreDiscColosseumComparison error:error];
}
- (BOOL)selectInstalledColosseumForComparison:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        NSDictionary *runtime=[self runtimeForGameID:@"GC6E01" error:error];
        if (!runtime) {
            if (error && !*error) *error=DiscError(@"実行用の北米版コロシアムを先に取り込んでください。");
            return NO;
        }
        NSMutableDictionary *comparison=[runtime mutableCopy];
        [comparison removeObjectForKey:@"local_url"];
        comparison[@"role"]=RoleName(OrreDiscColosseumComparison);
        comparison[@"legacy_root"]=@YES;
        return [self resolveReceipt:comparison role:OrreDiscColosseumComparison error:error] &&
            PublishReceipt(comparison,[self manifestForRole:OrreDiscColosseumComparison],nil,error);
    }
}
- (NSDictionary *)currentLanguageSource:(NSError **)error {
    return [self currentForRole:OrreDiscLanguageSource error:error];
}
- (NSDictionary *)inspectLanguageSource:(NSError **)error {
    return [self inspectSource:OrreDiscLanguageSource error:error];
}
- (NSDictionary *)inspectOfficialXdSource:(NSError **)error {
    return [self inspectSource:OrreDiscXdOfficialSource error:error];
}
- (NSDictionary *)inspectSource:(OrreDiscRole)role error:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        NSError *failure=nil;
        NSDictionary *source=[self currentForRole:role error:&failure];
        if (!source) {
            if (error) *error=failure;
            return failure ? ReadReceipt([self manifestForRole:role],NULL) : nil;
        }
        NSURL *url=source[@"local_url"];
        int fd=open(url.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
        const uint64_t size=[source[@"bytes"] unsignedLongLongValue];
        struct stat info;
        if (fd<0 || fstat(fd,&info) || !S_ISREG(info.st_mode) || (uint64_t)info.st_size!=size) {
            failure=DiscError(@"登録済みの素材用ファイルを読み取れません。");
        } else {
            OrreDiscReader *reader=orre_disc_reader_open(ReadAt,&fd,size,NULL,0);
            OrreDiscRevision revision;
            if (!reader || !orre_disc_reader_revision(reader,&revision))
                failure=DiscError(@"素材用ファイルのディスク構造またはDOLを読み取れません。");
            else if (![GameForRole(role) isEqualToString:[NSString stringWithUTF8String:revision.game_id]] || revision.disc_number || revision.revision ||
                     ![Hex(revision.dol_sha1,sizeof(revision.dol_sha1)) isEqual:source[@"dol_sha1"]])
                failure=DiscError(@"素材用ファイルのID・版・DOLが登録情報と一致しません。");
            if (reader) orre_disc_reader_close(reader);
        }
        if (fd>=0) close(fd);
        if (error) *error=failure;
        return source;
    }
}
- (NSDictionary *)importPickedLanguageSourceURL:(NSURL *)source progress:(NSProgress *)progress error:(NSError **)error {
    return [self importPickedSourceURL:source role:OrreDiscLanguageSource progress:progress error:error];
}
- (NSDictionary *)importPickedSourceURL:(NSURL *)source role:(OrreDiscRole)role progress:(NSProgress *)progress error:(NSError **)error {
    NSString *filename=source.lastPathComponent ?: @"不明";
    if (!source.isFileURL) {
        if (error) *error=DiscError(PickedDiscError(filename,nil,DiscError(@"ファイルAppの通常ファイルを選んでください。")));
        return nil;
    }
    BOOL scoped=[source startAccessingSecurityScopedResource];
    __block NSDictionary *receipt=nil;
    __block NSError *failure=nil;
    NSError *coordinationError=nil;
    @try {
        NSFileCoordinator *coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
        [coordinator coordinateReadingItemAtURL:source options:NSFileCoordinatorReadingWithoutChanges
                                          error:&coordinationError byAccessor:^(NSURL *readableURL) {
            NSError *problem=nil;
            @synchronized (OrreDiscStore.class) {
                receipt=[self performImport:readableURL role:role pickedName:filename
                                   progress:progress error:&problem];
            }
            failure=problem;
        }];
    } @finally {
        if (scoped) [source stopAccessingSecurityScopedResource];
    }
    if (!receipt && error) *error=failure ?: DiscError(PickedDiscError(filename,nil,coordinationError));
    return receipt;
}
- (NSDictionary *)importURL:(NSURL *)source progress:(NSProgress *)progress error:(NSError **)error {
    return [self importURL:source role:OrreDiscRuntime progress:progress error:error];
}
- (NSDictionary *)importURL:(NSURL *)source role:(OrreDiscRole)role progress:(NSProgress *)progress error:(NSError **)error {
    @synchronized (OrreDiscStore.class) {
        return [self performImport:source role:role pickedName:nil progress:progress error:error];
    }
}
- (NSDictionary *)performImport:(NSURL *)source role:(OrreDiscRole)role pickedName:(NSString *)pickedName
                         progress:(NSProgress *)progress error:(NSError **)error {
    if (!RoleName(role) || (pickedName && !IsLanguageSource(role))) {
        if (error) *error=DiscError(@"ディスクの用途が不正です。");
        return nil;
    }
    NSFileManager *fm=NSFileManager.defaultManager;
    NSError *preparationError=nil;
    if (![self prepare:&preparationError]) {
        if (error) *error=pickedName ? DiscError(PickedDiscError(pickedName,nil,preparationError)) : preparationError;
        return nil;
    }
    NSNumber *link=nil,*regular=nil;
    if (!pickedName && (!Inside(source,self.inbox) || ![source getResourceValue:&link forKey:NSURLIsSymbolicLinkKey error:error] || link.boolValue ||
        ![source getResourceValue:&regular forKey:NSURLIsRegularFileKey error:error] || !regular.boolValue)) {
        if (error) *error=DiscError([NSString stringWithFormat:@"%@にコピーした通常ファイルを選んでください。",OrreDiscInboxLocation]); return nil;
    }
    NSError *priorError=nil;
    (void)[self currentForRole:role error:&priorError];
    // A new, verified language source can replace a broken reference. The old copy stays in place.
    if (priorError && !IsLanguageSource(role)) { if (error) *error=priorError; return nil; }
    NSString *identifier=NSUUID.UUID.UUIDString;
    NSURL *directory=[self directoryForRole:role];
    NSURL *stage=[directory URLByAppendingPathComponent:[@"staging-" stringByAppendingString:identifier] isDirectory:YES];
    NSURL *installed=[directory URLByAppendingPathComponent:identifier isDirectory:YES];
    int input=-1, output=-1; BOOL published=NO, moved=NO; OrreDiscReader *reader=NULL;
    NSDictionary *receipt=nil; NSError *failure=nil;
    NSString *pickedGameID=nil;
    do {
        input=open(source.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
        struct stat before={0},after={0};
        if (input<0) { failure=DiscError(@"選択した素材ファイルを読み取れません。"); break; }
        if (fstat(input,&before) || !S_ISREG(before.st_mode) || before.st_size<0x440 || before.st_size>UINT64_C(2000000000)) { failure=DiscError(@"入力サイズまたはファイル形式が不正です。"); break; }
        if (pickedName) {
            pickedGameID=DiscHeaderID(&input,(uint64_t)before.st_size);
            if (![pickedGameID isEqual:GameForRole(role)]) {
                failure=DiscError(pickedGameID ? [NSString stringWithFormat:@"この用途には %@ を選んでください。", GameForRole(role)] :
                    @"ゲームキューブディスクのヘッダーを読み取れません。");
                break;
            }
            if (progress.cancelled) { failure=DiscError(@"ファイルの読み込みを中断しました。"); break; }
        }
        NSNumber *freeBytes=nil;
        if (![directory getResourceValue:&freeBytes forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:&failure] ||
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
        BOOL inspected=reader && orre_disc_reader_inspect(reader,&layout) && orre_disc_reader_revision(reader,&revision);
        BOOL valid=inspected && orre_import_policy(&layout,&revision, role==OrreDiscXdOfficialSource,
#ifdef ORRE_DISC_IMPORT_SELFTEST
                   1
#else
                   0
#endif
                   );
        NSString *gameID=inspected ? [NSString stringWithUTF8String:revision.game_id] : nil;
        if (gameID && ![gameID isEqual:GameForRole(role)])
            failure=DiscError([NSString stringWithFormat:@"選択したディスクIDは %@ です。この用途には %@ を選んでください。",gameID,GameForRole(role)]);
        else if (!valid)
            failure=DiscError(@"対象GC版・地域・rev0・DOL/FST/RVZ構造を確認できませんでした。旧ディスクを維持します。");
        if (reader) { orre_disc_reader_close(reader); reader=NULL; }
        if (candidate>=0) close(candidate);
        if (failure || progress.cancelled) { if (!failure) failure=DiscError(@"取り込みを中断しました。"); break; }
        BOOL pinned=orre_disc_revision_is_pinned_xd(&revision);
        unsigned char digest[CC_SHA256_DIGEST_LENGTH]; CC_SHA256_Final(digest,&hash);
        NSString *sha256=Hex(digest,sizeof(digest));
        NSString *filename=layout.rvz ? @"disc.rvz" : @"disc.iso";
        NSURL *stagedDisc=[stage URLByAppendingPathComponent:filename];
        if (![fm moveItemAtURL:temporary toURL:stagedDisc error:&failure] || !Exclude(stagedDisc,&failure) ||
            ![fm moveItemAtURL:stage toURL:installed error:&failure]) break;
        moved=YES;
        if (TestFault("after-move")) { failure=DiscError(@"Injected install interruption"); break; }
        if (!Exclude(installed,&failure) || !Exclude([installed URLByAppendingPathComponent:filename],&failure)) break;
        receipt=@{@"schema_version":@2,@"role":RoleName(role),@"directory":identifier,@"filename":filename,@"game_id":gameID,
                  @"region":revision.game_id[3]=='J' ? @"JP" : @"US",@"disc_number":@(revision.disc_number),
                  @"revision":@(revision.revision),@"bytes":@(copied),@"logical_bytes":@(layout.logical_size),
                  @"sha256":sha256,@"dol_sha1":Hex(revision.dol_sha1,20),@"pinned_xd":@(pinned)};
        if (IsLanguageSource(role)) {
            NSMutableDictionary *sourceReceipt=[receipt mutableCopy];
            sourceReceipt[@"original_filename"]=pickedName ?: source.lastPathComponent;
            receipt=sourceReceipt;
        }
        published=PublishReceipt(receipt,[self manifestForRole:role],progress,&failure);
    } while (0);
    if (input>=0) close(input);
    if (output>=0) close(output);
    if (!published) {
        // Only this transaction's UUID directory is removable; never previous data.
        NSURL *abandoned=moved ? installed : stage;
        if (Inside(abandoned,directory)) [fm removeItemAtURL:abandoned error:nil];
        if (error) *error=pickedName ? DiscError(PickedDiscError(pickedName,pickedGameID,failure)) :
            failure ?: DiscError(@"取り込みを完了できませんでした。既存参照は維持しています。");
        return nil;
    }
    return receipt;
}
- (NSURL *)packDirectory {
    return [self.root URLByAppendingPathComponent:@"language-packs" isDirectory:YES];
}
- (NSURL *)packManifest {
    return [self.root URLByAppendingPathComponent:@"active-language-pack.json"];
}
- (NSDictionary *)currentLanguagePack:(NSError **)error {
    NSDictionary *receipt=ReadReceipt([self packManifest],error);
    if (!receipt) return nil;
    NSString *identifier=receipt[@"directory"];
    NSDictionary *files=receipt[@"files"];
    if ([receipt[@"pack_format"] isEqual:@1] && [receipt[@"required_store_schema"] isEqual:@2] &&
        [identifier isKindOfClass:NSString.class] &&
        [[NSUUID alloc] initWithUUIDString:identifier] && [files isKindOfClass:NSDictionary.class] &&
        files.count==PackFiles().count) {
        NSURL *base=[self packDirectory];
        NSURL *folder=[base URLByAppendingPathComponent:identifier isDirectory:YES];
        if (IsDirectory(base) && IsDirectory(folder) && Inside(folder,base)) {
            BOOL valid=YES;
            for (NSString *name in PackFiles()) {
                NSDictionary *file=files[name];
                const uint64_t size=[file isKindOfClass:NSDictionary.class] && [file[@"bytes"] isKindOfClass:NSNumber.class]
                    ? [file[@"bytes"] unsignedLongLongValue] : 0;
                if (!size || size>PackFileLimit || ![HashFile([folder URLByAppendingPathComponent:name],size,nil)
                    isEqual:file[@"sha256"]]) { valid=NO; break; }
            }
            if (valid) return receipt;
        }
    }
    if (error) *error=DiscError(@"日本語パックの保存内容を確認できません。");
    return nil;
}
- (NSDictionary *)generateLanguagePackWithRecipe:(NSUInteger)recipe progress:(NSProgress *)progress
                                         compiler:(OrreLanguagePackCompiler)compiler error:(NSError **)error {
    static NSLock *lock;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ lock=[NSLock new]; });
    if (![lock tryLock]) {
        if (error) *error=DiscError(@"日本語パックを生成中です。");
        return nil;
    }
    @try {
        return [self generateWithRecipe:recipe progress:progress compiler:compiler error:error];
    } @finally {
        [lock unlock];
    }
}
- (BOOL)matchesComparison:(NSDictionary *)comparison source:(NSDictionary *)source error:(NSError **)error {
    return [[self currentColosseumComparison:error][@"sha256"] isEqual:comparison[@"sha256"]] &&
        [[self currentLanguageSource:error][@"sha256"] isEqual:source[@"sha256"]];
}
- (NSDictionary *)generateWithRecipe:(NSUInteger)recipe progress:(NSProgress *)progress
                              compiler:(OrreLanguagePackCompiler)compiler error:(NSError **)error {
    NSError *failure=nil;
    NSDictionary *comparison=[self currentColosseumComparison:&failure];
    NSDictionary *source=failure ? nil : [self currentLanguageSource:&failure];
    if (failure || !recipe || !compiler || !comparison || !source || progress.cancelled) {
        if (error) *error=failure ?: DiscError(@"比較用の GC6E01 と日本語素材用の GC6J01 の選択、または生成設定を確認してください。");
        return nil;
    }
    int comparisonFD=-1,sourceFD=-1;
    OrreDiscReader *us=OpenPackInput(comparison,OrreDiscColosseumComparison,progress,&comparisonFD);
    OrreDiscReader *jp=us ? OpenPackInput(source,OrreDiscLanguageSource,progress,&sourceFD) : NULL;
    NSDictionary *identity=@{@"comparison_game_id":comparison[@"game_id"],
        @"comparison_sha256":comparison[@"sha256"],@"comparison_dol_sha1":comparison[@"dol_sha1"],
        @"source_game_id":source[@"game_id"],@"source_sha256":source[@"sha256"],
        @"source_dol_sha1":source[@"dol_sha1"],@"recipe":@(recipe),@"adapter":@2};
    NSDictionary *existing=jp ? [self currentLanguagePack:nil] : nil;
    BOOL reuse=[existing[@"inputs"] isEqual:identity];
    NSDictionary *compiled=nil;
    @try {
        if (jp && !reuse && !progress.cancelled) compiled=compiler(us,jp,progress,&failure);
    } @finally {
        if (us) orre_disc_reader_close(us);
        if (jp) orre_disc_reader_close(jp);
        if (comparisonFD>=0) close(comparisonFD);
        if (sourceFD>=0) close(sourceFD);
    }
    if (reuse && !progress.cancelled) {
        @synchronized (OrreDiscStore.class) {
            if ([self matchesComparison:comparison source:source error:&failure]) return existing;
        }
    }
    if (failure || compiled.count!=PackFiles().count || progress.cancelled) {
        if (error) *error=failure ?: DiscError(@"日本語パックの入力照合または生成を完了できませんでした。");
        return nil;
    }

    NSFileManager *fm=NSFileManager.defaultManager;
    NSURL *base=[self packDirectory];
    NSString *identifier=NSUUID.UUID.UUIDString;
    NSURL *stage=[base URLByAppendingPathComponent:[@"staging-" stringByAppendingString:identifier] isDirectory:YES];
    NSURL *installed=[base URLByAppendingPathComponent:identifier isDirectory:YES];
    NSMutableDictionary *files=[NSMutableDictionary dictionary];
    BOOL moved=NO;
    NSDictionary *published=nil;
    do {
        if (![fm createDirectoryAtURL:base withIntermediateDirectories:NO attributes:nil error:&failure] && !IsDirectory(base)) break;
        failure=nil;
        if (!IsDirectory(base) || !Exclude(base,&failure) ||
            ![fm createDirectoryAtURL:stage withIntermediateDirectories:NO attributes:nil error:&failure] || !Exclude(stage,&failure)) break;
        for (NSString *name in PackFiles()) {
            NSData *bytes=compiled[name];
            if (![bytes isKindOfClass:NSData.class] || !bytes.length || bytes.length>PackFileLimit || progress.cancelled) break;
            NSURL *file=[stage URLByAppendingPathComponent:name];
            if (![bytes writeToURL:file options:NSDataWritingWithoutOverwriting error:&failure] || !Exclude(file,&failure)) break;
            int fd=open(file.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW);
            BOOL synced=fd>=0 && fsync(fd)==0;
            if (fd>=0) close(fd);
            NSString *hash=synced ? HashFile(file,bytes.length,progress) : nil;
            if (!hash) break;
            files[name]=@{@"bytes":@(bytes.length),@"sha256":hash};
        }
        if (files.count!=PackFiles().count || TestFault("after-pack-output") || progress.cancelled ||
            ![fm moveItemAtURL:stage toURL:installed error:&failure]) break;
        moved=YES;
        if (!Exclude(installed,&failure) || TestFault("before-pack-commit")) break;
        NSDictionary *receipt=@{@"pack_format":@1,@"required_store_schema":@2,@"directory":identifier,
            @"inputs":identity,@"files":files};
        @synchronized (OrreDiscStore.class) {
            if ([self matchesComparison:comparison source:source error:&failure] &&
                PublishReceipt(receipt,[self packManifest],progress,&failure)) published=receipt;
        }
    } while (0);
    if (!published) {
        NSURL *abandoned=moved ? installed : stage;
        if (IsDirectory(base) && Inside(abandoned,base)) [fm removeItemAtURL:abandoned error:nil];
        if (error) *error=failure ?: DiscError(@"日本語パックの選択を切り替えられませんでした。以前のパックを維持します。");
    }
    return published;
}
@end
