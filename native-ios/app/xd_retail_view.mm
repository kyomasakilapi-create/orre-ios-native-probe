#include "xd_render_diagnostics.h"
#import "xd_retail_view.h"
#import "xd_disc_open.h"
#import "xd_boot_log.h"
#import <AVFoundation/AVFoundation.h>
#include "xd_bootstrap.h"
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <atomic>
#include <initializer_list>

static NSURL *bootCache(void) {
    NSURL *cache = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
    return cache;
}

static OrreBootLog *bootLog(void) {
    static OrreBootLog *log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSURL *cache = bootCache();
        [NSFileManager.defaultManager createDirectoryAtURL:cache withIntermediateDirectories:YES attributes:nil error:NULL];
        log = [[OrreBootLog alloc] initWithURL:[cache URLByAppendingPathComponent:@"orre-startup-log.txt"]];
    });
    return log;
}

NSString *orre_xd_last_boot_message(void) {
    NSString *message = bootLog().lastPhase;
    if (!message) message = [NSString stringWithContentsOfURL:[bootCache() URLByAppendingPathComponent:@"orre-last-start.txt"]
                                                    encoding:NSUTF8StringEncoding error:NULL];
    return message ?: [NSUserDefaults.standardUserDefaults stringForKey:@"orre.original.last-start-phase"];
}

@interface OrreBootLogController : UIViewController
@end

@implementation OrreBootLogController {
    UITextView *_logText;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"起動ログ";
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"共有"
        style:UIBarButtonItemStylePlain target:self action:@selector(shareLog)];
    _logText = [UITextView new];
    _logText.editable = NO;
    _logText.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
    _logText.adjustsFontForContentSizeCategory = YES;
    _logText.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_logText];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [_logText.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
        [_logText.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12],
        [_logText.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [_logText.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor]
    ]];
}

- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    NSString *text = bootLog().text;
    _logText.text = text ?: @"原作を起動すると、ここにログが表示されます。";
    self.navigationItem.rightBarButtonItem.enabled = text.length != 0;
}

- (void)shareLog {
    NSFileManager *files = NSFileManager.defaultManager;
    NSURL *directory = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
        URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    NSURL *snapshot = [directory URLByAppendingPathComponent:@"Orre-startup-log.txt"];
    if (![files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:NULL] ||
        ![bootLog() writeSnapshotToURL:snapshot error:NULL]) {
        [files removeItemAtURL:directory error:NULL];
        UIAlertController *notice = [UIAlertController alertControllerWithTitle:@"書き出せませんでした"
            message:@"起動ログを再度開いてから共有してください。" preferredStyle:UIAlertControllerStyleAlert];
        [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
        [self presentViewController:notice animated:YES completion:nil];
        return;
    }
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:@[snapshot] applicationActivities:nil];
    sheet.popoverPresentationController.barButtonItem = self.navigationItem.rightBarButtonItem;
    sheet.completionWithItemsHandler = ^(UIActivityType activity, BOOL completed, NSArray *items, NSError *error) {
        (void)activity; (void)completed; (void)items; (void)error;
        [files removeItemAtURL:directory error:NULL];
    };
    [self presentViewController:sheet animated:YES completion:nil];
}
@end

UIViewController *orre_create_xd_boot_log_view(void) { return [OrreBootLogController new]; }

@interface OrreRetailController : UIViewController
- (instancetype)initWithStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics;
- (void)reportPhase:(OrreXdBootPhase)phase;
- (BOOL)takeWarningTap;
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

static void reportDiagnostic(void *, const char *message) {
    [bootLog() recordPhase:[NSString stringWithUTF8String:message]];
}

static int takeWarningTap(void *context) {
    return [(__bridge OrreRetailController *)context takeWarningTap];
}

static void presentFrame(void *context, const OrreVideoFrame *frame) {
    [(__bridge OrreRetailController *)context presentFrame:frame];
}

@implementation OrreRetailController {
    OrreDiscStore *_store;
    UILabel *_status;
    UIImageView *_screen;
    std::atomic_bool _framePending;
    std::atomic_uint _videoCallbacks;
    std::atomic_uint _rgbaReads;
    std::atomic_uint _lastRenderDraws;
    BOOL _diagnostics;
    std::atomic_bool _warningTap;
    std::atomic_bool _warningFinished;
    BOOL _started;
    BOOL _finished;
    BOOL _firstFrame;
    BOOL _submittedFrame;
    BOOL _initialBlack;
    BOOL _selectedXfb;
    BOOL _readXfb;
    BOOL _xfbReadFailure;
    BOOL _recordedSwitch;
    const void *_lastReadXfb;
    NSTimeInterval _nextVideoSummary;
}

