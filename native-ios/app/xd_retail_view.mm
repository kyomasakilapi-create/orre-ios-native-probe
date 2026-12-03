#import "xd_retail_view.h"
#import "xd_disc_open.h"
#include "xd_bootstrap.h"
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <atomic>

static NSURL *bootMessageURL(void) {
    NSURL *cache = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
    return [cache URLByAppendingPathComponent:@"orre-last-start.txt"];
}

static void saveBootMessage(NSString *message) {
    [message writeToURL:bootMessageURL() atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}

NSString *orre_xd_last_boot_message(void) {
    NSString *message = [NSString stringWithContentsOfURL:bootMessageURL() encoding:NSUTF8StringEncoding error:NULL];
    return message ?: [NSUserDefaults.standardUserDefaults stringForKey:@"orre.original.last-start-phase"];
}

@interface OrreRetailController : UIViewController
- (instancetype)initWithStore:(OrreDiscStore *)store;
- (void)reportPhase:(OrreXdBootPhase)phase;
- (void)presentFrame:(const OrreVideoFrame *)frame;
@end

static int startRenderer(void *) {
    if (!glmtl::init({})) return 0;
    GXPC_SetAutoPresent(0);
    if (GXPC_Init(glmtl::getProc, 1)) return 1;
    glmtl::shutdown();
    return 0;
}

static void stopRenderer(void *) {
    GXPC_Shutdown();
    glmtl::shutdown();
}

static void reportPhase(void *context, OrreXdBootPhase phase) {
    [(__bridge OrreRetailController *)context reportPhase:phase];
}

static void presentFrame(void *context, const OrreVideoFrame *frame) {
    [(__bridge OrreRetailController *)context presentFrame:frame];
}

@implementation OrreRetailController {
    OrreDiscStore *_store;
    UILabel *_status;
    UIImageView *_screen;
    std::atomic_bool _framePending;
    BOOL _started;
    BOOL _firstFrame;
}

- (instancetype)initWithStore:(OrreDiscStore *)store {
    if ((self = [super initWithNibName:nil bundle:nil])) _store = store;
    return self;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"原作の起動";
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    _status = [UILabel new];
    _status.text = @"使用中のディスクを確認しています。";
    _status.numberOfLines = 0;
    _status.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
    _status.adjustsFontForContentSizeCategory = YES;
    _status.translatesAutoresizingMaskIntoConstraints = NO;
    _screen = [UIImageView new];
    _screen.contentMode = UIViewContentModeScaleAspectFit;
    _screen.backgroundColor = UIColor.blackColor;
    _screen.accessibilityLabel = @"原作の画面";
    _screen.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_status];
    [self.view addSubview:_screen];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [_status.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
        [_status.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        [_status.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12],
        [_screen.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [_screen.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [_screen.topAnchor constraintEqualToAnchor:_status.bottomAnchor constant:12],
        [_screen.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor]
    ]];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_started) return;
    _started = YES;
    _framePending.store(false);
    saveBootMessage(_status.text);
    self.navigationItem.hidesBackButton = YES;
    self.navigationController.interactivePopGestureRecognizer.enabled = NO;

    NSThread *game = [[NSThread alloc] initWithBlock:^{
        @autoreleasepool {
            NSError *error = nil;
            __attribute__((objc_precise_lifetime)) OrreRetailDisc *disc = [[OrreRetailDisc alloc] initWithStore:self->_store error:&error];
            NSString *message = error.localizedDescription;
            if (disc) {
                const OrreXdBootHost host{(__bridge void *)self, startRenderer, stopRenderer, presentFrame, reportPhase};
                char detail[512] = {};
                int completed = orre_xd_boot_retail(disc.reader, &host, detail, sizeof detail);
                if (completed) message = @"原作が終了しました。";
                else if (detail[0]) message = [NSString stringWithUTF8String:detail];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                self->_status.text = message ?: @"原作の起動に失敗しました。";
                self.navigationItem.hidesBackButton = NO;
                self.navigationController.interactivePopGestureRecognizer.enabled = YES;
            });
        }
    }];
    game.name = @"Orre original";
    game.qualityOfService = NSQualityOfServiceUserInitiated;
    game.stackSize = 2 * 1024 * 1024;
    [game start];
}

