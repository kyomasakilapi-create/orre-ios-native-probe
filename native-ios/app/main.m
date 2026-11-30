#import <UIKit/UIKit.h>
#import <MetalKit/MetalKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "guest_window.h"
#include "game_subset.h"
#include "disc_header.h"
#include "disc_reader.h"
#include "extra_image.h"
#include "guest_stack.h"
#include "runtime_test.h"
#include "thread_test.h"
#include "os_threads_test.h"
#include <string.h>
#include <stdio.h>

static int OrreReadFile(void *context, uint64_t offset, void *destination, size_t size) {
    @autoreleasepool {
        NSFileHandle *file = (__bridge NSFileHandle *)context;
        NSError *error = nil;
        if (![file seekToOffset:offset error:&error]) return 0;
        NSData *data = [file readDataUpToLength:size error:&error];
        if (error || data.length != size) return 0;
        if (size) memcpy(destination, data.bytes, size);
        return 1;
    }
}

@interface OrreViewController : UIViewController <MTKViewDelegate, UIDocumentPickerDelegate>
@property(nonatomic, strong) UILabel *status;
@property(nonatomic, strong) UIButton *testButton;
@property(nonatomic, strong) UIButton *selectButton;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@property(nonatomic, strong) NSURL *storage;
@end

@implementation OrreViewController
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    self.title = @"Orre ネイティブ技術検証";
    NSURL *documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    self.storage = [documents URLByAppendingPathComponent:@"OrreNative" isDirectory:YES];
    NSError *storageError = nil;
    [NSFileManager.defaultManager createDirectoryAtURL:self.storage withIntermediateDirectories:YES attributes:nil error:&storageError];

    UIStackView *stack = [[UIStackView alloc] init];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 16;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    UIScrollView *scroll = [[UIScrollView alloc] init];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:scroll];
    [scroll addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor],
        [scroll.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor constant:20],
        [stack.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor constant:-20],
        [stack.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor constant:20],
        [stack.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor constant:-20],
        [stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor constant:-40]
    ]];
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (device) {
        self.queue = [device newCommandQueue];
        MTKView *metal = [[MTKView alloc] initWithFrame:CGRectZero device:device];
        metal.delegate = self;
        metal.preferredFramesPerSecond = 30;
        metal.clearColor = MTLClearColorMake(0.04, 0.22, 0.28, 1.0);
        [metal.heightAnchor constraintEqualToConstant:120].active = YES;
        [stack addArrangedSubview:metal];
    }
    UILabel *description = [[UILabel alloc] init];
    description.numberOfLines = 0;
    NSString *version = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"";
    description.text = [NSString stringWithFormat:@"検証版%@。原作ROMは含みません。静的コード、ディスク読み取り、独自スタック上のSDK処理を確認します。ゲーム全体の実行は、まだ実装していません。", version];
    [stack addArrangedSubview:description];
    self.testButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.testButton setTitle:@"静的コードとSDKを検証" forState:UIControlStateNormal];
    [self.testButton addTarget:self action:@selector(runProbe) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.testButton];
    UIButton *select = [UIButton buttonWithType:UIButtonTypeSystem];
    self.selectButton = select;
    [select setTitle:@"ディスクファイルを確認" forState:UIControlStateNormal];
    [select addTarget:self action:@selector(selectDisc) forControlEvents:UIControlEventTouchUpInside];
    select.enabled = storageError == nil;
    [stack addArrangedSubview:select];
    self.status = [[UILabel alloc] init];
    self.status.numberOfLines = 0;
    self.status.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    self.status.text = storageError ? storageError.localizedDescription : @"検証を開始できます。";
    [stack addArrangedSubview:self.status];
}

