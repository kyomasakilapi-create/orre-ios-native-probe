#import <UIKit/UIKit.h>
#import <MetalKit/MetalKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "guest_window.h"
#include "game_subset.h"
#include "disc_header.h"
#include <string.h>

@interface OrreViewController : UIViewController <MTKViewDelegate, UIDocumentPickerDelegate>
@property(nonatomic, strong) UILabel *status;
@property(nonatomic, strong) UIButton *testButton;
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
    [self.view addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor constant:20],
        [stack.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor constant:-20],
        [stack.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:20],
        [stack.bottomAnchor constraintLessThanOrEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor constant:-20]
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
    description.text = @"原作ROMを含まない検証用アプリです。基本処理と、公開ソースから変換した限定的な原作関数を確認します。ゲーム全体の実行は、まだ実装していません。";
    [stack addArrangedSubview:description];
    self.testButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.testButton setTitle:@"静的コードとメモリーを検証" forState:UIControlStateNormal];
    [self.testButton addTarget:self action:@selector(runProbe) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.testButton];
    UIButton *select = [UIButton buttonWithType:UIButtonTypeSystem];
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
    self.status.text = @"静的変換とデータ領域を検証しています…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char message[3072];
        int success = orre_native_full_self_test(message, sizeof(message));
        NSString *detail = [NSString stringWithUTF8String:message] ?: @"検証結果の文字列を読み取れませんでした。";
        NSString *result = [NSString stringWithFormat:@"%@\n%@", success ? @"成功" : @"確認が必要です", detail];
        NSData *log = [result dataUsingEncoding:NSUTF8StringEncoding];
        [log writeToURL:[self.storage URLByAppendingPathComponent:@"probe-result.txt"] options:NSDataWritingAtomic error:nil];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.text = result;
            self.testButton.enabled = YES;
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
    self.status.text = @"ファイルの先頭を確認しています…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BOOL scoped = [url startAccessingSecurityScopedResource];
        __block NSData *header = nil;
        __block NSError *readError = nil;
        __block uint64_t fileSize = 0;
        NSFileCoordinator *coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError *coordinationError = nil;
        [coordinator coordinateReadingItemAtURL:url options:0 error:&coordinationError byAccessor:^(NSURL *coordinatedURL) {
            NSFileHandle *file = [NSFileHandle fileHandleForReadingFromURL:coordinatedURL error:&readError];
            if (file) {
                unsigned long long length = 0;
                if ([file seekToEndReturningOffset:&length error:&readError] && [file seekToOffset:0 error:&readError]) {
                    fileSize = length;
                    header = [file readDataUpToLength:512 error:&readError];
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
            format = disc.rvz ? @"RVZ（ヘッダー構造のみ確認）" : @"GameCubeディスクイメージ";
            gameID = [NSString stringWithUTF8String:disc.game_id];
            region = disc.region == 1 ? @"日本" : disc.region == 2 ? @"米国" : disc.region == 3 ? @"欧州" : @"その他";
        }
        NSError *bookmarkError = nil;
        NSData *bookmark = identified ? [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&bookmarkError] : nil;
        if (bookmark) [bookmark writeToURL:[self.storage URLByAppendingPathComponent:@"disc.bookmark"] options:NSDataWritingAtomic error:&bookmarkError];
        NSDictionary *metadata = @{@"ファイル名": url.lastPathComponent, @"形式": format, @"ゲームID": gameID, @"地域": region,
                                   @"ファイルサイズ": @(fileSize), @"展開後サイズ": @(disc.decoded_size), @"米国版入力の候補": @(disc.native_input_candidate),
                                   @"状態": @"ヘッダー確認のみ。ゲーム起動・完全性検証は未実装"};
        NSData *json = [NSJSONSerialization dataWithJSONObject:metadata options:NSJSONWritingPrettyPrinted error:nil];
        if (json) [json writeToURL:[self.storage URLByAppendingPathComponent:@"disc-selection.json"] options:NSDataWritingAtomic error:nil];
        if (scoped) [url stopAccessingSecurityScopedResource];
        NSString *result = error ? error.localizedDescription : [NSString stringWithFormat:@"%@\n形式: %@\nID: %@\n地域: %@\nOrre入力候補（米国版）: %@\n現在は識別のみ。ゲーム起動・全データ検証は未実装です。%@", url.lastPathComponent, format, gameID, region, disc.native_input_candidate ? @"はい" : @"対象外または未確認", bookmarkError ? @"\n参照情報を保存できませんでした。" : @""];
        dispatch_async(dispatch_get_main_queue(), ^{ self.status.text = result; });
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
