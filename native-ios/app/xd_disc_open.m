#import "xd_disc_open.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int readAt(void *context, uint64_t offset, void *destination, size_t bytes) {
    const int descriptor = *(const int *)context;
    if (offset > INT64_MAX || bytes > INT64_MAX - offset) return 0;
    unsigned char *next = destination;
    while (bytes) {
        ssize_t count = pread(descriptor, next, bytes, (off_t)offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return 0;
        next += count;
        offset += (uint64_t)count;
        bytes -= (size_t)count;
    }
    return 1;
}

static NSError *launchError(NSString *message) {
    return [NSError errorWithDomain:@"OrreRetailDisc" code:1 userInfo:@{NSLocalizedDescriptionKey:message}];
}

@implementation OrreRetailDisc {
    int _descriptor;
}
- (instancetype)initWithStore:(OrreDiscStore *)store error:(NSError **)error {
    self = [super init];
    if (!self) return nil;
    _descriptor = -1;
    NSError *problem = nil;
    NSDictionary *receipt = [store current:&problem];
    if (!receipt) {
        if (error) *error = problem ?: launchError([NSString stringWithFormat:
            @"起動するディスクがありません。%@にコピーしてから取り込んでください。", OrreDiscInboxLocation]);
        return nil;
    }
    if (![receipt[@"game_id"] isEqual:@"GXXE01"]) {
        if (error) *error = launchError(@"この候補が起動できるのは北米版XD（GXXE01）の固定リビジョンです。");
        return nil;
    }
    NSURL *url = receipt[@"local_url"];
    _descriptor = open(url.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat info;
    if (_descriptor < 0 || fstat(_descriptor, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        (uint64_t)info.st_size != [receipt[@"bytes"] unsignedLongLongValue]) {
        if (error) *error = launchError(@"取り込み済みディスクを読み取れません。");
        return nil;
    }

    char detail[256] = {0};
    OrreDiscRevision revision;
    _reader = orre_disc_reader_open(readAt, &_descriptor, (uint64_t)info.st_size, detail, sizeof detail);
    if (!_reader || !orre_disc_reader_revision(_reader, &revision)) {
        if (error) *error = launchError(@"取り込み済みディスクの読み出しまたは版の確認に失敗しました。");
        return nil;
    }
    if (!orre_disc_revision_is_pinned_xd(&revision)) {
        if (error) *error = launchError(@"ディスクの版が北米版XDの固定リビジョンに一致しません。");
        return nil;
    }
    return self;
}
- (void)dealloc {
    if (_reader) orre_disc_reader_close(_reader);
    if (_descriptor >= 0) close(_descriptor);
}
@end