- (instancetype)initWithStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics {
    if ((self = [super initWithNibName:nil bundle:nil])) {
        _store = store;
        _diagnostics = diagnostics;
        _warningTap.store(false);
        _warningFinished.store(false);
    }
    return self;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"原作の起動";
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"起動ログ"
        style:UIBarButtonItemStylePlain target:self action:@selector(openBootLog)];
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
    if (_diagnostics) {
        self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"警告を進める"
            style:UIBarButtonItemStylePlain target:self action:@selector(queueWarningAdvance)];
        _screen.userInteractionEnabled = YES;
        [_screen addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(queueWarningTap:)]];
    }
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

- (void)queueWarningTap:(UITapGestureRecognizer *)gesture {
    if (gesture.state == UIGestureRecognizerStateRecognized) [self queueWarningAdvance];
}

- (void)queueWarningAdvance {
    if (_warningFinished.load() || _warningTap.exchange(true)) return;
    self.navigationItem.leftBarButtonItem.enabled = NO;
    [bootLog() recordPhase:@"警告を進める操作を受け付けました。原作の入力処理を待ちます。"];
}

- (BOOL)takeWarningTap {
    if (_warningFinished.load() || !_warningTap.exchange(false)) return NO;
    _warningFinished.store(true);
    return YES;
}

- (void)openBootLog {
    [self.navigationController pushViewController:orre_create_xd_boot_log_view() animated:YES];
}

