#import "xd_text_pack_store.h"
#import "xd_text_pack.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static NSString *const StoreName = @"xd-text-packs";
static const char ActiveName[] = "active.json";

typedef NS_ENUM(NSInteger, OrreXdTextPackStoreCode) {
    OrreXdTextPackStoreWrongRevision = 1,
    OrreXdTextPackStoreSourceUnreadable,
    OrreXdTextPackStoreUnavailable,
    OrreXdTextPackStoreCouldNotStage,
    OrreXdTextPackStoreCancelled,
    OrreXdTextPackStoreCouldNotActivate,
    OrreXdTextPackStoreInvalidActive,
};

static void StoreError(NSError **error, OrreXdTextPackStoreCode code, NSString *message) {
    if (error) *error = [NSError errorWithDomain:@"OrreXdTextPackStore" code:code
                                       userInfo:@{NSLocalizedDescriptionKey: message}];
}

static BOOL CheckRevision(const OrreDiscRevision *revision, NSError **error) {
    if (orre_disc_revision_is_pinned_xd(revision)) return YES;
    StoreError(error, OrreXdTextPackStoreWrongRevision, @"固定版の北米版XDを確認できません。");
    return NO;
}

static BOOL SameContents(const struct stat *before, const struct stat *after) {
    return before->st_size == after->st_size &&
        before->st_mtimespec.tv_sec == after->st_mtimespec.tv_sec &&
        before->st_mtimespec.tv_nsec == after->st_mtimespec.tv_nsec &&
        before->st_ctimespec.tv_sec == after->st_ctimespec.tv_sec &&
        before->st_ctimespec.tv_nsec == after->st_ctimespec.tv_nsec;
}

static NSData *ReadPack(int fd, struct stat *snapshot) {
    struct stat before, after;
    if (fstat(fd, &before) || !S_ISREG(before.st_mode) || before.st_size <= 0 ||
        (uint64_t)before.st_size > OrreXdTextPackMaxBytes) return nil;

    NSMutableData *bytes = [NSMutableData dataWithLength:(NSUInteger)before.st_size];
    unsigned char *output = bytes.mutableBytes;
    off_t offset = 0;
    while (offset < before.st_size) {
        ssize_t amount = pread(fd, output + offset, (size_t)(before.st_size - offset), offset);
        if (amount < 0 && errno == EINTR) continue;
        if (amount <= 0) return nil;
        offset += amount;
    }
    if (fstat(fd, &after) || !SameContents(&before, &after)) return nil;
    if (snapshot) *snapshot = after;
    return bytes;
}