- (void)reportPhase:(OrreXdBootPhase)phase {
    static NSString *const phases[] = {@"ディスク照合済み", @"OS・DVD・描画を初期化しました",
        @"原作の初期化関数を実行しました", @"原作を実行中。初回画面を待っています", @"原作が終了しました"};
    static NSString *const steps[] = {@"原作の版を設定", @"起動設定を読み込み", @"原作のメモリーを初期化",
        @"副メモリー領域を準備", @"描画初期化へ移行", @"描画の初期状態を設定", @"映像出力を準備",
        @"映像出力モードを設定", @"GPUとFIFOを初期化", @"映像出力の初期コピー", @"初回画面を準備",
        @"音声用メモリーを準備", @"音声を初期化", @"DVD処理を開始", @"原作のメイン処理へ移行",
        @"協調スレッドを初期化", @"原作の映像モードを設定", @"入力を初期化", @"原作の実行環境を準備",
        @"リソースを初期化", @"文字表示を初期化", @"ムービーを初期化", @"メニューを初期化", @"デッキを初期化"};
    static_assert(sizeof(steps) / sizeof(steps[0]) == ORRE_XD_STARTUP_LAST - ORRE_XD_STARTUP_FIRST + 1);
    NSString *message = phase >= ORRE_XD_STARTUP_FIRST
        ? [NSString stringWithFormat:@"起動 %u　%@", (unsigned)phase, steps[phase - ORRE_XD_STARTUP_FIRST]]
        : phases[phase];
    saveBootMessage(message);
    dispatch_async(dispatch_get_main_queue(), ^{ self->_status.text = message; });
}

- (void)presentFrame:(const OrreVideoFrame *)frame {
    if (frame->black || !frame->yuyv || frame->retrace % 2 || _framePending.exchange(true)) return;
    @autoreleasepool {
        int width = 0, height = 0;
        if (!GXPC_PresentXFB(frame->yuyv, static_cast<int>(frame->width), static_cast<int>(frame->height)) ||
            !GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) ||
            width <= 0 || height <= 0 || width > 1024 || height > 1024) {
            _framePending.store(false);
            return;
        }
        size_t stride = (size_t)width * 4;
        NSMutableData *pixels = [NSMutableData dataWithLength:stride * (size_t)height];
        if (!pixels || !GXPC_ReadXFB(frame->yuyv, (uint8_t *)pixels.mutableBytes, &width, &height)) {
            _framePending.store(false);
            return;
        }
        const uint8_t *bytes = static_cast<const uint8_t *>(pixels.bytes);
        bool visible = false;
        for (size_t i = 0; i < pixels.length; i += 4) {
            if (bytes[i] || bytes[i + 1] || bytes[i + 2]) { visible = true; break; }
        }
        CGColorSpaceRef color = CGColorSpaceCreateDeviceRGB();
        CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);
        CGImageRef image = color && provider ? CGImageCreate(width, height, 8, 32, stride, color,
            static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast), provider, NULL, true, kCGRenderingIntentDefault) : nullptr;
        if (provider) CGDataProviderRelease(provider);
        if (color) CGColorSpaceRelease(color);
        if (!image) {
            _framePending.store(false);
            return;
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_screen.image = [UIImage imageWithCGImage:image];
            if (!self->_firstFrame && visible) {
                self->_firstFrame = YES;
                self->_status.text = @"原作の初回画面を受信しました。";
                saveBootMessage(self->_status.text);
            }
            CGImageRelease(image);
            self->_framePending.store(false);
        });
    }
}
@end

UIViewController *orre_create_xd_retail_view(OrreDiscStore *store) {
    return [[OrreRetailController alloc] initWithStore:store];
}