- (void)recordProgressAfter:(NSUInteger)seconds {
    __weak OrreRetailController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, seconds * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        OrreRetailController *controller = weakSelf;
        if (!controller || controller->_finished) return;
        [bootLog() recordProgressAt:seconds video:[NSString stringWithFormat:@"%@（映像出力 %u回、画素取得 %u回、直近の描画 %u回）",
            controller->_firstFrame ? @"黒以外の画面を表示済み" : @"初回画面待ち",
            controller->_videoCallbacks.load(), controller->_rgbaReads.load(), controller->_lastRenderDraws.load()]];
    });
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_started) return;
    _started = YES;
    _framePending.store(false);
    _videoCallbacks.store(0);
    _rgbaReads.store(0);
    _lastRenderDraws.store(0);
    _nextVideoSummary = NSProcessInfo.processInfo.systemUptime + 1.0;
    NSBundle *bundle = NSBundle.mainBundle;
    [bootLog() beginWithVersion:[bundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"]
                         build:[bundle objectForInfoDictionaryKey:@"CFBundleVersion"]];
    [bootLog() recordStartupStage:_status.text];
    if (_diagnostics) [bootLog() recordPhase:@"診断モードON。「警告を進める」か画面をタップするとAボタンを送ります。"];
    NSError *audioError = nil;
    AVAudioSession *audioSession = AVAudioSession.sharedInstance;
    if ([audioSession setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault
                           options:AVAudioSessionCategoryOptionMixWithOthers error:&audioError] &&
        [audioSession setActive:YES error:&audioError]) {
        [bootLog() recordPhase:[NSString stringWithFormat:@"iOS音声セッションを有効化（出力先%lu件）。",
              (unsigned long)audioSession.currentRoute.outputs.count]];
    } else {
        [bootLog() recordPhase:[NSString stringWithFormat:@"iOS音声セッションの開始エラー %ld。", (long)audioError.code]];
    }
    self.navigationItem.hidesBackButton = YES;
    self.navigationController.interactivePopGestureRecognizer.enabled = NO;
    for (NSUInteger seconds : {15u, 30u, 60u, 70u, 90u}) [self recordProgressAfter:seconds];

    NSThread *game = [[NSThread alloc] initWithBlock:^{
        @autoreleasepool {
            NSError *error = nil;
            __attribute__((objc_precise_lifetime)) OrreRetailDisc *disc = [[OrreRetailDisc alloc] initWithStore:self->_store error:&error];
            NSString *message = error.localizedDescription;
            if (disc) {
                const OrreXdBootHost host{(__bridge void *)self, startRenderer, stopRenderer, presentFrame, reportPhase,
                    reportDiagnostic, _diagnostics, takeWarningTap};
                char detail[512] = {};
                int completed = orre_xd_boot_retail(disc.reader, &host, detail, sizeof detail);
                if (completed) message = @"原作が終了しました。";
                else {
                    [bootLog() recordPhase:@"原作の起動処理が失敗しました。"];
                    if (detail[0]) message = [NSString stringWithUTF8String:detail];
                }
            } else {
                [bootLog() recordPhase:@"取り込み済みディスクの確認に失敗しました。"];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                self->_finished = YES;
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
        @"リソースを初期化", @"文字表示を初期化", @"ムービーを初期化", @"メニューを初期化", @"デッキを初期化",
        @"例外ベクターを準備", @"例外ベクターのコピーを開始", @"例外ベクターの書き込みを反映",
        @"例外設定後の割り込みを復帰", @"描画用の計算を初期化", @"レンダラーを初期化",
        @"XFB用FIFOの読み書き位置を設定", @"頂点形式を初期化", @"描画レイヤーを初期化",
        @"描画同期を初期化", @"描画計測を初期化", @"背面バッファーを初期化", @"描画のリセットを初期化",
        @"描画オブジェクトを初期化", @"計測処理を初期化", @"描画完了の通知先を登録",
        @"一時停止処理を初期化", @"テクスチャーを初期化", @"モデルを初期化", @"パーツを初期化",
        @"材質クラスを初期化", @"カメラを初期化", @"照明を初期化", @"形状を初期化", @"パーティクルを初期化",
        @"最初の描画リストを組み立て", @"最初のGPU処理を開始", @"最初の画面バッファーの描画完了を通知",
        @"起動用の協調スレッドを実行", @"ロゴ表示の処理を開始", @"起動用レイヤーを読み込み", @"戦闘システムを初期化",
        @"最初の描画の後処理へ移行", @"再走査で表示先のバッファーを切り替え",
        @"ロゴの前に映像の再走査を待機", @"ロゴの前の再走査待ちを通過", @"最初のフェードを待機",
        @"ロゴ前の時間待ちを開始", @"ロゴ前の映像モードを確定", @"警告画面を開く",
        @"ディスクのリソース管理を初期化", @"リソース管理の初期化を待機",
        @"ロゴ用リソースの読み込みを待機", @"ロゴの画面を開く", @"原作の音声再生を準備",
        @"ゲームの音声制御を初期化", @"音声サンプルのディスク読み込みを開始",
        @"音声サンプルの読み込みを待機", @"音声サンプルの読み込み待ちを通過",
        @"ロゴのフェードインを開始", @"ロゴのフェードアウトを開始",
        @"ロゴのフェード完了を待機", @"ロゴのフェード完了待ちを通過",
        @"原作がBGMの再生を要求", @"原作が効果音の再生を要求", @"原作がストリーム音声の再生を要求",
        @"警告画面が閉じるのを待機",
        @"音声デバイスの初期化に到達", @"音声DMAを開始",
        @"無音以外のPCMを音声出力へ送信", @"iOSの音声キューへ最初のPCMを登録",
        @"iOSの音声キューが再生を開始", @"iOSの音声キューでエラーを検出",
        @"iOSの音声キューが無音以外のバッファーを返却",
        @"ストリーム音声がすでに使用中かを確認", @"ストリーム音声の使用状態の確認から戻った",
        @"ストリーム音声の非同期読み込みを開始", @"ストリーム音声の非同期読み込みの呼出しから戻った",
        @"ストリーム音声のサンプル転送を要求", @"ストリーム音声のサンプル転送の呼出しから戻った"};
    static_assert(sizeof(steps) / sizeof(steps[0]) == ORRE_XD_STARTUP_LAST - ORRE_XD_STARTUP_FIRST + 1);
    NSString *message = phase >= ORRE_XD_STARTUP_FIRST
        ? [NSString stringWithFormat:@"起動 %u　%@", (unsigned)phase, steps[phase - ORRE_XD_STARTUP_FIRST]]
        : phases[phase];
    const auto step = (unsigned)phase;
    if (step == 165) {
        _warningFinished.store(true);
        dispatch_async(dispatch_get_main_queue(), ^{ self.navigationItem.leftBarButtonItem = nil; });
    }
    const bool audio = (step >= 168 && step <= ORRE_XD_AUDIO_SAMPLE_READY) ||
        (step >= ORRE_XD_AUDIO_BGM && step <= ORRE_XD_AUDIO_STREAM) ||
        step >= ORRE_XD_AUDIO_AI_INIT;
    if (audio) {
        [bootLog() recordAudioStage:message];
        return;
    }
    [bootLog() recordStartupStage:message];
    dispatch_async(dispatch_get_main_queue(), ^{ self->_status.text = message; });
}

- (void)recordVideoSummary:(const OrreVideoFrame *)frame {
    if (!_diagnostics) return;
    const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    if (now < _nextVideoSummary) return;
    _nextVideoSummary = now + 1.0;
    OrreXdRenderSummary s{};
    if (!orre_sms_gx_diagnostics_take(frame->yuyv, &s)) return;
    [bootLog() recordVideoSummary:[NSString stringWithFormat:
        @"映像診断｜フレーム %u 描画 合計%u 最小%u 最大%u｜TEV書込 %u 現段数 %u 設定hash=%08x テクスチャ読込指示 %u "
         "未変換 %u 最終物理=%08x アップロード %u｜EFB 色画素 %u/%u｜"
         "XFBコピー %ux%u RGBA8 色画素 %u/%u 採取先=%08x 最終コピー先=%08x 宛先不明 %u｜"
         "VI表示先=%08x %ux%u ストライド%u 黒指定=%d XFB登録=%d 色画素 %u/%u",
        s.frames, s.draws, s.min_draws, s.max_draws, s.tev_writes, s.tev_stages, s.tev_state_hash, s.texture_loads,
        s.texture_unmapped, s.last_texture_physical, s.texture_uploads, s.efb.nonblack, s.efb.total,
        s.width, s.height, s.copied_xfb.nonblack, s.copied_xfb.total, s.sampled_xfb, s.last_xfb,
        s.copies_without_destination, frame->xfb_guest, frame->width, frame->height, frame->stride,
        frame->black, s.displayed_xfb_exists, s.displayed_xfb.nonblack, s.displayed_xfb.total]];
}

- (void)presentFrame:(const OrreVideoFrame *)frame {
    _videoCallbacks.fetch_add(1, std::memory_order_relaxed);
    @autoreleasepool {
        [self recordVideoSummary:frame];
        if (frame->black || !frame->yuyv) {
            if (!_initialBlack && !_selectedXfb) {
                _initialBlack = YES;
                [bootLog() recordPhase:@"最初の映像出力は黒画面の状態です。"];
            }
            return;
        }
        if ((_submittedFrame && frame->retrace % 2) || _framePending.exchange(true)) return;
        if (!_selectedXfb) {
            _selectedXfb = YES;
            [bootLog() recordPhase:@"映像出力が画面バッファーを選択しました。"];
        }
        int width = 0, height = 0;
        if (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) ||
            width <= 0 || height <= 0 || width > 1024 || height > 1024) {
            if (!_xfbReadFailure) {
                _xfbReadFailure = YES;
                [bootLog() recordPhase:@"画面バッファーに対応するMetalの画像を取得できませんでした。"];
            }
            _framePending.store(false);
            return;
        }
        size_t stride = (size_t)width * 4;
        NSMutableData *pixels = [NSMutableData dataWithLength:stride * (size_t)height];
        if (!pixels || !GXPC_ReadXFB(frame->yuyv, (uint8_t *)pixels.mutableBytes, &width, &height)) {
            if (!_xfbReadFailure) {
                _xfbReadFailure = YES;
                [bootLog() recordPhase:@"Metalの画像から画素を読み出せませんでした。"];
            }
            _framePending.store(false);
            return;
        }
        _rgbaReads.fetch_add(1, std::memory_order_relaxed);
        GXPCStats stats{};
        GXPC_GetLastFrameStats(&stats);
        _lastRenderDraws.store(stats.draws, std::memory_order_relaxed);
        const uint8_t *bytes = static_cast<const uint8_t *>(pixels.bytes);
        bool visible = _submittedFrame;
        for (size_t i = 0; !visible && i < pixels.length; i += 4) {
            if (bytes[i] || bytes[i + 1] || bytes[i + 2]) { visible = true; break; }
        }
        if (!_readXfb) {
            _readXfb = YES;
            [bootLog() recordPhase:visible ? @"最初の画面から画素を読み出しました。" :
                @"画素を読み出しました。最初の画面は黒です。"];
        }
        if (!_recordedSwitch && _lastReadXfb && _lastReadXfb != frame->yuyv) {
            _recordedSwitch = YES;
            [bootLog() recordPhase:visible ? @"切り替え後の画面から画素を取得しました。" :
                @"切り替え後の画面から画素を取得しました。画面は黒です。"];
        }
        _lastReadXfb = frame->yuyv;
        if (!visible) {
            _framePending.store(false);
            return;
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
        _submittedFrame = YES;
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_screen.image = [UIImage imageWithCGImage:image];
            if (!self->_firstFrame) {
                self->_firstFrame = YES;
                self->_status.text = @"原作の初回画面を受信しました。";
                [bootLog() recordPhase:self->_status.text];
            }
            CGImageRelease(image);
            self->_framePending.store(false);
        });
    }
}
@end

UIViewController *orre_create_xd_retail_view(OrreDiscStore *store, BOOL diagnostics) {
    return [[OrreRetailController alloc] initWithStore:store diagnostics:diagnostics];
}