- (void)drawInMTKView:(MTKView *)view {
    MTLRenderPassDescriptor *pass = view.currentRenderPassDescriptor;
    id<CAMetalDrawable> drawable = view.currentDrawable;
    if (!pass || !drawable || !self.queue) return;
    id<MTLCommandBuffer> buffer = [self.queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    [encoder endEncoding];
    [buffer presentDrawable:drawable];
    [buffer commit];
}
- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {}

- (void)runProbe {
    self.testButton.enabled = NO;
    self.selectButton.enabled = NO;
    self.status.text = @"静的変換とデータ領域を検証しています…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char message[4096];
        int success = 1;
        for (unsigned repeat = 0; repeat < 2 && success; ++repeat) {
            success = orre_native_full_self_test(message, sizeof(message));
            if (success) {
                char readerMessage[512];
                success = orre_disc_reader_self_test(readerMessage, sizeof(readerMessage));
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", readerMessage);
            }
            if (success) {
                char extraMessage[1024];
                success = orre_extra_runtime_self_test(extraMessage, sizeof(extraMessage));
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", extraMessage);
            }
            if (success) {
                char stackMessage[1024];
                success = orre_guest_stack_self_test(stackMessage, sizeof(stackMessage));
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", stackMessage);
            }
            if (success) {
                char runtimeMessage[1024];
                NSString *fixture = [NSBundle.mainBundle pathForResource:@"runtime_fixture" ofType:@"iso"];
                success = orre_runtime_services_self_test(fixture.fileSystemRepresentation, runtimeMessage, sizeof(runtimeMessage));
                if (!fixture) snprintf(runtimeMessage, sizeof(runtimeMessage), "合成試験ファイルが見つかりません。");
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", runtimeMessage);
            }
            if (success) {
                char threadMessage[1024];
                success = orre_thread_stacks_self_test(threadMessage, sizeof(threadMessage));
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", threadMessage);
            }
            if (success) {
                char threadMessage[1024];
                success = orre_os_threads_self_test(threadMessage, sizeof(threadMessage));
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n%s", threadMessage);
            }
        }
        if (success) {
            size_t used = strlen(message);
            snprintf(message + used, sizeof(message) - used, "\n全検証を2回実行し、再初期化と解放も確認しました。");
        }
        NSString *detail = [NSString stringWithUTF8String:message] ?: @"検証結果の文字列を読み取れませんでした。";
        NSString *result = [NSString stringWithFormat:@"%@\n%@", success ? @"成功" : @"確認が必要です", detail];
        NSData *log = [result dataUsingEncoding:NSUTF8StringEncoding];
        [log writeToURL:[self.storage URLByAppendingPathComponent:@"probe-result.txt"] options:NSDataWritingAtomic error:nil];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.text = result;
            self.testButton.enabled = YES;
            self.selectButton.enabled = YES;
        });
    });
}