static NSData *ReadSelectedFile(NSURL *url) {
    if (!url.isFileURL) return nil;
    const BOOL scoped = [url startAccessingSecurityScopedResource];
    int fd = open(url.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    @try {
        return fd >= 0 ? ReadPack(fd, NULL) : nil;
    } @finally {
        if (fd >= 0) close(fd);
        if (scoped) [url stopAccessingSecurityScopedResource];
    }
}

static BOOL ExcludeFromBackup(NSURL *url) {
    NSNumber *excluded = nil;
    return [url setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:NULL] &&
        [url getResourceValue:&excluded forKey:NSURLIsExcludedFromBackupKey error:NULL] &&
        excluded.boolValue;
}

static BOOL WritePack(int fd, NSData *data) {
    const unsigned char *bytes = data.bytes;
    size_t left = data.length;
    while (left) {
        ssize_t written = write(fd, bytes, left);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return NO;
        bytes += written;
        left -= (size_t)written;
    }
    return YES;
}

static BOOL SameStagedFile(int directory, const char *name, const struct stat *file) {
    struct stat entry;
    return !fstatat(directory, name, &entry, AT_SYMLINK_NOFOLLOW) && S_ISREG(entry.st_mode) &&
        entry.st_dev == file->st_dev && entry.st_ino == file->st_ino && SameContents(file, &entry);
}

@implementation OrreXdTextPackStore {
    NSURL *_root;
    NSURL *_directory;
}

- (instancetype)initWithRoot:(NSURL *)root {
    if ((self = [super init])) {
        _root = [root copy];
        _directory = [_root URLByAppendingPathComponent:StoreName isDirectory:YES];
    }
    return self;
}

// The supplied OrreDiscStore root belongs to the app. Openat keeps all store entries
// relative to that directory, even if a pathname changes during the operation.
- (int)openDirectoryCreating:(BOOL)create missing:(BOOL *)missing {
    *missing = NO;
    if (!_root.isFileURL) return -1;
    const char *path = _root.fileSystemRepresentation;
    if (create && mkdir(path, 0700) && errno != EEXIST) return -1;
    int root = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (root < 0) {
        *missing = errno == ENOENT;
        return -1;
    }
    int fd = -1;
    if (!create || (ExcludeFromBackup(_root) &&
        (mkdirat(root, StoreName.UTF8String, 0700) == 0 || errno == EEXIST))) {
        fd = openat(root, StoreName.UTF8String, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        *missing = fd < 0 && errno == ENOENT;
    }
    close(root);
    return fd;
}

- (OrreXdTextPack *)importFromURL:(NSURL *)source revision:(const OrreDiscRevision *)revision error:(NSError **)error {
    return [self importFromURL:source revision:revision beforeActivation:nil error:error];
}

- (OrreXdTextPack *)importFromURL:(NSURL *)source revision:(const OrreDiscRevision *)revision
                beforeActivation:(BOOL (^)(void))beforeActivation error:(NSError **)error {
    if (error) *error = nil;
    if (!CheckRevision(revision, error)) return nil;
    @synchronized (OrreXdTextPackStore.class) {
        NSData *data = ReadSelectedFile(source);
        if (!data) {
            StoreError(error, OrreXdTextPackStoreSourceUnreadable, @"選んだファイルを読み取れません。");
            return nil;
        }
        NSData *normalized = nil;
        OrreXdTextPack *pack = [OrreXdTextPack packWithData:data normalizedData:&normalized error:error];
        if (!pack) return nil;

        BOOL missing;
        int directory = [self openDirectoryCreating:YES missing:&missing];
        if (directory < 0) {
            StoreError(error, OrreXdTextPackStoreUnavailable, @"言語パックの端末内フォルダーを開けません。");
            return nil;
        }

        __attribute__((objc_precise_lifetime)) NSString *stage =
            [NSString stringWithFormat:@"%@.pending", NSUUID.UUID.UUIDString];
        const char *name = stage.UTF8String;
        int fd = -1;
        BOOL activated = NO;
        @try {
            if (ExcludeFromBackup(_directory))
                fd = openat(directory, name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            NSURL *stagedURL = [_directory URLByAppendingPathComponent:stage];
            if (fd < 0 || !ExcludeFromBackup(stagedURL) || !WritePack(fd, normalized) || fsync(fd)) {
                StoreError(error, OrreXdTextPackStoreCouldNotStage, @"言語パックを端末内に保存できません。");
                return nil;
            }
            struct stat snapshot;
            if (![ReadPack(fd, &snapshot) isEqualToData:normalized]) {
                StoreError(error, OrreXdTextPackStoreCouldNotStage, @"保存した言語パックの内容を確認できません。");
                return nil;
            }
            if (beforeActivation && !beforeActivation()) {
                StoreError(error, OrreXdTextPackStoreCancelled, @"言語パックの取り込みを取り消しました。");
                return nil;
            }
            // Activation is one rename of the preflighted inode, with no intermediate active state.
            if (!SameStagedFile(directory, name, &snapshot) || renameat(directory, name, directory, ActiveName)) {
                StoreError(error, OrreXdTextPackStoreCouldNotActivate, @"言語パックを切り替えられません。");
                return nil;
            }
            activated = YES;
            return pack;
        } @finally {
            if (fd >= 0) {
                close(fd);
                if (!activated) unlinkat(directory, name, 0);
            }
            close(directory);
        }
    }
}

- (OrreXdTextPack *)activeForRevision:(const OrreDiscRevision *)revision error:(NSError **)error {
    if (error) *error = nil;
    if (!CheckRevision(revision, error)) return nil;
    @synchronized (OrreXdTextPackStore.class) {
        BOOL missing;
        int directory = [self openDirectoryCreating:NO missing:&missing];
        if (directory < 0) {
            if (!missing) StoreError(error, OrreXdTextPackStoreUnavailable, @"言語パックの端末内フォルダーを開けません。");
            return nil;
        }
        int fd = openat(directory, ActiveName, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        missing = fd < 0 && errno == ENOENT;
        NSData *data = nil;
        @try {
            if (fd >= 0) data = ReadPack(fd, NULL);
        } @finally {
            if (fd >= 0) close(fd);
            close(directory);
        }
        if (data) return [OrreXdTextPack packWithData:data error:error];
        if (!missing) StoreError(error, OrreXdTextPackStoreInvalidActive, @"保存済みの言語パックを読み取れません。");
        return nil;
    }
}

@end
