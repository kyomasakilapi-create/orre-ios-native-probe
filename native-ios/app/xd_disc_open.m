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

static NSString *receiptField(NSDictionary *receipt, NSString *key) {
    id value=receipt[key];
    if (![value isKindOfClass:NSString.class] || ![value length] || [value length]>512) return @"不明";
    return [[value componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
}

NSString *OrreOfficialXdSourceStatus(NSDictionary *receipt, NSError *error) {
    if (!receipt && !error) return @"GXXJ01 素材用ディスク未選択";
    return [NSString stringWithFormat:@"日本版XD素材｜ID %@ disc %@ rev %@ ／ ファイル %@ B ／ 展開 %@ B ／ DOL SHA-1 %@ ／ %@",
        receiptField(receipt,@"game_id"), receipt[@"disc_number"] ?: @"—", receipt[@"revision"] ?: @"—",
        receipt[@"bytes"] ?: @"—", receipt[@"logical_bytes"] ?: @"—", receiptField(receipt,@"dol_sha1"),
        error ? @"照合失敗" : @"照合成功"];
}

NSString *OrreJapaneseSourceStatus(NSDictionary *receipt, NSError *error) {
    if (!receipt && !error) return @"GC6J01 素材用ディスク未選択（保存情報なし）";
    NSString *result=error ? [@"照合失敗 " stringByAppendingString:error.localizedDescription] : @"照合成功（ID・版・DOL）";
    return [NSString stringWithFormat:@"日本語素材用ディスク｜保存ID %@ ／ 保存ファイル名 %@ ／ 取り込み元 %@ ／ %@",
        receiptField(receipt,@"game_id"),receiptField(receipt,@"filename"),receiptField(receipt,@"original_filename"),result];
}

NSString *OrreJapaneseDisplayStatus(BOOL requested, NSDictionary *receipt, NSError *error) {
    if (requested && receipt && !error)
        return @"XD日本語表示の希望 オン ／ 起動時にパックと字形を確認します。";
    NSString *reason=!requested ? @"日本語表示設定がオフ" :
        error ? @"素材用ディスクの照合失敗" : @"GC6J01 素材用ディスク未選択";
    return [NSString stringWithFormat:@"XD日本語表示の希望 %@ ／ ゲーム内表示 英語（%@）",requested ? @"オン" : @"オフ",reason];
}

@implementation OrreRetailDisc {
    int _descriptor;
}
- (instancetype)initWithStore:(OrreDiscStore *)store error:(NSError **)error {
    return [self initWithStore:store gameID:nil error:error];
}
- (instancetype)initWithStore:(OrreDiscStore *)store gameID:(NSString *)requestedGameID error:(NSError **)error {
    self = [super init];
    if (!self) return nil;
    _descriptor = -1;
    NSError *problem = nil;
    NSDictionary *receipt = requestedGameID ? [store runtimeForGameID:requestedGameID error:&problem] :
        [store selectedRuntime:&problem];
    if (!receipt) {
        if (error) *error = problem ?: launchError([NSString stringWithFormat:
            @"起動するディスクがありません。%@にコピーしてから取り込んでください。", OrreDiscInboxLocation]);
        return nil;
    }
    NSString *gameID = receipt[@"game_id"];
    const BOOL xd = [gameID isEqual:@"GXXE01"];
    if (!xd && ![gameID isEqual:@"GC6E01"]) {
        if (error) *error = launchError(@"選択されたディスクIDは実行用に対応していません。");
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
    const BOOL verified = xd ? orre_disc_revision_is_pinned_xd(&revision) :
        orre_disc_revision_is_pinned_colosseum(&revision);
    if (!verified) {
        if (error) *error = launchError([NSString stringWithFormat:
            @"ディスクの版が%@の固定リビジョンに一致しません。", xd ? @"北米版XD" : @"北米版コロシアム"]);
        return nil;
    }
    _title = xd ? OrreRetailTitleXD : OrreRetailTitleColosseum;
    _revision = revision;
    return self;
}
- (void)dealloc {
    if (_reader) orre_disc_reader_close(_reader);
    if (_descriptor >= 0) close(_descriptor);
}
@end