- (void)selectDisc {
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:NO];
    picker.delegate = self;
    picker.allowsMultipleSelection = NO;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    NSURL *url = urls.firstObject;
    if (!url) return;
    self.testButton.enabled = NO;
    self.selectButton.enabled = NO;
    self.status.text = @"ディスクの内部を読み取っています…\nクラウド上のファイルは、ダウンロードに時間がかかる場合があります。";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BOOL scoped = [url startAccessingSecurityScopedResource];
        __block NSData *header = nil;
        __block NSError *readError = nil;
        __block uint64_t fileSize = 0;
        __block BOOL interiorSuccess = NO;
        __block OrreDiscLayout layout = {0};
        __block OrreDiscBoot boot = {0};
        __block OrreDiscRevision revision = {0};
        __block BOOL revisionRead = NO;
        __block BOOL pinnedXD = NO;
        __block NSString *revisionDetail = @"未確認";
        __block NSString *dolHash = @"未確認";
        __block BOOL memoryPlaced = NO;
        __block NSString *placementDetail = @"未実施";
        __block NSString *interiorResult = @"内部読み取りは未確認です。";
        NSFileCoordinator *coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError *coordinationError = nil;
        [coordinator coordinateReadingItemAtURL:url options:0 error:&coordinationError byAccessor:^(NSURL *coordinatedURL) {
            NSFileHandle *file = [NSFileHandle fileHandleForReadingFromURL:coordinatedURL error:&readError];
            if (file) {
                unsigned long long length = 0;
                if ([file seekToEndReturningOffset:&length error:&readError] && [file seekToOffset:0 error:&readError]) {
                    fileSize = length;
                    header = [file readDataUpToLength:512 error:&readError];
                    if (!readError) {
                        char message[512] = {0};
                        OrreDiscReader *reader = orre_disc_reader_open(OrreReadFile, (__bridge void *)file, fileSize, message, sizeof(message));
                        if (reader) {
                            interiorSuccess = orre_disc_reader_inspect(reader, &layout);
                            if (!interiorSuccess) snprintf(message, sizeof(message), "%s", orre_disc_reader_error(reader));
                            if (interiorSuccess) {
                                revisionRead = orre_disc_reader_revision(reader, &revision);
                                if (revisionRead) {
                                    char hex[41];
                                    for (size_t i = 0; i < 20; ++i) snprintf(hex + i * 2, 3, "%02x", revision.dol_sha1[i]);
                                    dolHash = [NSString stringWithUTF8String:hex];
                                    pinnedXD = orre_disc_revision_is_pinned_xd(&revision);
                                    revisionDetail = pinnedXD ? @"固定版と一致" : (!memcmp(revision.game_id, "GXXE01", 6) ? @"固定版と不一致（別版・変更等の可能性）" : @"XD米国版の照合対象外");
                                } else {
                                    revisionDetail = [NSString stringWithUTF8String:orre_disc_reader_error(reader)] ?: @"照合失敗";
                                }
                                OrreGuestWindow guest = {0};
                                if (orre_guest_window_open(&guest)) {
                                    memoryPlaced = orre_disc_reader_load_mem1(reader, guest.mem1, ORRE_MEM1_SIZE, &boot);
                                    placementDetail = memoryPlaced ? @"成功" : ([NSString stringWithUTF8String:orre_disc_reader_error(reader)] ?: @"配置失敗");
                                    orre_guest_window_close(&guest);
                                } else {
                                    placementDetail = [NSString stringWithUTF8String:orre_guest_window_error()] ?: @"領域確保失敗";
                                }
                            }
                            orre_disc_reader_close(reader);
                        }
                        if (interiorSuccess) {
                            NSString *compression = layout.rvz ? (layout.codec == 5 ? @"Zstandard" : @"非圧縮") : @"非圧縮ISO";
                            interiorResult = [NSString stringWithFormat:@"内部読み取り: 成功\n圧縮: %@\nDOL: コード%u・データ%uセクション\nDOLの読取量: %lluバイト\nFST: %u項目・%uファイル\nMEM1配置: %@\n開始アドレス: %08X\nアリーナ: %08X–%08X\nXD移植用DOL: %@\nDOL SHA-1: %@\nゲーム起動・全ファイルの内容照合は未実装です。", compression, layout.code_sections, layout.data_sections, (unsigned long long)layout.dol_bytes_read, layout.fst_entries, layout.file_count, placementDetail, boot.entry, boot.arena_low, boot.arena_high, revisionDetail, dolHash];
                        } else {
                            NSString *detail = [NSString stringWithUTF8String:message] ?: @"詳細を表示できませんでした。";
                            interiorResult = [@"内部読み取りは完了していません。\n" stringByAppendingString:detail];
                        }
                    }
                }
                [file closeAndReturnError:nil];
            }
        }];
        NSError *error = readError ?: coordinationError;
        NSString *format = @"未対応または壊れた形式";
        NSString *gameID = @"未確認";
        NSString *region = @"未確認";
        OrreDiscInfo disc = {0};
        BOOL identified = !error && orre_disc_identify(header.bytes, header.length, fileSize, &disc);
        if (identified) {
            format = disc.rvz ? @"RVZ" : @"GameCubeディスクイメージ";
            gameID = [NSString stringWithUTF8String:disc.game_id];
            region = disc.region == 1 ? @"日本" : disc.region == 2 ? @"米国" : disc.region == 3 ? @"欧州" : @"その他";
        }
        NSError *bookmarkError = nil;
        NSData *bookmark = identified ? [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&bookmarkError] : nil;
        if (bookmark) [bookmark writeToURL:[self.storage URLByAppendingPathComponent:@"disc.bookmark"] options:NSDataWritingAtomic error:&bookmarkError];
        NSDictionary *metadata = @{@"ファイル名": url.lastPathComponent, @"形式": format, @"ゲームID": gameID, @"地域": region,
                                   @"ファイルサイズ": @(fileSize), @"展開後サイズ": @(disc.decoded_size), @"米国版入力の候補": @(disc.native_input_candidate),
                                   @"内部読み取り成功": @(interiorSuccess), @"DOL読取バイト数": @(layout.dol_bytes_read),
                                   @"DOL版照合の読取成功": @(revisionRead), @"固定版XDのDOLに一致": @(pinnedXD),
                                   @"DOL SHA-1": dolHash, @"DOLファイル範囲": @(revision.dol_size),
                                   @"ディスク番号": @(revision.disc_number), @"ディスク版番号": @(revision.revision),
                                   @"MEM1配置成功": @(memoryPlaced), @"開始アドレス": @(boot.entry),
                                   @"アリーナ下限": @(boot.arena_low), @"アリーナ上限": @(boot.arena_high),
                                   @"DOLコードセクション数": @(layout.code_sections), @"DOLデータセクション数": @(layout.data_sections),
                                   @"FST項目数": @(layout.fst_entries), @"FSTファイル数": @(layout.file_count), @"内部結果": interiorResult,
                                   @"状態": @"構造・DOLの版照合。ゲーム起動・全アセットの同一性確認は未実装"};
        NSData *json = [NSJSONSerialization dataWithJSONObject:metadata options:NSJSONWritingPrettyPrinted error:nil];
        if (json) [json writeToURL:[self.storage URLByAppendingPathComponent:@"disc-selection.json"] options:NSDataWritingAtomic error:nil];
        if (scoped) [url stopAccessingSecurityScopedResource];
        NSString *compatibility = [gameID isEqualToString:@"GXXE01"] ? (pinnedXD ? @"固定版XDのDOLを確認" : @"固定版XDのDOLへの適合は未確認") : [gameID isEqualToString:@"GC6J01"] ? @"日本版向けの対応が必要" : @"入力条件は未確認";
        NSString *result = error ? error.localizedDescription : [NSString stringWithFormat:@"%@\n形式: %@\nID: %@\n地域: %@\n移植用の対応: %@\n%@%@", url.lastPathComponent, format, gameID, region, compatibility, interiorResult, bookmarkError ? @"\n参照情報を保存できませんでした。" : @""];
        NSData *resultData = [result dataUsingEncoding:NSUTF8StringEncoding];
        [resultData writeToURL:[self.storage URLByAppendingPathComponent:@"disc-read-result.txt"] options:NSDataWritingAtomic error:nil];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.text = result;
            self.testButton.enabled = YES;
            self.selectButton.enabled = YES;
        });
    });
}
@end

@interface OrreAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
@implementation OrreAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UINavigationController alloc] initWithRootViewController:[[OrreViewController alloc] init]];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char *argv[]) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(OrreAppDelegate.class)); }
}
