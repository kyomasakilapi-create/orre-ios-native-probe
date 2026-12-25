#include "xd_render_diagnostics.h"
#import "xd_retail_view.h"
#import "xd_disc_open.h"
#import "xd_boot_log.h"
#import "expanded/xd_text_pack.h"
#import "expanded/xd_text_pack_store.h"
#import <AVFoundation/AVFoundation.h>
#import <Network/Network.h>
#import <QuartzCore/QuartzCore.h>
#include <mach/mach.h>
#include "xd_bootstrap.h"
#include "colosseum_boot_abi.h"
#include "colosseum_retail.h"
#import "xd_touch_view.h"
#import "xd_japanese_session.h"
#import "xd_field_slots.h"
#include "xd_ai_apple.h"
#include "mtl/glmtl.h"
#include "sms_gx/gx_pc.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>

extern "C" uint64_t orre_xd_resume_clock_ticks(void);
extern "C" uint64_t orre_xd_resume_clock_events(void);
extern "C" int orre_xd_resume_fast_active(void);
static auto colosseumRetailEntry() -> decltype(&orre_gc6e01_retail_enter) {
#if defined(ORRE_GC6E01_RETAIL)
    return orre_gc6e01_retail_enter;
#else
    return nullptr;
#endif
}

NSString *const OrreAudioInSilentModeSetting = @"OrreAudioInSilentMode";
NSString *const OrreAudioPrioritizeOthersSetting = @"OrreAudioPrioritizeOthers";
NSString *const OrreRenderScaleSetting = @"OrreRenderScalePrototype";
NSString *const OrreRenderAnisotropySetting = @"OrreRenderAnisotropyPrototype";
NSString *const OrreRenderMsaaSetting = @"OrreRenderMsaaPrototype";
NSString *const OrreRenderOptimizeSetting = @"OrreRenderOptimize";
NSString *const OrreRenderAutoSetting = @"OrreRenderAutoScale";

BOOL orre_configure_audio_category(BOOL playInSilentMode, BOOL prioritizeOthers, NSError **error) {
    NSString *category = playInSilentMode ? AVAudioSessionCategoryPlayback :
        prioritizeOthers ? AVAudioSessionCategoryAmbient : AVAudioSessionCategorySoloAmbient;
    AVAudioSessionCategoryOptions options = playInSilentMode ? AVAudioSessionCategoryOptionMixWithOthers : 0;
    return [AVAudioSession.sharedInstance setCategory:category mode:AVAudioSessionModeDefault options:options error:error];
}

static NSURL *bootCache(void) {
    NSURL *cache = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
    return cache;
}

static OrreBootLog *bootLog(void) {
    static OrreBootLog *log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSFileManager *files = NSFileManager.defaultManager;
        NSURL *support = [files URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
        NSURL *directory = [support URLByAppendingPathComponent:@"BootReport" isDirectory:YES];
        if (!OrrePrepareReportDirectory(directory)) {
            directory = bootCache();
            [files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:NULL];
        }
        log = [[OrreBootLog alloc] initWithURL:[directory URLByAppendingPathComponent:@"orre-boot-report.plist"]];
    });
    return log;
}

BOOL orre_xd_has_unfinished_boot(void) {
    NSString *build = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"];
    return [bootLog() hasUnfinishedRunForBuild:build];
}

static NSString *legacyPhase(void) {
    NSURL *legacy = [bootCache() URLByAppendingPathComponent:@"orre-startup-log.txt"];
    NSString *text = [NSString stringWithContentsOfURL:legacy encoding:NSUTF8StringEncoding error:NULL];
    for (NSString *line in [[text componentsSeparatedByString:@"\n"] reverseObjectEnumerator]) {
        NSRange tab = [line rangeOfString:@"\t"];
        if (tab.location != NSNotFound && ![line hasPrefix:@"経過秒"])
            return [line substringFromIndex:NSMaxRange(tab)];
    }
    return nil;
}

NSString *orre_xd_last_boot_message(void) {
    NSString *message = bootLog().lastPhase ?: legacyPhase();
    if (!message) message = [NSString stringWithContentsOfURL:[bootCache() URLByAppendingPathComponent:@"orre-last-start.txt"]
                                                    encoding:NSUTF8StringEncoding error:NULL];
    return message ?: [NSUserDefaults.standardUserDefaults stringForKey:@"orre.original.last-start-phase"];
}

static NSString *mixJumpRow(const OrreMixJumpNote &note, uint64_t bootNs) {
    NSArray<NSString *> *stages = @[@"ボイス・ドライ", @"補助バス戻し", @"最終ミックス", @"リミッター後"];
    NSArray<NSString *> *kinds = @[@"不明", @"音楽", @"効果音", @"鳴き声", @"ストリーム"];
    NSMutableString *row = [NSMutableString stringWithFormat:
        @"%.3f秒 MusyX跳び｜最初 %@ ／ %@ ch ／ ブロック内 %u ／ 候補ボイス %@ ／ 直近の技ID %@",
        note.time_ns >= bootNs ? double(note.time_ns - bootNs) / 1e9 : 0.0,
        stages[note.stage], note.channel ? @"右" : @"左", note.frame_offset,
        note.source_slot < ORRE_MIX_PROBE_VOICES ? [NSString stringWithFormat:@"%u", note.source_slot] : @"—",
        note.move ? [NSString stringWithFormat:@"%u", note.move] : @"—"];
    for (unsigned stage = 0; stage < ORRE_MIX_PROBE_STAGES; ++stage) {
        [row appendFormat:@"\n  %@（−8…+8）", stages[stage]];
        for (unsigned i = 0; i < ORRE_MIX_PROBE_POINTS; ++i)
            if (note.valid & (1u << i)) [row appendFormat:@" %lld", static_cast<long long>(note.points[stage][i])];
            else [row appendString:@" —"];
    }
    for (unsigned i = 0; i < note.count; ++i) {
        const OrreMixVoiceNote &v = note.voices[i];
        NSString *format = v.format == 0 ? @"ADPCM" : v.format == 10 ? @"PCM16" : v.format == 25 ? @"PCM8" : @"その他";
        const uint64_t bytes = v.format == 0 ? v.aram / 2 : v.format == 10 ? uint64_t(v.aram) * 2 : v.aram;
        [row appendFormat:@"\n  V%u/%08X 標本%u %@ 音ID%@ 効果ID%@ ARAM%llX %@ 音程%u 開始+%u 終端残%@ %@%@%@%@%@%@",
            v.slot, v.voice, v.sample, kinds[MIN(v.kind, 4u)],
            v.sound == UINT32_MAX ? @"—" : [NSString stringWithFormat:@"%u", v.sound],
            v.effect == UINT32_MAX ? @"—" : [NSString stringWithFormat:@"%u", v.effect],
            static_cast<unsigned long long>(bytes), format, v.pitch, v.since_start,
            v.to_end == UINT32_MAX ? @"—" : [NSString stringWithFormat:@"%u", v.to_end],
            v.flags & ORRE_MIX_LOOPING ? @"ループあり " : @"",
            v.flags & ORRE_MIX_LOOP ? @"折返し " : @"",
            v.flags & ORRE_MIX_END ? @"停止 " : @"",
            v.flags & ORRE_MIX_STEAL ? @"割当変更 " : @"",
            v.flags & ORRE_MIX_FIRST ? @"開始 " : @"",
            v.flags & ORRE_MIX_PAST_END ? @"終端超過" : @""];
    }
    return row;
}

static void shareReport(UIViewController *controller, UIBarButtonItem *button, void (^sharingChanged)(BOOL)) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSURL *directory = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
        URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    NSURL *snapshot = [directory URLByAppendingPathComponent:@"Orre-boot-report.txt"];
    NSString *report = bootLog().text;
    if (!report.length || ![files createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:NULL] ||
        ![report writeToURL:snapshot atomically:YES encoding:NSUTF8StringEncoding error:NULL]) {
        [files removeItemAtURL:directory error:NULL];
        UIAlertController *notice = [UIAlertController alertControllerWithTitle:@"書き出せませんでした"
            message:@"端末の空き容量を確認してから共有してください。" preferredStyle:UIAlertControllerStyleAlert];
        [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
        [controller presentViewController:notice animated:YES completion:nil];
        return;
    }
    NSURL *history = [directory URLByAppendingPathComponent:@"Orre-GXXJ01-history.txt"];
    NSArray *items = [bootLog() writeOfficialHistoryToURL:history] ? @[snapshot, history] : @[snapshot];
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:items applicationActivities:nil];
    sheet.popoverPresentationController.barButtonItem = button;
    sheet.completionWithItemsHandler = ^(UIActivityType activity, BOOL completed, NSArray *items, NSError *error) {
        (void)activity; (void)completed; (void)items; (void)error;
        [files removeItemAtURL:directory error:NULL];
        if (sharingChanged) sharingChanged(NO);
    };
    if (sharingChanged) sharingChanged(YES);
    [controller presentViewController:sheet animated:YES completion:nil];
}

@interface OrreBootLogController : UIViewController
- (void)reloadReport;
@end

@implementation OrreBootLogController {
    UITextView *_logText;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"原作起動報告";
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"報告を共有"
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
    [self reloadReport];
}

- (void)reloadReport {
    NSString *text = bootLog().text;
    _logText.text = text ?: @"原作を起動すると、ここにログが表示されます。";
    self.navigationItem.rightBarButtonItem.enabled = text.length != 0;
}

- (void)shareLog { shareReport(self, self.navigationItem.rightBarButtonItem, nil); }
@end

UIViewController *orre_create_xd_boot_log_view(void) { return [OrreBootLogController new]; }

static void recordBootMemory(NSString *moment, OrreBootMemorySampleKind kind) {
    task_vm_info_data_t memory{};
    mach_msg_type_number_t count = TASK_VM_INFO_REV4_COUNT;
    const kern_return_t result = task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&memory), &count);
    NSString *usage = @"物理フットプリントを取得できません";
    if (result == KERN_SUCCESS && count >= TASK_VM_INFO_REV1_COUNT) {
        const auto mib = [](uint64_t bytes) { return static_cast<double>(bytes) / (1024 * 1024); };
        NSString *peak = count >= TASK_VM_INFO_REV3_COUNT && memory.ledger_phys_footprint_peak > 0
            ? [NSString stringWithFormat:@"%.1f MiB", mib(memory.ledger_phys_footprint_peak)] : @"未取得";
        NSString *remaining = count >= TASK_VM_INFO_REV4_COUNT && memory.limit_bytes_remaining > 0
            ? [NSString stringWithFormat:@"%.1f MiB", mib(memory.limit_bytes_remaining)] : @"0 または未取得";
        usage = [NSString stringWithFormat:@"物理フットプリント %.1f MiB プロセス最大 %@ アプリ割当余裕 %@",
            mib(memory.phys_footprint), peak, remaining];
    }
    [bootLog() recordMemorySummary:[NSString stringWithFormat:@"メモリー計測｜%@｜%@", moment, usage] kind:kind];
}

static NSString *prepareColosseumBoot(OrreDiscStore *store, const OrreGc6e01RetailHost *host, BOOL *completed) {
    OrreBootLog *log = bootLog();
    orre_gc6e01_boot_trace("実行用ディスクの照合を開始");
    NSError *error = nil;
    __attribute__((objc_precise_lifetime)) OrreRetailDisc *disc =
        [[OrreRetailDisc alloc] initWithStore:store gameID:@"GC6E01" error:&error];
    if (!disc) return [NSString stringWithFormat:@"GC6E01 ディスク照合で停止。%@",
                       error.localizedDescription ?: @"北米版GC6E01 rev0を確認できません。"];

    [log recordStartupStage:@"GC6E01 固定版ディスク照合済み。MEM1を準備中。"];
    orre_gc6e01_boot_trace("MEM1の仮想メモリー確保を開始");
    OrreGuestWindow memory{};
    if (!orre_guest_window_open(&memory))
        return @"GC6E01 メモリー確保で停止。原作用のMEM1を確保できませんでした。";
    orre_gc6e01_boot_trace("MEM1確保済み。DOL配置を開始");
    OrreDiscBoot boot{};
    OrreDiscDolMap map{};
    const bool loaded = orre_disc_reader_load_mem1_with_map(disc.reader, memory.mem1,
                                                            ORRE_MEM1_SIZE, &boot, &map);
    orre_gc6e01_boot_trace(loaded ? "DOL配置完了" : "DOL配置に失敗");
    recordBootMemory(@"GC6E01 MEM1配置後", OrreBootMemoryLaunch);

    if (!loaded) {
        orre_guest_window_close(&memory);
        const char *reason = orre_disc_reader_error(disc.reader);
        return [NSString stringWithFormat:@"GC6E01 DOL配置で停止。%@",
                (reason ? [NSString stringWithUTF8String:reason] : nil) ?: @"セクションを配置できませんでした。"];
    }
    [log recordStartupStage:[NSString stringWithFormat:@"GC6E01 DOL起動入口 %08X ／ MEM1配置 %zu領域",
                             boot.entry, map.count]];
    orre_gc6e01_boot_trace("起動アリーナの設定を開始");
    OrreRuntime runtime{};
    if (!orre_gc6e01_prepare_runtime(&runtime, &memory, &boot, orre_host_monotonic_ns, nullptr)) {
        orre_guest_window_close(&memory);
        return @"GC6E01 起動アリーナの検査で停止。MEM1とREL専用領域を確保できませんでした。";
    }
    [log recordStartupStage:[NSString stringWithFormat:@"GC6E01 起動アリーナ %08X〜%08X ／ REL専用領域を確認",
        orre_read_be32(memory.mem1 + 0x30), orre_read_be32(memory.mem1 + 0x34)]];
    orre_gc6e01_boot_trace("起動アリーナ設定済み。素材登録を照合");
    NSError *sourceError = nil;
    NSDictionary *source = [store inspectLanguageSource:&sourceError];
    [log recordPhase:OrreJapaneseSourceStatus(source, sourceError)];
    NSString *result = @"GC6E01 関数表登録前で停止。このアプリのリンクにはGC6E01のARM64起動入口がありません。";
    const auto enter = colosseumRetailEntry();
    if (host && enter) {
        char detail[512] = {};
        int32_t exitCode = 0;
        orre_gc6e01_boot_trace("製品のARM64起動セッションを呼出し");
        *completed = enter(&runtime, disc.reader, &map, host, &exitCode, detail, sizeof detail);
        result = *completed ? [NSString stringWithFormat:@"GC6E01 原作入口から復帰しました（%d）。", exitCode]
                            : (detail[0] ? [NSString stringWithUTF8String:detail] : @"GC6E01 起動処理が停止しました。");
    }
    if (!orre_runtime_unbind(&runtime)) abort();
    orre_guest_window_close(&memory);
    return result;
}

@interface OrreColosseumBootController : OrreBootLogController
- (instancetype)initWithStore:(OrreDiscStore *)store;
@end

@implementation OrreColosseumBootController {
    OrreDiscStore *_store;
    BOOL _started;
}

- (instancetype)initWithStore:(OrreDiscStore *)store {
    if ((self = [super init])) _store = store;
    return self;
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_started) return;
    _started = YES;
    self.title = @"コロシアムの起動";
    NSBundle *bundle = NSBundle.mainBundle;
    OrreBootLog *log = bootLog();
    if (![log beginWithVersion:[bundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"]
                         build:[bundle objectForInfoDictionaryKey:@"CFBundleVersion"]
                          pins:[bundle objectForInfoDictionaryKey:@"OrreRuntimePins"] ?: @"未記録"
                   macCoverage:[bundle objectForInfoDictionaryKey:@"OrreMacCoverage"] ?: @"未記録"]) {
        UIAlertController *notice = [UIAlertController alertControllerWithTitle:@"起動報告を保存できません"
            message:@"端末の空き容量を確認してください。" preferredStyle:UIAlertControllerStyleAlert];
        [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
        [self presentViewController:notice animated:YES completion:nil];
        return;
    }
    [log recordStartupStage:@"GC6E01 コロシアムの起動入口。ディスクを照合中。"];
    [self reloadReport];
    self.navigationItem.rightBarButtonItem.enabled = NO;
    self.navigationItem.hidesBackButton = YES;
    UIGestureRecognizer *backGesture = self.navigationController.interactivePopGestureRecognizer;
    const BOOL restoreGesture = backGesture.enabled;
    backGesture.enabled = NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *reason;
        @autoreleasepool {
            recordBootMemory(@"GC6E01 起動入口", OrreBootMemoryLaunch);
            reason = prepareColosseumBoot(self->_store, nullptr, nullptr);
            [log recordStartupStage:reason];
            [log recordVideoSummary:@"GC6E01 G1〜G4 未到達 ／ fps・GPU待ち・合成不足 未計測"];
            [log finishWithState:@"GC6E01 起動診断終了"];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.navigationItem.hidesBackButton = NO;
            backGesture.enabled = restoreGesture;
            [self reloadReport];
        });
    });
}
@end

struct OrreRetailPad {
    OrreTouchPad *touch;
    OrrePadBackend physical;
    unsigned controllerPort = ORRE_PAD_PORTS;
    unsigned motorPort = ORRE_PAD_PORTS;
};

static void readRetailPad(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    auto &pad = *static_cast<OrreRetailPad *>(context);
    OrrePadSample controllers[ORRE_PAD_PORTS]{};
    pad.physical.read(pad.physical.context, controllers, polling);
    unsigned port = pad.controllerPort;
    if (port == ORRE_PAD_PORTS || !controllers[port].connected) {
        port = 0;
        while (port < ORRE_PAD_PORTS && !controllers[port].connected) ++port;
        pad.controllerPort = port;
    }
    samples[0] = orre_touch_pad_sample(pad.touch, port == ORRE_PAD_PORTS ? nullptr : &controllers[port], polling);
    const unsigned next = samples[0].rumble ? port : ORRE_PAD_PORTS;
    if (pad.motorPort != next && pad.motorPort < ORRE_PAD_PORTS)
        pad.physical.motor(pad.physical.context, pad.motorPort, 0);
    pad.motorPort = next;
}

static void latchRetailPad(void *context) {
    auto &pad = *static_cast<OrreRetailPad *>(context);
    orre_touch_pad_latched(pad.touch);
}

static void motorRetailPad(void *context, unsigned port, int enabled) {
    auto &pad = *static_cast<OrreRetailPad *>(context);
    if (port == 0 && pad.motorPort < ORRE_PAD_PORTS)
        pad.physical.motor(pad.physical.context, pad.motorPort, enabled);
}

@interface OrreRetailController : UIViewController
- (instancetype)initWithStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics loadSlot:(NSUInteger)slot;
- (instancetype)initWithColosseumStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics;
- (void)finishRetailWithMessage:(NSString *)message completed:(BOOL)completed;
- (unsigned)frameLifecycle;
- (void)reportPhase:(OrreXdBootPhase)phase;
- (void)recordMetalWait:(const char *)function;
- (BOOL)takeWarningTap;
- (void)presentFrame:(const OrreVideoFrame *)frame;
- (void)showPendingFrame;
- (void)startPresentation;
- (void)startRetailAudioSession;
- (void)stopRetailAudioSession;
- (void)resumeRetailAudioSessionIfNeeded;
- (void)publishRetailAudioSession:(NSString *)reason error:(NSError *)error;
- (void)recordAudioRoute:(NSString *)reason error:(NSError *)error refreshRoute:(BOOL)refreshRoute;
- (uint32_t)fieldBoundary;
- (void)fieldCaptured:(const void *)data observation:(const OrreXdFieldState *)state;
- (uint32_t)fieldRestoreTo:(void *)data;
- (const OrreXdFieldState *)fieldExpected;
- (void)fieldVerified:(const OrreXdFieldState *)actual;
- (void)fieldRestoreStatus:(uint32_t)status;
- (void)fieldProgress:(uint32_t)phase;
- (uint32_t)fieldAutomatic:(uint32_t)event stage:(uint32_t)stage;
- (int)resumeFast;
- (void)configureRenderQuality;
- (NSString *)qualityPreset;
- (void)showQualityMenu;
- (void)recordQualityTable;
- (void)finishResumePresentation;
- (void)showResumePresentationWithHelp:(BOOL)help;
- (void)continueResumeManually;
- (void)expireResume;
@end

@interface OrrePresentationTick : NSObject
@property(nonatomic, weak) OrreRetailController *controller;
- (void)tick:(CADisplayLink *)link;
@end

@implementation OrrePresentationTick
- (void)tick:(CADisplayLink *)link {
    OrreRetailController *controller = self.controller;
    if (controller) [controller showPendingFrame];
    else [link invalidate];
}
@end

static int startRenderer(void *context) {
    if (!glmtl::init({})) return 0;
    GXPC_SetAutoPresent(0);
    if (GXPC_Init(glmtl::getProc, 1)) {
        [(__bridge OrreRetailController *)context configureRenderQuality];
        return 1;
    }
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

static void recordMetalWait(void *context, const char *function) {
    [(__bridge OrreRetailController *)context recordMetalWait:function];
}

static void reportDiagnostic(void *, const char *message) {
    [bootLog() recordPhase:[NSString stringWithUTF8String:message]];
}

static void reportColosseumStage(void *, const char *message) {
    [bootLog() recordStartupStage:[NSString stringWithUTF8String:message]];
}

static void reportColosseumCallFailure(void *, const char *message) {
    orre_gc6e01_boot_trace(message);
    [bootLog() recordCallFailure:[NSString stringWithUTF8String:message]];
}

static void reportCallFailure(void *, const char *message) {
    [bootLog() recordCallFailure:[NSString stringWithUTF8String:message]];
}

static int takeWarningTap(void *context) {
    return [(__bridge OrreRetailController *)context takeWarningTap];
}

static unsigned frameLifecycle(void *context) {
    return [(__bridge OrreRetailController *)context frameLifecycle];
}

static void presentFrame(void *context, const OrreVideoFrame *frame) {
    [(__bridge OrreRetailController *)context presentFrame:frame];
}

static uint32_t fieldBoundary(void *context) {
    return [(__bridge OrreRetailController *)context fieldBoundary];
}

static void fieldCaptured(void *context, const void *data, const OrreXdFieldState *state) {
    [(__bridge OrreRetailController *)context fieldCaptured:data observation:state];
}

static uint32_t fieldRestore(void *context, void *data) {
    return [(__bridge OrreRetailController *)context fieldRestoreTo:data];
}

static const OrreXdFieldState *fieldExpected(void *context) {
    return [(__bridge OrreRetailController *)context fieldExpected];
}

static void fieldVerified(void *context, const OrreXdFieldState *actual) {
    [(__bridge OrreRetailController *)context fieldVerified:actual];
}

static NSString *fieldObservation(const OrreXdFieldState &state) {
    return [NSString stringWithFormat:@"地点 %u XYZ=(%.3f, %.3f, %.3f) 向き %.4f rad 手持ち・HP %08X 持ち物 %08X 進行フラグ %08X 乱数 %08X 所持金 %u",
        state.floor, state.x, state.y, state.z, state.yaw, state.party, state.items, state.flags, state.seed, state.money];
}

static void fieldProgress(void *context, uint32_t phase) {
    [(__bridge OrreRetailController *)context fieldProgress:phase];
}

static uint32_t fieldAutomatic(void *context, uint32_t event, uint32_t stage) {
    return [(__bridge OrreRetailController *)context fieldAutomatic:event stage:stage];
}

static int resumeFast(void *context) {
    return [(__bridge OrreRetailController *)context resumeFast];
}

static NSString *resumeStageName(uint32_t stage) {
    static NSString *const stages[] = {@"端末・原作の準備", @"ロゴ", @"警告画面", @"タイトル（194）",
        @"カード処理中（199はファイル読込）", @"カード読込完了通知（種別12／0081）", @"カード処理結果の反映", @"タイトルメニューの演出",
        @"タイトルメニュー（195）・つづきから", @"データ確認の準備", @"データ確認・はい",
        @"保存地点への移動（197）", @"再入場・主人公の入力待ち", @"移動入力（198）・照合待ち"};
    static_assert(sizeof(stages) / sizeof(stages[0]) == ORRE_RESUME_STAGE_COUNT);
    return stages[stage];
}

static void fieldRestoreStatus(void *context, uint32_t status) {
    [(__bridge OrreRetailController *)context fieldRestoreStatus:status];
}

enum class ResumeAttempt : unsigned { inactive, waiting, copied };

struct QualityWindow {
    unsigned scene, generation;
    double seconds, fifoMs, viMs, minimumFPS, maximumGapMs;
    unsigned frames, samples;
    unsigned gxFrames, shaderCompiles;
    uint64_t gxDraws, lowEvents;
    double secondsAt30;
    NSProcessInfoThermalState peakThermal;
    uint64_t events[ORRE_TRACE_COUNT], stageNs[ORRE_RENDER_STAGE_COUNT];
    uint64_t textureNs[2], peakFrameNs[ORRE_RENDER_STAGE_COUNT];
};

static NSString *const renderStages[] = {@"FIFO命令", @"頂点", @"TEV", @"テクスチャ",
    @"Metal発行", @"GPU完了待ち", @"音声", @"シェーダー", @"パイプライン作成", @"EFBコピー"};
static_assert(std::size(renderStages) == ORRE_RENDER_STAGE_COUNT);

static NSString *qualityScene(unsigned scene) {
    return scene == 1 ? @"フィールド（地点141付近）" : scene == 2 ? @"戦闘" : @"タイトル";
}

static NSString *qualityResultKey(unsigned scene, int scale, int aniso, int msaa, BOOL optimized) {
    return [NSString stringWithFormat:@"OrreRenderProfile52.%u.%d.%d.%d.%d", scene, scale, aniso, msaa, optimized];
}

static NSString *thermalLabel(NSProcessInfoThermalState state) {
    switch (state) {
        case NSProcessInfoThermalStateNominal: return @"通常";
        case NSProcessInfoThermalStateFair: return @"やや高い";
        case NSProcessInfoThermalStateSerious: return @"高い";
        case NSProcessInfoThermalStateCritical: return @"非常に高い";
        default: return @"未確認";
    }
}

@implementation OrreRetailController {
    BOOL _colosseum;
    OrreDiscStore *_store;
    UILabel *_status;
    UIImageView *_screen;
    OrreXdRenderQuality _renderQuality;
    BOOL _renderOptimized;
    BOOL _autoQuality;
    unsigned _autoLow, _autoStable, _autoFrames, _autoGeneration;
    int _autoCeiling, _autoPendingScale;
    CFTimeInterval _autoAt, _autoCooldownUntil;
    NSTimeInterval _asyncXfbAt;
    OrreVideoFrame _asyncXfbFrame;
    uint64_t _asyncXfbId;
    int _asyncWidth, _asyncHeight;
    BOOL _asyncXfbDisabled;
    std::atomic_uint _qualityRequested;
    QualityWindow _qualityWindow;
    unsigned _qualityFilters;
    unsigned _qualityMeasured, _qualityPassing;
    CGSize _qualityOutputSize;
    CGSize _qualityPanelSize;
    OrreTouchPad *_touchPad;
    OrreTouchView *_controls;
    uint64_t _inputStartNs;
    BOOL _inputVisible;
    BOOL _sharingReport;
    BOOL _observingAudioSession, _secondaryAudio;
    uint32_t _audioPublishedGeneration;
    BOOL _audioSessionActive;
    BOOL _audioSessionInterrupted;
    BOOL _audioServicesUnavailable;
    BOOL _audioNeedsConfiguration;
    std::atomic_bool _framePending, _presentationEnabled;
    CADisplayLink *_presentationClock;
    UIImage *_pendingImage;
    uint64_t _pendingFrameID, _pendingInputAt, _lastSubmittedFrameID;
    uint64_t _lastShownFrameNs, _inputFrameID, _sampledInputNs;
    unsigned _previousDisplayedFrames;
    double _previousDisplaySample;
    double _previousGameRetraces;
    std::atomic_uint_fast64_t _maxFrameIntervalNs, _maxInputDisplayNs;
    std::atomic_uint _videoCallbacks;
    std::atomic_uint _rgbaReads;
    std::atomic_uint _lastRenderDraws;
    std::atomic_uint _uiFrames;
    std::atomic_uint_fast64_t _uiFrameID;
    NSTimeInterval _lastUIPresentedAt;
    uint64_t _lastCheckpointFrame;
    BOOL _wasBackgrounded;
    std::atomic_bool _inBackground;
    std::atomic<unsigned> _backgroundGeneration;
    std::atomic<uint64_t> _foregroundAudioNs;
    double _minimumDmaRate;
    double _maximumBgmLateMs;
    BOOL _missedAdvanceCheckpoint;
    nw_path_monitor_t _networkAtBoot;
    BOOL _diagnostics;
    NSUInteger _requestedLoadSlot;
    std::atomic_bool _resumeLoading, _resumeFast;
    std::atomic<ResumeAttempt> _resumeAttempt;
    OrreXdResumeAuto _resumeAuto;
    uint64_t _resumePauseNs, _resumeStageTicks, _resumeStageClockEvents;
    uint32_t _resumeClockStages;
    uint32_t _resumeCardWaitStage;
    BOOL _resumeHelpVisible;
    NSTimeInterval _resumeHostReady, _resumeLogoAt, _resumePhaseAt[ORRE_FIELD_ENTRY + 1], _resumePlayableAt;
    uint64_t _resumeLogoTicks, _resumePhaseTicks[ORRE_FIELD_ENTRY + 1], _resumePlayableTicks;
    OrreXdFieldSlot *_fieldLoad;
    OrreXdFieldState _fieldExpectation;
    OrreDiscRevision _fieldDisc;
    uint32_t _fieldBuild;
    std::atomic<uint64_t> _fieldReadyAt, _fieldSaveRequest;
    uint64_t _fieldRequestNumber;
    uint64_t _fieldWritingRequest;
    BOOL _fieldSaveBusy;
    OrreXdJapaneseSession *_japanese;
    std::atomic_bool _warningTap;
    std::atomic_bool _warningFinished;
    BOOL _started;
    BOOL _finished;
    std::atomic<unsigned> _originalStage;
    unsigned _lastMetalWaitStage;
    dispatch_source_t _reportHeartbeat;
    dispatch_queue_t _periodicWriter;
    dispatch_semaphore_t _periodicSlot;
    std::atomic<unsigned> _lastPeriodicSecond;
    std::atomic<unsigned> _missedPeriodicSamples;
    BOOL _firstFrame;
    BOOL _submittedFrame;
    BOOL _initialBlack;
    BOOL _selectedXfb;
    BOOL _readXfb;
    BOOL _xfbReadFailure;
    BOOL _recordedSwitch;
    const void *_lastReadXfb;
    NSTimeInterval _nextVideoSummary;
    NSTimeInterval _startTime;
    NSTimeInterval _transitionDiagnosticsUntil;
    double _lowestTransitionPcmCoverage;
    NSUInteger _captureIndex;
}

- (instancetype)initWithStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics loadSlot:(NSUInteger)slot {
    if ((self = [super initWithNibName:nil bundle:nil])) {
        _store = store;
        _diagnostics = diagnostics;
        _requestedLoadSlot = slot;
        _resumeLoading.store(slot != 0);
        _resumeFast.store(false);
        _qualityRequested.store(0);
        _resumeAttempt.store(slot ? ResumeAttempt::waiting : ResumeAttempt::inactive);
        _fieldBuild = [[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] intValue];
        _fieldReadyAt.store(0);
        _fieldSaveRequest.store(0);
        _foregroundAudioNs.store(0);
        _warningTap.store(false);
        _warningFinished.store(false);
    }
    return self;
}

- (instancetype)initWithColosseumStore:(OrreDiscStore *)store diagnostics:(BOOL)diagnostics {
    if ((self = [self initWithStore:store diagnostics:diagnostics loadSlot:0])) _colosseum = YES;
    return self;
}

- (void)dealloc {
    [_presentationClock invalidate];
    if (_reportHeartbeat) dispatch_source_cancel(_reportHeartbeat);
    orre_touch_pad_close(_touchPad);
}

- (void)updateInputActivity {
    const BOOL active = _inputVisible && !_sharingReport && !_finished && !_resumeLoading.load() &&
        UIApplication.sharedApplication.applicationState == UIApplicationStateActive;
    [_controls setInputActive:active];
}

- (void)inputResigned:(NSNotification *)notification {
    (void)notification;
    [_controls setInputActive:NO];
}

- (void)viewWillTransitionToSize:(CGSize)size
        withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
    [_controls setInputActive:NO];
    [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
    [coordinator animateAlongsideTransition:nil completion:^(__unused id<UIViewControllerTransitionCoordinatorContext> context) {
        [self updateInputActivity];
    }];
}

- (NSString *)touchReport {
    OrreTouchPadSnapshot state = orre_touch_pad_snapshot(_touchPad);
    NSString *last = state.last_delivery_ns && state.last_delivery_ns >= _inputStartNs
        ? [NSString stringWithFormat:@"%.3f秒", double(state.last_delivery_ns - _inputStartNs) / 1e9] : @"未到達";
    return [NSString stringWithFormat:@"タッチ入力｜最終PAD到達 %@ ／ 押しっぱなし検出・強制解除 %u件", last, state.forced_releases];
}

- (void)inputResumed:(NSNotification *)notification {
    (void)notification;
    [self updateInputActivity];
    [self resumeRetailAudioSessionIfNeeded];
}

- (void)recordMemoryAt:(NSString *)moment kind:(OrreBootMemorySampleKind)kind {
    recordBootMemory(moment, kind);
}

- (void)didReceiveMemoryWarning {
    [super didReceiveMemoryWarning];
    if (_started && !_finished) [self recordMemoryAt:@"iOSメモリー警告" kind:OrreBootMemoryWarning];
}

- (OrreXdJapaneseSession *)japaneseSession {
    @synchronized (self) { return _japanese; }
}

- (NSString *)saveJapaneseReportAndPreview:(BOOL)preview {
    OrreXdJapaneseSession *session = [self japaneseSession];
    if (!session) return nil;
    NSString *official, *full, *screen = nil;
    @synchronized (session) {
        official = [session officialSummaryWithIDs:YES];
        full = [session summaryWithItemIDs:YES];
        if (preview) screen = [session summaryWithItemIDs:NO];
    }
    if (official) [bootLog() recordOfficialJapaneseSummary:official];
    [bootLog() recordJapaneseSummary:full];
    return screen;
}

- (void)updateJapaneseReport { [self saveJapaneseReportAndPreview:NO]; }

- (void)showJapaneseDiagnostics {
    UIAlertController *notice = [UIAlertController alertControllerWithTitle:@"日本語表示診断"
        message:[self saveJapaneseReportAndPreview:YES] ?: @"日本語表示は有効になっていません。起動報告に理由があります。"
        preferredStyle:UIAlertControllerStyleAlert];
    [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleDefault handler:nil]];
    [self presentViewController:notice animated:YES completion:nil];
}

- (void)viewDidLoad {
    if (_colosseum) orre_gc6e01_boot_trace("起動画面の構築を開始");
    [super viewDidLoad];
    self.title = _colosseum ? @"コロシアムの起動" : @"原作の起動";
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"報告を共有"
        style:UIBarButtonItemStylePlain target:self action:@selector(shareLog)];
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    _status = [UILabel new];
    _status.text = _resumeLoading.load() ? @"保存枠を読み込み中…" : @"使用中のディスクを確認しています。";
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
    if (_diagnostics && !_colosseum) {
        UIBarButtonItem *japanese = [[UIBarButtonItem alloc] initWithTitle:@"日本語診断"
            style:UIBarButtonItemStylePlain target:self action:@selector(showJapaneseDiagnostics)];
        self.navigationItem.rightBarButtonItems = @[self.navigationItem.rightBarButtonItem, japanese];
        [self showWarningButton];
        _screen.userInteractionEnabled = YES;
        [_screen addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(queueWarningTap:)]];
    } else if (!_colosseum) [self showFieldMenuButton];
    [self.view addSubview:_screen];
    _controls = [OrreTouchView new];
    _controls.translatesAutoresizingMaskIntoConstraints = NO;
    _screen.hidden = _controls.hidden = _resumeLoading.load();
    if (_resumeLoading.load())
        self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"手動で続ける"
            style:UIBarButtonItemStylePlain target:self action:@selector(continueResumeManually)];
    [self.view addSubview:_controls];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    NSLayoutConstraint *half = [_controls.heightAnchor constraintEqualToAnchor:safe.heightAnchor multiplier:0.5];
    half.priority = UILayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[
        [_status.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
        [_status.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        [_status.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12],
        [_screen.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [_screen.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [_screen.topAnchor constraintEqualToAnchor:_status.bottomAnchor constant:12],
        [_screen.bottomAnchor constraintEqualToAnchor:_controls.topAnchor constant:-4],
        [_controls.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:6],
        [_controls.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-6],
        [_controls.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
        [_controls.heightAnchor constraintGreaterThanOrEqualToConstant:148], half
    ]];
}

- (void)showWarningButton {
    self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"警告を進める"
        style:UIBarButtonItemStylePlain target:self action:@selector(queueWarningAdvance)];
}

- (void)showFieldMenuButton {
    if (_resumeLoading.load()) return;
    UIBarButtonItem *slots = [[UIBarButtonItem alloc] initWithTitle:@"保存枠"
        style:UIBarButtonItemStylePlain target:self action:@selector(showFieldMenu)];
    UIBarButtonItem *quality = [[UIBarButtonItem alloc] initWithImage:[UIImage systemImageNamed:@"gauge.with.dots.needle.33percent"]
        style:UIBarButtonItemStylePlain target:self action:@selector(showQualityMenu)];
    quality.accessibilityLabel = @"画質の試作";
    self.navigationItem.leftBarButtonItems = @[slots, quality];
}

- (void)fieldNotice:(NSString *)title message:(NSString *)message {
    UIAlertController *notice = [UIAlertController alertControllerWithTitle:title message:message
        preferredStyle:UIAlertControllerStyleAlert];
    [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    if (self.view.window && !self.presentedViewController) [self presentViewController:notice animated:YES completion:nil];
}

- (BOOL)canSaveField {
    const uint64_t tick = _fieldReadyAt.load();
    return !_fieldSaveBusy && tick && orre_host_monotonic_ns(NULL) - tick <= 250 * NSEC_PER_MSEC;
}

- (void)showFieldMenu {
    const BOOL canSave = [self canSaveField];
    UIAlertController *menu = [UIAlertController alertControllerWithTitle:@"その場セーブ"
        message:canSave ? nil : @"今はセーブできません。戦闘・会話・演出・画面の切り替えが終わり、フィールドを歩ける状態で開いてください。"
        preferredStyle:UIAlertControllerStyleAlert];
    for (NSUInteger slot = 1; slot <= ORRE_XD_FIELD_SAVE_SLOTS; ++slot) {
        NSURL *url = OrreXdFieldSlotURL(_store.root, slot);
        BOOL used = [NSFileManager.defaultManager fileExistsAtPath:url.path];
        NSString *title = [NSString stringWithFormat:@"枠 %lu に%@", (unsigned long)slot, used ? @"上書き" : @"保存"];
        UIAlertAction *action = [UIAlertAction actionWithTitle:title
            style:used ? UIAlertActionStyleDestructive : UIAlertActionStyleDefault
            handler:^(__unused UIAlertAction *action) { [self queueFieldSave:slot]; }];
        action.enabled = canSave;
        [menu addAction:action];
    }
    [menu addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:menu animated:YES completion:nil];
}

- (void)showQualityMenu {
    UIAlertController *menu = [UIAlertController alertControllerWithTitle:@"画質の試作"
        message:_diagnostics ? @"計測を始めたら、同じ場所・場面で30秒待ってください。" :
            @"負荷の計測には、起動メニューの「原作起動の診断モード」をオンにしてください。"
        preferredStyle:UIAlertControllerStyleAlert];
    for (unsigned scene = 1; scene <= 3; ++scene) {
        UIAlertAction *measure = [UIAlertAction actionWithTitle:[qualityScene(scene) stringByAppendingString:@"を30秒計測"]
            style:UIAlertActionStyleDefault handler:^(__unused UIAlertAction *action) {
                self->_qualityRequested.store(scene);
            }];
        measure.enabled = _diagnostics;
        [menu addAction:measure];
    }
    [menu addAction:[UIAlertAction actionWithTitle:@"組み合わせ表を報告に記録" style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) { [self recordQualityTable]; }]];
    [menu addAction:[UIAlertAction actionWithTitle:@"表示の異常を記録" style:UIAlertActionStyleDefault
        handler:^(__unused UIAlertAction *action) {
            UIAlertController *mark = [UIAlertController alertControllerWithTitle:@"表示が崩れた場所"
                message:nil preferredStyle:UIAlertControllerStyleAlert];
            for (unsigned scene = 1; scene <= 3; ++scene) {
                [mark addAction:[UIAlertAction actionWithTitle:qualityScene(scene) style:UIAlertActionStyleDefault
                    handler:^(__unused UIAlertAction *choice) {
                        [bootLog() recordPhase:[NSString stringWithFormat:@"画質試作｜表示異常 ／ %@ ／ %@", qualityScene(scene), [self qualityPreset]]];
                    }]];
            }
            [mark addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
            dispatch_async(dispatch_get_main_queue(), ^{ [self presentViewController:mark animated:YES completion:nil]; });
        }]];
    [menu addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:menu animated:YES completion:nil];
}

- (void)recordQualityTable {
    NSMutableArray<NSString *> *table = [NSMutableArray arrayWithObject:
        @"各30秒 ／ GXバッチ数・Metal発行数とFIFO時間は毎秒 ／ fpsは画面提示"];
    NSUserDefaults *settings = NSUserDefaults.standardUserDefaults;
    for (int scale = 1; scale <= 2; ++scale) {
        for (int msaa = 0; msaa <= 2; msaa += 2) {
            NSMutableArray<NSString *> *rows = [NSMutableArray arrayWithCapacity:2];
            for (unsigned scene = 1; scene <= 2; ++scene) {
                NSDictionary *row = [settings dictionaryForKey:qualityResultKey(scene, scale, 4, msaa, YES)];
                NSString *value = row ? [NSString stringWithFormat:
                    @"%.1ffps・GX%.0f・Metal%.0f・バッチ/primitive %.3f・FIFO%.0fms・GPU待ち%.0fms・境界通過+%u・%@",
                    [row[@"fps"] doubleValue], [row[@"gx"] doubleValue], [row[@"draws"] doubleValue],
                    [row[@"batchRatio"] doubleValue], [row[@"fifo"] doubleValue], [row[@"wait"] doubleValue],
                    [row[@"low"] unsignedIntValue], thermalLabel((NSProcessInfoThermalState)[row[@"thermal"] integerValue])] : @"未測定";
                [rows addObject:[NSString stringWithFormat:@"%@ %@", qualityScene(scene), value]];
            }
            [table addObject:[NSString stringWithFormat:@"%d倍 MSAA %dx ／ %@", scale, msaa,
                [rows componentsJoinedByString:@" ／ "]]];
        }
    }
    [bootLog() recordQualityTable:table];
}

- (NSString *)qualityPreset {
    @synchronized (self) {
        return [NSString stringWithFormat:@"EFB %d倍 ／ 異方性 %dx ／ MSAA %dx",
            MAX(1, _renderQuality.scale), MAX(1, _renderQuality.anisotropy), _renderQuality.msaa];
    }
}

- (void)configureRenderQuality {
    NSUserDefaults *settings = NSUserDefaults.standardUserDefaults;
    const int scale = (int)[settings integerForKey:OrreRenderScaleSetting];
    const int aniso = (int)[settings integerForKey:OrreRenderAnisotropySetting];
    const int msaa = (int)[settings integerForKey:OrreRenderMsaaSetting];
    OrreXdRenderQuality actual{};
    const BOOL optimized = [settings boolForKey:OrreRenderOptimizeSetting];
    orre_sms_gx_set_optimization(optimized);
    const int applied = orre_sms_gx_configure_quality(scale, aniso, msaa, &actual);
    @synchronized (self) {
        _renderQuality = actual;
        _renderOptimized = optimized;
    }
    [self recordQualityTable];
    _autoQuality = [settings boolForKey:OrreRenderAutoSetting];
    _autoCeiling = MAX(actual.scale, 1);
    const int actualScale = MAX(_renderQuality.scale, 1);
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜%@ ／ 描画の軽量化 %@ ／ 自動調整 %@ ／ 原作EFB %d×%d ／ Metal EFB %d×%d ／ EFB→XFBは最近傍 ／ %@",
        [self qualityPreset], optimized ? @"オン" : @"オフ", _autoQuality ? @"オン" : @"オフ",
        _renderQuality.efb_width / actualScale, _renderQuality.efb_height / actualScale,
        _renderQuality.efb_width, _renderQuality.efb_height,
        applied ? @"指定どおり" : [NSString stringWithFormat:@"設定値 %d倍・異方性 %dx・MSAA %dx の一部を適用できず",
            MAX(1, scale), MAX(1, aniso), msaa]]];
}

- (void)updateAutomaticQuality:(NSTimeInterval)now {
    if (!_autoQuality) return;
    OrreXdRenderQuality actual{};
    const int result = orre_sms_gx_take_scale_result(&actual);
    if (result) {
        const int before = _renderQuality.scale;
        @synchronized (self) { _renderQuality = actual; }
        [bootLog() recordPhase:[NSString stringWithFormat:@"画質試作｜自動調整 %@ %d→%d倍 ／ %@",
            result < 0 ? @"適用失敗" : actual.scale < before ? @"下げた" : @"戻した",
            before, result < 0 ? _autoPendingScale : actual.scale, [self qualityPreset]]];
        _autoPendingScale = 0;
        if (result < 0) _autoCeiling = actual.scale;
    }
    const unsigned generation = [self frameLifecycle];
    const bool suspended = !_submittedFrame || generation & 1 || _resumeLoading.load() ||
        _qualityWindow.scene || _qualityRequested.load();
    const unsigned frames = _uiFrames.load();
    if (suspended || !_autoAt || generation != _autoGeneration) {
        _autoAt = now;
        _autoFrames = frames;
        _autoGeneration = generation;
        _autoLow = _autoStable = 0;
        _autoCooldownUntil = now + 5;
        return;
    }
    const double elapsed = now - _autoAt;
    if (elapsed < 1) return;
    const double fps = (frames - _autoFrames) / elapsed;
    _autoAt = now;
    _autoFrames = frames;
    if (now < _autoCooldownUntil || _autoPendingScale || elapsed > 3) return;
    _autoLow = fps < 28.5 ? _autoLow + 1 : 0;
    const bool cool = NSProcessInfo.processInfo.thermalState <= NSProcessInfoThermalStateFair;
    // Restoration has a longer dwell and is re-evaluated if it fails to hold 30fps.
    _autoStable = fps >= 29.5 && cool ? _autoStable + 1 : 0;
    const int scale = _renderQuality.scale;
    const int target = orre_gx_scale_for_cadence(scale, _autoCeiling, _autoLow, _autoStable);
    if (target == scale) return;
    _autoLow = _autoStable = 0;
    _autoPendingScale = target;
    _autoCooldownUntil = now + 10;
    orre_sms_gx_request_scale(target);
    [bootLog() recordPhase:[NSString stringWithFormat:@"画質試作｜自動調整要求 %d→%d倍 ／ 表示 %.1ffps ／ 温度 %@",
        scale, target, fps, thermalLabel(NSProcessInfo.processInfo.thermalState)]];
}

- (void)recordRenderProfile {
    const QualityWindow &window = _qualityWindow;
    const double span = window.seconds;
    const auto count = [&window](OrreXdRenderEvent event) { return static_cast<unsigned long long>(window.events[event]); };
    const double draws = count(ORRE_METAL_DRAW) / span;
    const double fps30 = 100.0 * window.secondsAt30 / span;
    NSString *scene = qualityScene(window.scene);
    NSString *mode = _renderOptimized ? @"軽量化オン" : @"軽量化オフ";
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜描画内訳 %@・%@ ／ GXバッチ %.0f/秒 Metal描画 %.0f/秒 ／ GX状態変更 %.0f/秒（分割 %.0f） Metalパイプライン結合 %.0f/秒 ／ 新規シェーダー %u・パイプライン %llu（区間内）",
        scene, mode, window.gxDraws / span, draws,
        count(ORRE_GX_STATE_CHANGES) / span, count(ORRE_GX_STATE_SPLITS) / span,
        count(ORRE_METAL_PIPELINE_BIND) / span, window.shaderCompiles, count(ORRE_PIPELINE_CREATE)]];
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜変換・コピー %@・%@ ／ テクスチャ変換 %llu回 %.1fms ／ 再利用 %llu回 %.1fms（照合含む） ／ EFB→XFB %llu回（省略 %llu） EFB→テクスチャ %llu回 ／ 頂点 %.1fms ／ 表示29.5fps以上 %.0f%%",
        scene, mode, count(ORRE_TEXTURE_CONVERT), double(window.textureNs[1]) / 1e6,
        count(ORRE_TEXTURE_CACHE_HIT), double(window.textureNs[0]) / 1e6,
        count(ORRE_EFB_COPY_DISPLAY), count(ORRE_EFB_COPY_REUSE), count(ORRE_EFB_COPY_TEXTURE),
        double(window.stageNs[ORRE_RENDER_VERTEX]) / 1e6, fps30]];
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜描画回数の内訳 %@・%@ ／ GXバッチ %.0f→Metal発行 %.0f/秒 ／ 分割 XF %llu・BP %llu ／ 描画範囲 %llu（結合 %llu） ／ 深度追加 %llu ／ 同一頂点・索引 %llu/%llu（小さい連続描画内） ／ 非同期XFB %llu",
        scene, mode, window.gxDraws / span, draws, count(ORRE_XF_BATCH_SPLIT), count(ORRE_BP_BATCH_SPLIT),
        count(ORRE_GX_RANGES), count(ORRE_GX_RANGES_MERGED), count(ORRE_ORDERED_DEPTH_CALLS),
        count(ORRE_GEOMETRY_REPEAT), count(ORRE_GEOMETRY_CHECKED), count(ORRE_ASYNC_XFB)]];
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜結合・分割の理由 %@・%@ ／ 未使用XF %llu・未使用テクスチャ %llu・遅延同期 %llu を維持 ／ アリーナ範囲 %llu を結合 ／ 頂点形式で分割 %llu ／ バッチ/primitive %.3f",
        scene, mode, count(ORRE_XF_UNUSED_WRITE), count(ORRE_BP_UNUSED_TEXTURE_WRITE),
        count(ORRE_TOKEN_BATCH_JOIN), count(ORRE_ARENA_PACKED), count(ORRE_FORMAT_BATCH_SPLIT),
        count(ORRE_PRIMITIVE) ? double(window.gxDraws) / count(ORRE_PRIMITIVE) : 0]];
    if (window.gxFrames) {
        unsigned order[ORRE_RENDER_STAGE_COUNT];
        for (unsigned i = 0; i < std::size(order); ++i) order[i] = i;
        std::stable_sort(std::begin(order), std::end(order), [&window](unsigned lhs, unsigned rhs) {
            return window.stageNs[lhs] > window.stageNs[rhs];
        });
        NSMutableArray<NSString *> *top = [NSMutableArray array];
        for (unsigned i = 0; i < 5 && window.stageNs[order[i]]; ++i) {
            const unsigned stage = order[i];
            [top addObject:[NSString stringWithFormat:@"%@ %.2f/%.2fms", renderStages[stage],
                double(window.stageNs[stage]) / (1e6 * window.gxFrames), double(window.peakFrameNs[stage]) / 1e6]];
        }
        [bootLog() recordPhase:[NSString stringWithFormat:@"画質試作｜1原作フレームの上位5処理（平均/最大） %@・%@ ／ %@",
            scene, mode, [top componentsJoinedByString:@" ／ "]]];
    }
    if (!window.gxFrames || window.frames == 0) return;
    const OrreXdRenderQuality &quality = _renderQuality;
    NSString *before = qualityResultKey(window.scene, quality.scale, quality.anisotropy, quality.msaa, NO);
    NSString *after = qualityResultKey(window.scene, quality.scale, quality.anisotropy, quality.msaa, YES);
    NSUserDefaults *settings = NSUserDefaults.standardUserDefaults;
    [settings setObject:@{@"fifo":@(window.fifoMs / span), @"draws":@(draws), @"fps30":@(fps30),
        @"fps":@(window.frames / span), @"wait":@(window.stageNs[ORRE_RENDER_WAIT] / (1e6 * span)),
        @"gx":@(window.gxDraws / span),
        @"batchRatio":@(count(ORRE_PRIMITIVE) ? double(window.gxDraws) / count(ORRE_PRIMITIVE) : 0),
        @"calls":@(count(ORRE_METAL_DRAW_CALL) / span),
        @"low":@(window.lowEvents),
        @"thermal":@(window.peakThermal)} forKey:_renderOptimized ? after : before];
    [self recordQualityTable];
    NSDictionary *base = [settings dictionaryForKey:before];
    NSDictionary *fast = [settings dictionaryForKey:after];
    if (base && fast) {
        [bootLog() recordPhase:[NSString stringWithFormat:
            @"画質試作｜前後比較 %@ %@ ／ オフ→オン FIFO %.1f→%.1fms/秒 ／ GXバッチ %.0f→%.0f/秒 ／ Metal発行 %.0f→%.0f/秒 ／ バックエンド描画呼出 %.0f→%.0f/秒 ／ バッチ/primitive %.3f→%.3f ／ 表示 %.1f→%.1ffps ／ 最高温度 %@→%@",
            scene, [self qualityPreset], [base[@"fifo"] doubleValue], [fast[@"fifo"] doubleValue],
            [base[@"gx"] doubleValue], [fast[@"gx"] doubleValue],
            [base[@"draws"] doubleValue], [fast[@"draws"] doubleValue],
            [base[@"calls"] doubleValue], [fast[@"calls"] doubleValue],
            [base[@"batchRatio"] doubleValue], [fast[@"batchRatio"] doubleValue],
            [base[@"fps"] doubleValue], [fast[@"fps"] doubleValue],
            thermalLabel((NSProcessInfoThermalState)[base[@"thermal"] integerValue]),
            thermalLabel((NSProcessInfoThermalState)[fast[@"thermal"] integerValue])]];
    }
}

- (void)sampleQualityFor:(double)seconds frames:(unsigned)frames gap:(double)gap
            fifo:(double)fifo vi:(double)vi render:(const OrreXdRenderSummary *)render low:(unsigned)low {
    const unsigned filters = orre_sms_gx_quality_filters();
    if (filters != _qualityFilters) {
        _qualityFilters = filters;
        [bootLog() recordPhase:[NSString stringWithFormat:
            @"画質試作｜使用したGXフィルター 拡大 %@%@ ／ 縮小 %@%@ ／ ミップ %@%@%@ ／ 効果用ミップ %@（本来のLOD）",
            filters & ORRE_MAG_NEAREST ? @"最近傍 " : @"", filters & ORRE_MAG_LINEAR ? @"線形" : @"",
            filters & ORRE_MIN_NEAREST ? @"最近傍 " : @"", filters & ORRE_MIN_LINEAR ? @"線形" : @"",
            filters & ORRE_MIP_NONE ? @"なし " : @"", filters & ORRE_MIP_NEAREST ? @"最近傍レベル " : @"",
            filters & ORRE_MIP_LINEAR ? @"レベル間線形" : @"", filters & ORRE_MIP_EFFECT ? @"あり" : @"未検出"]];
    }
    const unsigned request = _qualityRequested.exchange(0);
    const unsigned generation = [self frameLifecycle];
    if (request) {
        if (_autoPendingScale) {
            _qualityRequested.store(request);
            return;
        }
        _qualityWindow = {};
        _qualityWindow.scene = request;
        _qualityWindow.generation = generation;
        _qualityWindow.minimumFPS = 1000.0;
        orre_sms_gx_set_profile(1);
        [bootLog() recordPhase:[NSString stringWithFormat:@"画質試作｜30秒計測開始 ／ %@ ／ %@ ／ 軽量化 %@",
            qualityScene(request), [self qualityPreset], _renderOptimized ? @"オン" : @"オフ"]];
        return; // The interval before the menu closed belongs to the previous scene.
    }
    if (!_qualityWindow.scene || seconds <= 0) return;
    if (generation != _qualityWindow.generation || (generation & 1)) {
        [bootLog() recordPhase:@"画質試作｜30秒計測を中断（アプリの表示状態が変化）"];
        _qualityWindow = {};
        orre_sms_gx_set_profile(0);
        return;
    }
    _qualityWindow.seconds += seconds;
    _qualityWindow.fifoMs += fifo;
    _qualityWindow.viMs += vi;
    _qualityWindow.frames += frames;
    _qualityWindow.lowEvents += low;
    _qualityWindow.gxFrames += render->frames;
    _qualityWindow.gxDraws += render->draws;
    _qualityWindow.shaderCompiles += render->shader_compiles;
    if (frames / seconds >= 29.5) _qualityWindow.secondsAt30 += seconds;
    for (unsigned i = 0; i < ORRE_TRACE_COUNT; ++i) _qualityWindow.events[i] += render->events[i];
    for (unsigned i = 0; i < ORRE_RENDER_STAGE_COUNT; ++i) {
        _qualityWindow.stageNs[i] += render->time_ns[i];
        _qualityWindow.peakFrameNs[i] = MAX(_qualityWindow.peakFrameNs[i], render->peak_frame_ns[i]);
    }
    for (unsigned i = 0; i < 2; ++i) _qualityWindow.textureNs[i] += render->texture_cache_ns[i];
    ++_qualityWindow.samples;
    _qualityWindow.minimumFPS = MIN(_qualityWindow.minimumFPS, frames / seconds);
    _qualityWindow.maximumGapMs = MAX(_qualityWindow.maximumGapMs, gap);
    const NSProcessInfoThermalState thermal = NSProcessInfo.processInfo.thermalState;
    if (thermal > _qualityWindow.peakThermal) _qualityWindow.peakThermal = thermal;
    if (_qualityWindow.seconds < 30.0) return;
    const double span = _qualityWindow.seconds;
    const double fps = _qualityWindow.frames / span;
    const BOOL maintained = fps >= 29.5 && _qualityWindow.minimumFPS >= 28.0;
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"画質試作｜%@ %@ ／ %.1f秒 %u区間 ／ GP FIFO %.1fms/秒 ／ VI提示 %.1fms/秒 ／ 表示 平均%.1f 最低%.1ffps ／ 最大間隔 %.1fms ／ thermalState 最終%@・最高%@ ／ 30fps %@ ／ 境界通過 +%llu",
        qualityScene(_qualityWindow.scene), [self qualityPreset], span, _qualityWindow.samples,
        _qualityWindow.fifoMs / span, _qualityWindow.viMs / span, fps, _qualityWindow.minimumFPS,
        _qualityWindow.maximumGapMs, thermalLabel(thermal), thermalLabel(_qualityWindow.peakThermal),
        maintained ? @"維持" : @"未達", static_cast<unsigned long long>(_qualityWindow.lowEvents)]];
    [self recordRenderProfile];
    const unsigned sceneBit = 1u << (_qualityWindow.scene - 1);
    _qualityMeasured |= sceneBit;
    _qualityPassing = maintained ? _qualityPassing | sceneBit : _qualityPassing & ~sceneBit;
    if ((_qualityMeasured & 3) == 3) {
        [bootLog() recordPhase:[NSString stringWithFormat:
            @"画質試作｜組み合わせ判定 %@ ／ フィールド %@ ／ 戦闘 %@ ／ 30fps %@",
            [self qualityPreset], _qualityPassing & 1 ? @"維持" : @"未達", _qualityPassing & 2 ? @"維持" : @"未達",
            (_qualityPassing & 3) == 3 ? @"両方で維持" : @"両方での維持は未達"]];
    }
    _qualityWindow = {};
    orre_sms_gx_set_profile(0);
}

- (void)queueFieldSave:(NSUInteger)slot {
    if (![self canSaveField]) {
        [self fieldNotice:@"今はセーブできません" message:@"フィールドを歩ける状態でもう一度開いてください。"];
        return;
    }
    _fieldSaveBusy = YES;
    const uint64_t request = (++_fieldRequestNumber << 8) | slot;
    _fieldSaveRequest.store(request);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        uint64_t expected = request;
        if (self->_fieldSaveRequest.compare_exchange_strong(expected, 0)) {
            self->_fieldSaveBusy = NO;
            [self fieldNotice:@"今はセーブできません" message:@"フィールドを歩ける状態でもう一度開いてください。"];
        }
    });
}

- (uint32_t)fieldBoundary {
    _fieldReadyAt.store(orre_host_monotonic_ns(NULL));
    if (!_fieldSaveRequest.load()) return 0;
    _fieldWritingRequest = _fieldSaveRequest.exchange(0);
    return _fieldWritingRequest != 0;
}

- (void)fieldCaptured:(const void *)data observation:(const OrreXdFieldState *)input {
    const uint64_t request = _fieldWritingRequest;
    const NSUInteger slot = request & 0xff;
    _fieldWritingRequest = 0;
    if (!slot) return;
    NSData *state = data ? [NSData dataWithBytes:data length:ORRE_XD_FIELD_SAVE_BYTES] : nil;
    const OrreXdFieldState observation = input ? *input : OrreXdFieldState{};
    OrreDiscRevision disc = _fieldDisc;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *error = nil;
        BOOL ok = OrreXdFieldSlotWrite(self->_store.root, slot, &disc, self->_fieldBuild, observation, state, &error);
        NSString *message = ok ? [NSString stringWithFormat:@"枠 %lu・地点 %u", (unsigned long)slot, observation.floor] : error.localizedDescription;
        [bootLog() recordGameplayCheckpoint:[NSString stringWithFormat:@"その場セーブ %@　%@", ok ? @"完了" : @"失敗", message]];
        if (ok) [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ　保存時（書込確定 枠%lu・操作%llu）　%@",
            (unsigned long)slot, (unsigned long long)(request >> 8), fieldObservation(observation)]];
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_fieldSaveBusy = NO;
            [self fieldNotice:ok ? @"保存しました" : @"保存できませんでした" message:message];
        });
    });
}

- (uint32_t)fieldRestoreTo:(void *)data {
    if (!_fieldLoad || _resumeAttempt.load() == ResumeAttempt::inactive) return 0;
    if (data) {
        auto waiting = ResumeAttempt::waiting;
        if (!_resumeAttempt.compare_exchange_strong(waiting, ResumeAttempt::copied)) return 0;
        memcpy(data, _fieldLoad.state.bytes, ORRE_XD_FIELD_SAVE_BYTES);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_resumeLoading.load()) self.navigationItem.leftBarButtonItem.enabled = NO;
        });
    }
    return _fieldLoad.floorID;
}

- (const OrreXdFieldState *)fieldExpected { return _fieldLoad ? &_fieldExpectation : nullptr; }

- (int)resumeFast {
    return _resumeFast.load() && !_inBackground.load();
}

- (void)fieldProgress:(uint32_t)phase {
    if (_fieldLoad && phase && phase <= ORRE_FIELD_ENTRY && !_resumePhaseAt[phase]) {
        _resumePhaseAt[phase] = NSProcessInfo.processInfo.systemUptime;
        _resumePhaseTicks[phase] = orre_xd_resume_clock_ticks();
    }
    if (phase == ORRE_FIELD_HANDOFF && _resumeFast.exchange(false))
        [bootLog() recordPhase:@"その場セーブ早送り｜枠を受け渡し、通常速度と音声キューの準備へ"];
    if (phase == ORRE_FIELD_ENTRY) [self fieldAutomatic:ORRE_RESUME_PROGRESS stage:ORRE_RESUME_MOVEMENT];
}

- (uint32_t)fieldAutomatic:(uint32_t)event stage:(uint32_t)stage {
    if (_resumeAttempt.load() == ResumeAttempt::inactive) return 0;
    @synchronized (self) {
        if (_resumeAttempt.load() == ResumeAttempt::inactive ||
            (_resumePauseNs && (event == ORRE_RESUME_PRESS_A || event == ORRE_RESUME_ENABLED))) return 0;
        const OrreXdResumeAuto before = _resumeAuto;
        const uint64_t now = _resumePauseNs ? _resumePauseNs : orre_host_monotonic_ns(NULL);
        if (event == ORRE_RESUME_PROGRESS && stage < ORRE_RESUME_STAGE_COUNT &&
            !(_resumeClockStages & (1u << stage))) {
            _resumeClockStages |= 1u << stage;
            NSString *reason = orre_xd_resume_fast_active()
                ? @"有効（ゲスト時計6倍・VI期限を処理、Metal提示とPCM出力を停止）"
                : _inBackground.load() ? @"無効（バックグラウンド）"
                : before.manual ? @"無効（手動操作）"
                : _resumeAttempt.load() == ResumeAttempt::copied ? @"無効（保存枠を受け渡し済み、通常描画と音声を再開）"
                : !_resumeFast.load() ? @"無効（読込画面の加速フラグがオフ）"
                : @"無効（原作ランタイムの加速コールバック未接続）";
            [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ早送り｜開始 %@ ／ %@", resumeStageName(stage), reason]];
        }
        const uint32_t value = orre_xd_resume_auto_event(&_resumeAuto, event, stage, now);
        if (!value || event == ORRE_RESUME_ENABLED || event == ORRE_RESUME_MANUAL_AT_STAGE) return value;
        if (event == ORRE_RESUME_PROGRESS || event == ORRE_RESUME_PRESS_A) {
            if (before.awaiting_accept) [bootLog() recordPhase:[NSString stringWithFormat:
                @"その場セーブ自動入力｜%@ ／ A 未受理 ／ 押し直し %u回", resumeStageName(before.stage), before.attempts - 1]];
        }
        if (event == ORRE_RESUME_PROGRESS) {
            const uint64_t ticks = orre_xd_resume_clock_ticks();
            const uint64_t clockEvents = orre_xd_resume_clock_events();
            if (_resumeStageTicks && now > before.advanced_ns && ticks >= _resumeStageTicks) {
                const double wall = (now - before.advanced_ns) / 1e9;
                const double guest = (ticks - _resumeStageTicks) / 40500000.0;
                [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ早送り｜%@ ／ 原作 %.3fs ／ 実時間 %.3fs ／ %.2f倍 ／ VI %u回 ／ 期限へ進行 %u回 ／ %@",
                    resumeStageName(before.stage), guest, wall, guest / wall,
                    (unsigned)(clockEvents >> 32) - (unsigned)(_resumeStageClockEvents >> 32),
                    (unsigned)clockEvents - (unsigned)_resumeStageClockEvents,
                    [self resumeFast] ? @"OSGetTime・VI・AIは加速中" : @"通常のOSGetTime"]];
            }
            _resumeStageTicks = ticks;
            _resumeStageClockEvents = clockEvents;
            [bootLog() recordPhase:[@"その場セーブ自動入力｜段階到達　" stringByAppendingString:resumeStageName(stage)]];
        } else {
            [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ自動入力｜%@ ／ A %@ ／ 押し直し %u回",
                resumeStageName(stage), event == ORRE_RESUME_PRESS_A ? @"押下" : @"受理", value - 1]];
        }
        return value;
    }
}

- (NSString *)resumeTimingAt:(NSTimeInterval)end playable:(BOOL)playable {
    const auto part = [](NSTimeInterval from, NSTimeInterval to, uint64_t guestFrom = 0,
                         uint64_t guestTo = 0) -> NSString * {
        if (!from || to < from) return @"—";
        const double elapsed = to - from;
        if (!guestFrom || guestTo < guestFrom || elapsed <= 0)
            return [NSString stringWithFormat:@"%.3fs", elapsed];
        return [NSString stringWithFormat:@"%.3fs（%.2f倍）", elapsed, (guestTo - guestFrom) / 40500000.0 / elapsed];
    };
    return [NSString stringWithFormat:@"%@ %@ ／ 端末の準備 %@ ／ 原作初期化 %@ ／ ロゴ・警告 %@ ／ カード %@ ／ メニュー %@ ／ 再入場 %@ ／ 照合まで %@",
        playable ? @"起動から操作可能" : @"起動から失敗", part(_startTime, end),
        part(_startTime, _resumeHostReady), part(_resumeHostReady, _resumeLogoAt),
        part(_resumeLogoAt, _resumePhaseAt[ORRE_FIELD_TITLE], _resumeLogoTicks, _resumePhaseTicks[ORRE_FIELD_TITLE]),
        part(_resumePhaseAt[ORRE_FIELD_TITLE], _resumePhaseAt[ORRE_FIELD_CARD],
             _resumePhaseTicks[ORRE_FIELD_TITLE], _resumePhaseTicks[ORRE_FIELD_CARD]),
        part(_resumePhaseAt[ORRE_FIELD_CARD], _resumePhaseAt[ORRE_FIELD_HANDOFF],
             _resumePhaseTicks[ORRE_FIELD_CARD], _resumePhaseTicks[ORRE_FIELD_HANDOFF]),
        part(_resumePhaseAt[ORRE_FIELD_HANDOFF], _resumePhaseAt[ORRE_FIELD_ENTRY],
             _resumePhaseTicks[ORRE_FIELD_HANDOFF], _resumePhaseTicks[ORRE_FIELD_ENTRY]),
        part(_resumePhaseAt[ORRE_FIELD_ENTRY], end, _resumePhaseTicks[ORRE_FIELD_ENTRY], _resumePlayableTicks)];
}

- (void)finishResumePresentation {
    dispatch_async(dispatch_get_main_queue(), ^{
        [self showResumePresentationWithHelp:NO];
    });
}

- (void)showResumePresentationWithHelp:(BOOL)help {
    _resumeFast.store(false);
    const BOOL wasHidden = _resumeLoading.exchange(false);
    if (!wasHidden && !_resumeHelpVisible) return;
    _resumeHelpVisible = help;
    _screen.hidden = _controls.hidden = NO;
    _status.text = help ? @"保存枠を保持しています。手で『つづきをあそぶ』を選んでください" : @"原作の起動";
    if (_diagnostics && !_colosseum && !_warningFinished.load()) [self showWarningButton];
    else [self showFieldMenuButton];
    [self updateInputActivity];
    const BOOL prioritizeOthers = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioPrioritizeOthersSetting];
    orre_ai_apple_set_output_muted(prioritizeOthers && _secondaryAudio);
    if (wasHidden) [bootLog() recordPhase:help ? @"その場セーブ｜目隠し解除・操作を返却（保存枠保持）" : @"その場セーブ｜画面表示と入力を開放"];
}

- (void)continueResumeManually {
    if (!_resumeLoading.load() || _resumeAttempt.load() != ResumeAttempt::waiting) return;
    @synchronized (self) {
        _resumeAuto.manual = 1;
        NSString *stage = resumeStageName(_resumeAuto.stage);
        [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ｜手動操作を選択（枠保持）　%@", stage]];
        [bootLog() recordResumeResult:[NSString stringWithFormat:@"手動で継続中（%@・枠保持）", stage] timing:nil];
    }
    [self showResumePresentationWithHelp:YES];
}

- (void)expireResume {
    if (!_resumeLoading.load() || _resumeAttempt.load() == ResumeAttempt::inactive) return;
    BOOL expired = NO;
    @synchronized (self) {
        const uint64_t now = orre_host_monotonic_ns(NULL);
        const uint32_t stageID = _resumeAuto.stage;
        if (!_resumePauseNs && stageID >= ORRE_RESUME_CARD && stageID <= ORRE_RESUME_CARD_RETURN &&
            _resumeCardWaitStage != stageID && now - _resumeAuto.advanced_ns >= UINT64_C(5000000000)) {
            _resumeCardWaitStage = stageID;
            NSString *reason = stageID == ORRE_RESUME_CARD ? @"DVD・ローカルカード処理の結果か種別12の入力受付を待機" :
                stageID == ORRE_RESUME_CARD_ACK ? @"種別12の確認入力の受理または終了を待機" : @"カード処理の結果を受けたタイトルメニューの準備を待機";
            [bootLog() recordPhase:[NSString stringWithFormat:
                @"その場セーブ早送り｜カードの進展なし %.3fs ／ %@ ／ %@ ／ A押下 %u回・間隔750ms ／ 起動 %u",
                (now - _resumeAuto.advanced_ns) / 1e9, resumeStageName(stageID), reason,
                _resumeAuto.attempts, _originalStage.load()]];
        }
        if (!_resumePauseNs && orre_xd_resume_auto_expire(&_resumeAuto, now)) {
            NSString *stage = resumeStageName(_resumeAuto.stage);
            if (_resumeAuto.awaiting_accept) [bootLog() recordPhase:[NSString stringWithFormat:
                @"その場セーブ自動入力｜%@ ／ A 未受理 ／ 押し直し %u回", stage, _resumeAuto.attempts - 1]];
            [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ自動入力｜停止 %@ ／ 15秒進展なし ／ A押下 %u回 ／ 起動 %u",
                stage, _resumeAuto.attempts, _originalStage.load()]];
            [bootLog() recordResumeResult:[NSString stringWithFormat:@"手動で継続中（%@で停止・復元後の照合待ち）", stage] timing:nil];
            expired = YES;
        }
    }
    if (expired) {
        [self showResumePresentationWithHelp:YES];
        return;
    }
    __weak OrreRetailController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        [weakSelf expireResume];
    });
}

- (void)fieldVerified:(const OrreXdFieldState *)actual {
    if (!_fieldLoad || !actual) return;
    _resumePlayableAt = NSProcessInfo.processInfo.systemUptime;
    _resumePlayableTicks = orre_xd_resume_clock_ticks();
    const uint32_t differences = orre_xd_field_differences(&_fieldExpectation, actual);
    NSMutableArray<NSString *> *fields = [NSMutableArray array];
    NSArray<NSString *> *labels = @[@"地点", @"座標", @"向き", @"手持ち・HP", @"持ち物", @"進行フラグ", @"乱数", @"所持金"];
    for (NSUInteger i = 0; i < labels.count; ++i)
        if (differences & (1u << i)) [fields addObject:labels[i]];
    NSString *result = differences ? [@"不一致 " stringByAppendingString:[fields componentsJoinedByString:@"・"]] : @"すべて一致";
    [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ　読込後（枠%lu）　%@ ／ %@",
        (unsigned long)_requestedLoadSlot, fieldObservation(*actual), result]];
    [bootLog() recordResumeResult:[NSString stringWithFormat:@"枠 %lu　%@ ／ 保存時 [%@] ／ 読込後 [%@]",
        (unsigned long)_requestedLoadSlot, result, fieldObservation(_fieldExpectation), fieldObservation(*actual)]
        timing:[self resumeTimingAt:_resumePlayableAt playable:YES]];
    [self fieldRestoreStatus:differences ? ORRE_FIELD_INVALID : ORRE_FIELD_RESTORED];
}

- (void)fieldRestoreStatus:(uint32_t)status {
    if (!_fieldLoad || _resumeAttempt.exchange(ResumeAttempt::inactive) == ResumeAttempt::inactive) return;
    if (status == ORRE_FIELD_NEW_GAME) {
        _fieldLoad = nil;
        [bootLog() recordResumeResult:@"あたらしくはじめるの確認で保存枠の読込を取り消し" timing:nil];
        [self finishResumePresentation];
        return;
    }
    NSString *message = status == ORRE_FIELD_RESTORED
        ? [NSString stringWithFormat:@"その場セーブ　読込完了　枠 %lu・地点 %u", (unsigned long)_requestedLoadSlot, _fieldLoad.floorID]
        : @"その場セーブ　保存時との一致を確認できませんでした。起動報告を確認してください。";
    _fieldLoad = nil;
    if (!_resumePlayableAt)
        [bootLog() recordResumeResult:@"読込失敗（操作できる地点での照合に未到達）"
            timing:[self resumeTimingAt:NSProcessInfo.processInfo.systemUptime playable:NO]];
    [bootLog() recordGameplayCheckpoint:message];
    [self finishResumePresentation];
    if (status != ORRE_FIELD_RESTORED) dispatch_async(dispatch_get_main_queue(), ^{
        [self fieldNotice:@"読込を確認できませんでした" message:message];
    });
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

- (void)shareLog {
    UIBarButtonItem *button = self.navigationItem.rightBarButtonItem;
    button.enabled = NO;
    __weak OrreRetailController *weakSelf = self;
    void (^share)(void) = ^{
        button.enabled = YES;
        OrreRetailController *controller = weakSelf;
        if (!controller.view.window || controller.presentedViewController) return;
        [controller updateJapaneseReport];
        [bootLog() recordPhase:[controller touchReport]];
        shareReport(controller, button, ^(BOOL sharing) {
            OrreRetailController *active = weakSelf;
            if (!active) return;
            active->_sharingReport = sharing;
            [active updateInputActivity];
        });
    };
    OrreXdJapaneseSession *session = [self japaneseSession];
    if (session) [session finishDialogueDimensions:share];
    else share();
}

- (void)reportBackground:(NSNotification *)notification {
    (void)notification;
    [self updateJapaneseReport];
    [_controls setInputActive:NO];
    [bootLog() recordPhase:[self touchReport]];
    _wasBackgrounded = YES;
    if (!_inBackground.exchange(true)) _backgroundGeneration.fetch_add(1);
    if (_resumeLoading.load()) @synchronized (self) {
        _resumePauseNs = orre_host_monotonic_ns(NULL);
    }
    _lastShownFrameNs = 0;
    if (_observingAudioSession && _audioSessionActive) {
        NSError *error = nil;
        _audioSessionActive = NO;
        [AVAudioSession.sharedInstance setActive:NO
            withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&error];
        [self publishRetailAudioSession:@"アプリがバックグラウンドへ移行" error:error];
    }
    if (!_finished) [bootLog() finishWithState:@"中断"];
}

- (unsigned)frameLifecycle {
    return _backgroundGeneration.load();
}

- (void)reportForeground:(NSNotification *)notification {
    (void)notification;
    if (_inBackground.exchange(false)) {
        _backgroundGeneration.fetch_add(1);
        _foregroundAudioNs.store(orre_host_monotonic_ns(NULL));
    }
    if (_resumeLoading.load()) @synchronized (self) {
        if (_resumePauseNs) {
            const uint64_t paused = orre_host_monotonic_ns(NULL) - _resumePauseNs;
            _resumeAuto.advanced_ns += paused;
            if (_resumeAuto.attempts) _resumeAuto.pressed_ns += paused;
            _resumePauseNs = 0;
        }
    }
    if (!_finished) [bootLog() finishWithState:@"実行中"];
}

- (void)recordProgressAt:(NSUInteger)seconds {
    if (_finished) return;
    const uint64_t frame = _uiFrameID.load();
    const NSTimeInterval age = NSProcessInfo.processInfo.systemUptime - _lastUIPresentedAt;
    const BOOL advancing = !_wasBackgrounded && _firstFrame && frame > _lastCheckpointFrame && age <= 2.0;
    _lastCheckpointFrame = frame;
    _missedAdvanceCheckpoint |= !advancing;
    NSString *video = [NSString stringWithFormat:
        @"%@・%@（映像出力 %u回、画素取得 %u回、直近の描画 %u回、UIKit F%llu）",
        _firstFrame ? @"UIKitへ初回画面を反映済み" : @"初回画面待ち",
        advancing ? @"映像の更新を確認" : @"連続更新は未確認",
        _videoCallbacks.load(), _rgbaReads.load(), _lastRenderDraws.load(), (unsigned long long)frame];
    const BOOL continuouslyAdvancing = !_missedAdvanceCheckpoint;
    [bootLog() recordProgressAt:seconds video:video continuouslyAdvancing:continuouslyAdvancing];
    if (seconds == 90) {
        [bootLog() recordPhase:continuouslyAdvancing ? @"90秒までの全計測時点で原作の映像更新を確認しました。" :
            @"90秒の計測時刻に到達しました。原作の連続動作は未確認です。"];
        self.navigationItem.rightBarButtonItem.style = UIBarButtonItemStyleDone;
    }
}

- (void)publishRetailAudioSession:(NSString *)reason error:(NSError *)error {
    [self recordAudioRoute:reason error:error refreshRoute:YES];
}

- (void)recordAudioRoute:(NSString *)reason error:(NSError *)error refreshRoute:(BOOL)refreshRoute {
    AVAudioSession *session = AVAudioSession.sharedInstance;
    NSMutableArray<NSString *> *types = [NSMutableArray array];
    for (AVAudioSessionPortDescription *port in session.currentRoute.outputs)
        [types addObject:port.portType];
    const double rate = session.sampleRate;
    const uint32_t sampleRate = rate >= 1 && rate <= UINT32_MAX ? (uint32_t)std::lround(rate) : 0;
    const BOOL playable = _audioSessionActive && !_audioSessionInterrupted && !_audioServicesUnavailable && types.count != 0;
    const unsigned output = [types containsObject:AVAudioSessionPortBluetoothA2DP] ? ORRE_AUDIO_ROUTE_A2DP :
        [types containsObject:AVAudioSessionPortBuiltInSpeaker] ? ORRE_AUDIO_ROUTE_SPEAKER : ORRE_AUDIO_ROUTE_OTHER;
    if (refreshRoute) _secondaryAudio = session.secondaryAudioShouldBeSilencedHint;
    BOOL prioritizeOthers = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioPrioritizeOthersSetting];
    orre_ai_apple_set_output_muted(_resumeLoading.load() || (prioritizeOthers && _secondaryAudio));
    if (refreshRoute)
        _audioPublishedGeneration = orre_ai_apple_session_changed(sampleRate, playable, output,
                                                                 session.outputLatency, session.IOBufferDuration);
    NSString *category = session.category;
    if ([category isEqualToString:AVAudioSessionCategorySoloAmbient]) category = @"soloAmbient";
    else if ([category isEqualToString:AVAudioSessionCategoryPlayback]) category = @"playback";
    else if ([category isEqualToString:AVAudioSessionCategoryAmbient]) category = @"ambient";
    BOOL playInSilentMode = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioInSilentModeSetting];
    [bootLog() recordPhase:[NSString stringWithFormat:
        @"音声経路｜%@ 出力 %@ %uHz 再生許可%d 世代%u セッションエラー%ld カテゴリ %@ マナーモードでも音を出す %@ ほかのアプリの音を優先 %@ ほかのアプリの音 %@ ／ iOS出力遅延 %.1fms・I/O周期 %.1fms",
        reason, types.count ? [types componentsJoinedByString:@"＋"] : @"なし",
        sampleRate, playable != NO, _audioPublishedGeneration, (long)error.code, category, playInSilentMode ? @"オン" : @"オフ",
        prioritizeOthers ? @"オン" : @"オフ", _secondaryAudio ? @"あり" : @"なし",
        session.outputLatency * 1000, session.IOBufferDuration * 1000]];
}

- (void)activateRetailAudioSession:(NSString *)reason configure:(BOOL)configure {
    AVAudioSession *session = AVAudioSession.sharedInstance;
    NSError *error = nil;
    const BOOL playInSilentMode = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioInSilentModeSetting];
    const BOOL configured = (!configure && !_audioNeedsConfiguration) || orre_configure_audio_category(playInSilentMode,
        [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioPrioritizeOthersSetting], &error);
    _audioNeedsConfiguration = !configured;
    _audioSessionActive = configured && [session setActive:YES error:&error];
    if (_audioSessionActive) _audioSessionInterrupted = NO;
    [self publishRetailAudioSession:reason error:error];
}

- (void)resumeRetailAudioSessionIfNeeded {
    // A foreground transition can arrive without a matching interruption-ended notification.
    if (_observingAudioSession && !_audioSessionActive && !_audioServicesUnavailable &&
        UIApplication.sharedApplication.applicationState == UIApplicationStateActive)
        [self activateRetailAudioSession:@"アプリ復帰" configure:NO];
}

- (void)handleRetailAudioSessionNotification:(NSNotification *)notification {
    // Session callbacks may arrive on a framework thread during setActive:. Serialize on main without waiting.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!self->_observingAudioSession) return;
        NSDictionary *values = notification.userInfo;
        NSString *name = notification.name;
        if ([name isEqualToString:AVAudioSessionSilenceSecondaryAudioHintNotification]) {
            NSNumber *type = values[AVAudioSessionSilenceSecondaryAudioHintTypeKey];
            BOOL secondary = type ? type.unsignedIntegerValue == AVAudioSessionSilenceSecondaryAudioHintTypeBegin :
                AVAudioSession.sharedInstance.secondaryAudioShouldBeSilencedHint;
            if (secondary != self->_secondaryAudio) {
                self->_secondaryAudio = secondary;
                [self recordAudioRoute:@"ほかのアプリの音の変化" error:nil refreshRoute:NO];
            }
        } else if ([name isEqualToString:AVAudioSessionInterruptionNotification]) {
            NSNumber *type = values[AVAudioSessionInterruptionTypeKey];
            if (!type) return;
            const NSUInteger interruption = type.unsignedIntegerValue;
            if (interruption != AVAudioSessionInterruptionTypeBegan &&
                interruption != AVAudioSessionInterruptionTypeEnded) return;
            self->_audioSessionInterrupted = interruption == AVAudioSessionInterruptionTypeBegan;
            self->_audioSessionActive = NO;
            if (self->_audioSessionInterrupted) {
                [self publishRetailAudioSession:@"割り込み開始" error:nil];
                return;
            }
            // Game audio has no independent Play action. Resume while foregrounded after the interruption ends.
            if (!self->_audioServicesUnavailable && UIApplication.sharedApplication.applicationState == UIApplicationStateActive)
                [self activateRetailAudioSession:@"割り込み終了・再開" configure:NO];
            else
                [self publishRetailAudioSession:@"割り込み終了・前面復帰まで待機" error:nil];
        } else if ([name isEqualToString:AVAudioSessionMediaServicesWereLostNotification]) {
            self->_audioServicesUnavailable = YES;
            self->_audioSessionActive = NO;
            [self publishRetailAudioSession:@"メディアサービス停止" error:nil];
        } else if ([name isEqualToString:AVAudioSessionMediaServicesWereResetNotification]) {
            self->_audioServicesUnavailable = NO;
            if (!self->_audioSessionInterrupted && UIApplication.sharedApplication.applicationState == UIApplicationStateActive) {
                [self activateRetailAudioSession:@"メディアサービス復帰" configure:YES];
            } else {
                // A server reset drops category configuration even when activation is deferred.
                self->_audioSessionActive = NO;
                self->_audioNeedsConfiguration = YES;
                [self publishRetailAudioSession:@"メディアサービス復帰・再開まで待機" error:nil];
            }
        } else {
            const NSUInteger reason = [values[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue];
            NSString *description = [NSString stringWithFormat:@"出力先変更（理由%lu）", (unsigned long)reason];
            const BOOL deviceChanged = reason == AVAudioSessionRouteChangeReasonNewDeviceAvailable ||
                reason == AVAudioSessionRouteChangeReasonOldDeviceUnavailable;
            if (deviceChanged && !self->_audioSessionActive && !self->_audioSessionInterrupted &&
                !self->_audioServicesUnavailable && UIApplication.sharedApplication.applicationState == UIApplicationStateActive)
                [self activateRetailAudioSession:description configure:NO];
            else
                [self publishRetailAudioSession:description error:nil];
        }
    });
}

- (void)startRetailAudioSession {
    _observingAudioSession = YES;
    NSNotificationCenter *events = NSNotificationCenter.defaultCenter;
    for (NSString *name in @[AVAudioSessionRouteChangeNotification, AVAudioSessionInterruptionNotification,
         AVAudioSessionMediaServicesWereLostNotification, AVAudioSessionMediaServicesWereResetNotification,
         AVAudioSessionSilenceSecondaryAudioHintNotification]) {
        [events addObserver:self selector:@selector(handleRetailAudioSessionNotification:)
                       name:name object:nil];
    }
    [self activateRetailAudioSession:@"起動" configure:YES];
}

- (void)stopRetailAudioSession {
    _observingAudioSession = NO;
    NSNotificationCenter *events = NSNotificationCenter.defaultCenter;
    AVAudioSession *session = AVAudioSession.sharedInstance;
    for (NSString *name in @[AVAudioSessionRouteChangeNotification, AVAudioSessionInterruptionNotification,
         AVAudioSessionMediaServicesWereLostNotification, AVAudioSessionMediaServicesWereResetNotification,
         AVAudioSessionSilenceSecondaryAudioHintNotification])
        [events removeObserver:self name:name object:nil];
    if (_audioSessionActive) [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:NULL];
    _audioSessionActive = NO;
    orre_ai_apple_set_output_muted(0);
    orre_ai_apple_session_changed(0, 0, ORRE_AUDIO_ROUTE_OTHER, 0, 0);
}

- (void)viewDidAppear:(BOOL)animated {
    if (_colosseum && !_started) orre_gc6e01_boot_trace("起動画面を表示。入力と映像を準備");
    [super viewDidAppear:animated];
    [self startPresentation];
    _inputVisible = YES;
    if (_started) {
        [self updateInputActivity];
        return;
    }
    _started = YES;
    _touchPad = orre_touch_pad_open();
    if (!_touchPad) {
        if (_colosseum) {
            orre_gc6e01_boot_trace("入力の初期化に失敗");
            orre_gc6e01_set_boot_trace(nullptr);
            OrreFinishColosseumBootJournal();
        }
        _finished = YES;
        _status.text = @"ゲーム入力を初期化できません。";
        return;
    }
    _controls.input = _touchPad;
    _inputStartNs = orre_host_monotonic_ns(NULL);
    [self updateInputActivity];
    _framePending.store(false);
    _videoCallbacks.store(0);
    _rgbaReads.store(0);
    _lastRenderDraws.store(0);
    _uiFrames.store(0);
    _uiFrameID.store(0);
    _captureIndex = 0;
    _startTime = NSProcessInfo.processInfo.systemUptime;
    _nextVideoSummary = _startTime + 1.0;
    NSBundle *bundle = NSBundle.mainBundle;
    NSString *oldPhase = bootLog().text ? nil : legacyPhase();
    if (_colosseum) orre_gc6e01_boot_trace("通常の起動報告ヘッダーを保存");
    if (![bootLog() beginWithVersion:[bundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"]
                              build:[bundle objectForInfoDictionaryKey:@"CFBundleVersion"]
                               pins:[bundle objectForInfoDictionaryKey:@"OrreRuntimePins"] ?: @"未記録"
                        macCoverage:[bundle objectForInfoDictionaryKey:@"OrreMacCoverage"] ?: @"未記録"]) {
        _finished = YES;
        [self updateInputActivity];
        _status.text = @"起動報告を保存できません。端末の空き容量を確認してください。";
        if (_colosseum) {
            orre_gc6e01_boot_trace("通常の起動報告のヘッダーを保存できず終了");
            orre_gc6e01_set_boot_trace(nullptr);
            OrreFinishColosseumBootJournal();
        }
        return;
    }
    if (_colosseum) orre_gc6e01_boot_trace("通常のヘッダー保存済み。初回の段階を記録");
    if (oldPhase) [bootLog() recordPhase:[@"旧版の最終記録　" stringByAppendingString:oldPhase]];
    [bootLog() recordStartupStage:_status.text];
    [self recordMemoryAt:@"原作起動前" kind:OrreBootMemoryLaunch];
    [bootLog() recordPhase:@"映像経路 GX→FIFO→Metal→EFB→XFB→VI→UIKit。原作画面の提示はUIImageViewを使用します。"];
    [bootLog() recordPhase:@"GXBeginはAPI呼出数、primitiveはFIFO命令数、頂点・indexは要素数、GX描画はバッチ数、Metal描画はエンコーダー呼出数です。"];
    if (_diagnostics) [bootLog() recordPhase:_colosseum ? @"GC6E01 診断モードON。タッチ操作を使います。" :
        @"診断モードON。「警告を進める」か画面をタップするとAボタンを送ります。"];
    if (_requestedLoadSlot) {
        [bootLog() recordResumeResult:@"読込中（復元後の照合待ち）" timing:nil];
        _resumeAuto.advanced_ns = orre_host_monotonic_ns(NULL);
        [self expireResume];
    }
    if (_colosseum) orre_gc6e01_boot_trace("iOS音声セッションの設定を開始");
    [self startRetailAudioSession];
    if (_colosseum) orre_gc6e01_boot_trace("音声設定から復帰。通知とゲームスレッドを準備");
    self.navigationItem.hidesBackButton = YES;
    self.navigationController.interactivePopGestureRecognizer.enabled = NO;
    __weak OrreRetailController *weakSelf = self;
    // 端末が通知した経路状態を記録する。起動中に外部へ疎通確認を送らない。
    _networkAtBoot = nw_path_monitor_create();
    if (_networkAtBoot) {
        nw_path_monitor_set_queue(_networkAtBoot, dispatch_get_main_queue());
        nw_path_monitor_set_update_handler(_networkAtBoot, ^(nw_path_t path) {
            OrreRetailController *controller = weakSelf;
            if (!controller || !controller->_networkAtBoot) return;
            nw_path_status_t status = nw_path_get_status(path);
            NSString *label = status == nw_path_status_satisfied ? @"利用可能" :
                status == nw_path_status_unsatisfied ? @"利用不可" : @"接続要求時に確認";
            [bootLog() recordGameplayCheckpoint:[@"起動時の端末通信経路　" stringByAppendingString:label]];
            nw_path_monitor_cancel(controller->_networkAtBoot);
            controller->_networkAtBoot = nil;
        });
        nw_path_monitor_start(_networkAtBoot);
    }
    _periodicWriter = dispatch_queue_create("orre.report.periodic",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
    _periodicSlot = dispatch_semaphore_create(1);
    _lastPeriodicSecond.store(0);
    _missedPeriodicSamples.store(0);
    _reportHeartbeat = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, _periodicWriter);
    __block unsigned lastReportedSecond = 0;
    __block unsigned previousStage = 0;
    __block unsigned lastReportedBackground = _backgroundGeneration.load();
    __block BOOL producerStalled = NO;
    _minimumDmaRate = -1;
    dispatch_source_set_timer(_reportHeartbeat, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),
                              NSEC_PER_SEC, NSEC_PER_SEC / 10);
    dispatch_source_set_event_handler(_reportHeartbeat, ^{
        OrreRetailController *controller = weakSelf;
        if (!controller) return;
        const unsigned now = (unsigned)(NSProcessInfo.processInfo.systemUptime - controller->_startTime);
        const unsigned producer = controller->_lastPeriodicSecond.load();
        const BOOL stalled = now > producer + 5;
        uint64_t stageMs = 0;
        const unsigned stage = controller->_diagnostics ? orre_sms_gx_active_stage(&stageMs) : 0;
        const BOOL background = controller->_inBackground.load();
        const unsigned backgroundGeneration = controller->_backgroundGeneration.load();
        const BOOL crossedBackground = background || backgroundGeneration != lastReportedBackground;
        if (controller->_diagnostics && !crossedBackground && (stageMs >= 1000 || stalled) &&
            (!producerStalled || stage != previousStage)) {
            NSString *operation = !stage ? @"FIFO外" : stage <= std::size(renderStages) ? renderStages[stage - 1] : @"不明";
            NSString *detail = [NSString stringWithFormat:
                @"停止診断｜%u秒 処理 %@ 継続 %llums ／ 前回の計測 %u秒 ／ 映像通知 %llu ／ UIKit反映 %llu",
                now, operation, static_cast<unsigned long long>(stageMs), producer,
                static_cast<unsigned long long>(controller->_videoCallbacks.load()),
                static_cast<unsigned long long>(controller->_uiFrames.load())];
            if (controller->_colosseum) orre_gc6e01_boot_trace(detail.UTF8String);
            [bootLog() recordPhase:detail];
            [controller recordMemoryAt:@"描画停止中" kind:OrreBootMemoryPeriodic];
        }
        previousStage = stage;
        producerStalled = stalled || stageMs >= 1000;
        if (lastReportedSecond && now - lastReportedSecond < 5) return;
        if (lastReportedSecond && now - lastReportedSecond > 8)
            [bootLog() recordPhase:[NSString stringWithFormat:
                @"毎秒計測の中断｜独立記録の間隔 %u秒 ／ 最終計測 %u秒 ／ %@",
                now - lastReportedSecond, producer, crossedBackground ? @"バックグラウンドを含む" : @"フォアグラウンド"]];
        lastReportedSecond = now;
        lastReportedBackground = backgroundGeneration;
        [controller updateJapaneseReport];
        [bootLog() recordHeartbeat:[NSString stringWithFormat:
            @"映像通知 %llu回 ／ UIKit反映 %llu回 ／ 最終計測 %u秒 ／ 保存待ちで省略 %u件%@ ／ %@",
            (unsigned long long)controller->_videoCallbacks.load(), (unsigned long long)controller->_uiFrames.load(),
            producer, controller->_missedPeriodicSamples.load(), now > producer + 5 ? @" ／ 計測入力の更新なし" : @"",
            [controller touchReport]]];
    });
    dispatch_activate(_reportHeartbeat);
    OrreScheduleBootProgress(dispatch_get_main_queue(), ^(NSUInteger seconds) { [weakSelf recordProgressAt:seconds]; });
    NSNotificationCenter *events = NSNotificationCenter.defaultCenter;
    [events addObserver:self selector:@selector(inputResigned:) name:UIApplicationWillResignActiveNotification object:nil];
    [events addObserver:self selector:@selector(inputResumed:) name:UIApplicationDidBecomeActiveNotification object:nil];
    [events addObserver:self selector:@selector(reportBackground:) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [events addObserver:self selector:@selector(reportForeground:) name:UIApplicationWillEnterForegroundNotification object:nil];

    NSThread *game = [[NSThread alloc] initWithBlock:^{
        @autoreleasepool {
            if (self->_colosseum) {
                orre_gc6e01_boot_trace("ゲームスレッドに到達");
                [bootLog() recordStartupStage:@"GC6E01 コロシアムの起動入口。ディスクを照合中。"];
                OrreRetailPad controls{self->_touchPad, orre_apple_pad_backend()};
                const OrrePadBackend pad{&controls, readRetailPad, motorRetailPad, nullptr, latchRetailPad};
                const OrreGc6e01RetailHost host{(__bridge void *)self, startRenderer, stopRenderer,
                                                presentFrame, reportColosseumStage, &pad, reportColosseumCallFailure};
                BOOL completed = NO;
                NSString *result = prepareColosseumBoot(self->_store, &host, &completed);
                controls.physical.dispose(controls.physical.context);
                orre_gc6e01_boot_trace(completed ? "原作が終了" : "起動処理が停止。通常報告に理由を記録");
                orre_gc6e01_set_boot_trace(nullptr);
                OrreFinishColosseumBootJournal();
                [bootLog() recordPhase:result];
                [self finishRetailWithMessage:result completed:completed];
                return;
            }
            NSError *error = nil;
            __attribute__((objc_precise_lifetime)) OrreRetailDisc *disc = [[OrreRetailDisc alloc] initWithStore:self->_store error:&error];
            NSString *message = error.localizedDescription;
            NSError *sourceError = nil;
            NSDictionary *source = [self->_store inspectLanguageSource:&sourceError];
            [bootLog() recordPhase:OrreJapaneseSourceStatus(source,sourceError)];
            NSError *officialError = nil;
            NSDictionary *official = [self->_store inspectOfficialXdSource:&officialError];
            [bootLog() recordPhase:OrreOfficialXdSourceStatus(official,officialError)];
            BOOL requested = [NSUserDefaults.standardUserDefaults boolForKey:@"OrreXdJapaneseRequested"];
            if (disc) {
                const OrreDiscRevision revision = disc.revision;
                self->_fieldDisc = revision;
                if (self->_requestedLoadSlot) {
                    NSError *slotError = nil;
                    self->_fieldLoad = OrreXdFieldSlotRead(self->_store.root, self->_requestedLoadSlot,
                        &revision, self->_fieldBuild, &slotError);
                    if (self->_fieldLoad) {
                        self->_fieldExpectation = self->_fieldLoad.observation;
                        [bootLog() recordPhase:[NSString stringWithFormat:@"その場セーブ　保存時（読込対象 枠%lu）　%@",
                            (unsigned long)self->_requestedLoadSlot, fieldObservation(self->_fieldExpectation)]];
                    }
                    else if (self->_resumeAttempt.exchange(ResumeAttempt::inactive) == ResumeAttempt::waiting) {
                        NSString *reason = slotError.localizedDescription;
                        [bootLog() recordResumeResult:@"読込拒否（保存枠の照合に失敗）" timing:nil];
                        [self finishResumePresentation];
                        [bootLog() recordGameplayCheckpoint:[@"その場セーブ　読込拒否　" stringByAppendingString:reason ?: @""]];
                        dispatch_async(dispatch_get_main_queue(), ^{ [self fieldNotice:@"読込できませんでした" message:reason]; });
                    }
                }
                OrreXdTextPackStore *packs = [[OrreXdTextPackStore alloc] initWithRoot:self->_store.root];
                NSError *packError = nil;
                OrreXdTextPack *pack = [packs activeForRevision:&revision error:&packError];
                NSString *packStatus = pack ? [NSString stringWithFormat:@"検証成功 版 %@ ／ %lu件",
                    pack.version, (unsigned long)pack.entryCount] : packError.localizedDescription ?: @"未取り込み";
                [bootLog() recordGameplayCheckpoint:[@"XD日本語パック " stringByAppendingString:packStatus]];
                const BOOL officialReady = official && !officialError && disc.title == OrreRetailTitleXD;
                const BOOL packReady = pack && source && !sourceError;
                OrreXdJapaneseSession *locale = requested && (officialReady || packReady)
                    ? [[OrreXdJapaneseSession alloc] initWithPack:pack source:(packReady ? source : nil)
                            official:(officialReady ? official : nil)
                             runtime:(officialReady ? [self->_store runtimeForGameID:@"GXXE01" error:NULL] : nil)
                             diagnostics:self->_diagnostics] : nil;
                if (![locale officialSummaryWithIDs:NO])
                    [bootLog() recordOfficialJapaneseSummary:!requested ? @"GXXJ01 正式文｜表示設定オフ" :
                        officialReady ? @"GXXJ01 正式文｜素材リーダーを開けませんでした" : @"GXXJ01 正式文｜素材未確認"];
                if (locale) {
                    @synchronized (self) { self->_japanese = locale; }
                    [self updateJapaneseReport];
                }
                NSString *display = locale.core ? @"ゲーム内表示 日本語・英語（項目別）" :
                    requested && pack && locale ? @"ゲーム内表示 英語（GC6J01の字形を読み込めません）" :
                    requested && !pack ? @"ゲーム内表示 英語（日本語パック未読み込み）" :
                    OrreJapaneseDisplayStatus(requested,source,sourceError);
                [bootLog() recordGameplayCheckpoint:display];
                OrreRetailPad controls{_touchPad, orre_apple_pad_backend()};
                const OrrePadBackend pad{&controls, readRetailPad, motorRetailPad, nullptr, latchRetailPad};
                const OrreXdFieldSave saves{(__bridge void *)self, fieldBoundary, fieldCaptured,
                    fieldRestore, fieldExpected, fieldRestoreStatus, fieldVerified, fieldProgress, fieldAutomatic};
                const OrreXdBootHost host{(__bridge void *)self, startRenderer, stopRenderer, presentFrame, reportPhase,
                    reportDiagnostic, _diagnostics, takeWarningTap, 1, &pad, reportCallFailure, locale.core, &saves,
                    frameLifecycle, resumeFast};
                char detail[512] = {};
                _originalStage.store(0, std::memory_order_relaxed);
                _lastMetalWaitStage = ~0u;
                orre_sms_gx_set_wait_checkpoint(recordMetalWait, (__bridge void *)self);
                _resumeHostReady = NSProcessInfo.processInfo.systemUptime;
                @synchronized (self) {
                    _resumeFast.store(_resumeLoading.load() && _fieldLoad && !_resumeAuto.manual);
                }
                int completed = orre_xd_boot_retail(disc.reader, &host, detail, sizeof detail);
                if (_fieldLoad) [self fieldRestoreStatus:ORRE_FIELD_INVALID];
                orre_sms_gx_set_wait_checkpoint(nullptr, nullptr);
                controls.physical.dispose(controls.physical.context);
                [self updateJapaneseReport];
                if (completed) message = @"原作が終了しました。";
                else {
                    [bootLog() recordPhase:@"原作の起動処理が失敗しました。"];
                    if (detail[0]) message = [NSString stringWithUTF8String:detail];
                }
            } else {
                if (_resumeAttempt.exchange(ResumeAttempt::inactive) == ResumeAttempt::waiting)
                    [bootLog() recordResumeResult:@"読込失敗（ディスクを確認できません）" timing:nil];
                [self finishResumePresentation];
                [bootLog() recordPhase:@"取り込み済みディスクの確認に失敗しました。"];
            }
            [self finishRetailWithMessage:message completed:disc && [message isEqualToString:@"原作が終了しました。"]];
        }
    }];
    game.name = @"Orre original";
    game.qualityOfService = NSQualityOfServiceUserInitiated;
    game.stackSize = 2 * 1024 * 1024;
    if (_colosseum) orre_gc6e01_boot_trace("ゲームスレッドを開始");
    [game start];
}

- (void)finishRetailWithMessage:(NSString *)message completed:(BOOL)completed {
    [bootLog() finishWithState:completed ? @"正常終了" : @"起動失敗"];
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_finished = YES;
        dispatch_source_cancel(self->_reportHeartbeat);
        self->_reportHeartbeat = nil;
        [self stopRetailAudioSession];
        [self updateInputActivity];
        self->_status.text = message ?: @"原作の起動に失敗しました。";
        void (^finishReport)(void) = ^{
            [self updateJapaneseReport];
            self.navigationItem.hidesBackButton = NO;
            self.navigationController.interactivePopGestureRecognizer.enabled = YES;
        };
        OrreXdJapaneseSession *session = [self japaneseSession];
        if (session) [session finishDialogueDimensions:finishReport];
        else finishReport();
    });
}

- (void)viewWillDisappear:(BOOL)animated {
    [super viewWillDisappear:animated];
    _presentationEnabled.store(false);
    [_presentationClock invalidate];
    _presentationClock = nil;
    _pendingImage = nil;
    _lastShownFrameNs = 0;
    _framePending.store(false);
    _inputVisible = NO;
    [self updateInputActivity];
}

- (void)recordMetalWait:(const char *)function {
    const unsigned stage = _originalStage.load(std::memory_order_relaxed);
    if (stage == _lastMetalWaitStage) return;
    _lastMetalWaitStage = stage;
    @autoreleasepool {
        NSString *thread = NSThread.currentThread.name;
        [bootLog() recordMetalWaitAtStage:stage thread:thread.length ? thread : @"名称なし"
                                function:[NSString stringWithUTF8String:function]];
    }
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
        @"ストリーム音声のサンプル転送を要求", @"ストリーム音声のサンプル転送の呼出しから戻った",
        @"タイトル画面の処理を開始", @"タイトルメニューの入力処理へ移行",
        @"はじめから用のゲーム状態を作成", @"つづきからの保存地点への移動を要求",
        @"主人公の移動入力を処理する段階に到達",
        @"原作のカード読込みをローカルファイルから完了",
        @"原作のカード書込みをローカルファイルに反映（部分書込みを含む）"};
    static_assert(sizeof(steps) / sizeof(steps[0]) == ORRE_XD_STARTUP_LAST - ORRE_XD_STARTUP_FIRST + 1);
    NSString *message = phase >= ORRE_XD_STARTUP_FIRST
        ? [NSString stringWithFormat:@"起動 %u　%@", (unsigned)phase, steps[phase - ORRE_XD_STARTUP_FIRST]]
        : phases[phase];
    const auto step = (unsigned)phase;
    _originalStage.store(step, std::memory_order_relaxed);
    if (_fieldLoad && step == 153 && !_resumeLogoAt) {
        _resumeLogoAt = NSProcessInfo.processInfo.systemUptime;
        _resumeLogoTicks = orre_xd_resume_clock_ticks();
        [self fieldAutomatic:ORRE_RESUME_PROGRESS stage:ORRE_RESUME_LOGO];
    }
    if (step == ORRE_XD_PLAYER_UPDATE && _resumeAttempt.load() == ResumeAttempt::copied)
        [self fieldAutomatic:ORRE_RESUME_PROGRESS stage:ORRE_RESUME_VERIFY];
    if (step == 165) {
        _warningFinished.store(true);
        dispatch_async(dispatch_get_main_queue(), ^{ [self showFieldMenuButton]; });
    }
    const bool audio = (step >= 168 && step <= ORRE_XD_AUDIO_SAMPLE_READY) ||
        (step >= ORRE_XD_AUDIO_BGM && step <= ORRE_XD_AUDIO_STREAM) ||
        (step >= ORRE_XD_AUDIO_AI_INIT && step <= ORRE_XD_AUDIO_STREAM_TRANSFER_DONE);
    if (audio) {
        [bootLog() recordAudioStage:message];
        return;
    }
    if (step >= ORRE_XD_TITLE) {
        [bootLog() recordGameplayCheckpoint:message];
        if (step == ORRE_XD_NEW_GAME || step == ORRE_XD_CONTINUE) {
            [self recordMemoryAt:message kind:OrreBootMemoryTransition];
            if (_diagnostics) {
                const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
                _transitionDiagnosticsUntil = now + 30.0;
                _lowestTransitionPcmCoverage = 1.0;
                if (now > _nextVideoSummary + 1.0) {
                    // タイトルで長く待った場合は、移行前の集計区間をここで区切る。
                    OrreAudioMetrics previous{};
                    orre_ai_take_metrics(&previous);
                    OrreXdRenderSummary priorVideo{};
                    orre_sms_gx_diagnostics_take(nullptr, &priorVideo);
                    _nextVideoSummary = now + 1.0;
                }
            }
        }
        if (step == ORRE_XD_PLAYER_UPDATE)
            [self recordMemoryAt:message kind:OrreBootMemoryGameplay];
        return;
    }
    [bootLog() recordStartupStage:message];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!self->_resumeLoading.load() && !self->_resumeHelpVisible) self->_status.text = message;
    });
}

- (void)recordVideoSummary:(const OrreVideoFrame *)frame {
    const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    if (now < _nextVideoSummary) return;
    _nextVideoSummary = now + 1.0;
    OrreXdRenderSummary s{};
    if (!orre_sms_gx_diagnostics_take(frame->yuyv, &s)) return;
    if (dispatch_semaphore_wait(_periodicSlot, DISPATCH_TIME_NOW)) {
        _missedPeriodicSamples.fetch_add(1);
        return;
    }
    const unsigned sampleSecond = (unsigned)(now - _startTime);
    _lastPeriodicSecond.store(sampleSecond);
    NSMutableArray<NSString *> *summaries = [NSMutableArray arrayWithCapacity:4];
    NSString *lowestTiming = nil;
    NSString *latestAudio = nil;
    NSString *latestTiming = nil;
    const auto v = [&](OrreXdRenderEvent event) { return static_cast<unsigned long long>(s.events[event]); };
    const auto serial = [](uint64_t value) { return static_cast<unsigned long long>(value); };
    const double batches = s.events[ORRE_PRIMITIVE] ? double(s.draws) / s.events[ORRE_PRIMITIVE] : 0;
    const double encodes = s.draws ? double(s.events[ORRE_METAL_DRAW]) / s.draws : 0;
    [summaries addObject:[NSString stringWithFormat:
        @"映像診断｜コピーF%llu–%llu 採取F%llu VI=F%llu retrace=%u UIKit=F%llu/%u回｜"
         "GXBegin=%llu FIFO記録=%lluB 再生=%lluB リスト API=%llu FIFO=%llu 拒否=%llu キャッシュ=%llu "
         "未知opcode=%llu 途中終了=%llu｜primitive=%llu 頂点=%llu/%llu index=%llu 空=%llu 座標なし=%llu｜"
         "GXバッチ=%u 最小%u 最大%u バッチ/primitive=%.2f Metal呼出/バッチ=%.2f｜"
         "Metal encode=%llu S%llu–%llu commit=%llu/S%llu complete=%llu/S%llu F%llu–%llu 描画%llu error=%llu/S%llu "
         "拒否 program=%llu link=%llu cull=%llu target=%llu pipeline=%llu viewport/scissor=%llu vertex=%llu index=%llu drawable=%llu｜"
         "TEV書込 %u 現段数 %u 設定hash=%08x テクスチャ読込指示 %u "
         "未変換 %u 最終物理=%08x アップロード %u｜EFB 色画素 %u/%u｜"
         "XFBコピー %ux%u RGBA8 色画素 %u/%u 採取先=%08x 最終コピー先=%08x 宛先不明 %u｜"
         "VI表示先=%08x %ux%u ストライド%u 黒指定=%d XFB登録=%d 色画素 %u/%u",
        serial(s.frame_from), serial(s.frame_through), serial(s.sampled_frame), serial(s.displayed_frame), frame->retrace,
        serial(_uiFrameID.load()), _uiFrames.load(),
        v(ORRE_GX_BEGIN), v(ORRE_FIFO_RECORDED_BYTES), v(ORRE_FIFO_PLAYED_BYTES), v(ORRE_LIST_API), v(ORRE_LIST_FIFO),
        v(ORRE_LIST_REJECT), v(ORRE_LIST_CACHED_RUN), v(ORRE_FIFO_UNKNOWN), v(ORRE_FIFO_TRUNCATED),
        v(ORRE_PRIMITIVE), v(ORRE_VERTICES_KEPT), v(ORRE_VERTICES_INPUT), v(ORRE_PRIMITIVE_INDICES),
        v(ORRE_PRIMITIVE_EMPTY), v(ORRE_PRIMITIVE_NO_POSITION),
        s.draws, s.min_draws, s.max_draws, batches, encodes,
        v(ORRE_METAL_DRAW), serial(s.first_draw_serial), serial(s.last_draw_serial), v(ORRE_METAL_COMMIT),
        serial(s.last_committed_serial), v(ORRE_METAL_COMPLETE), serial(s.last_completed_serial),
        serial(s.completed_draw_from_frame), serial(s.completed_draw_through_frame), serial(s.completed_draws),
        v(ORRE_METAL_ERROR), serial(s.last_error_serial), v(ORRE_METAL_NO_PROGRAM), v(ORRE_METAL_LINK), v(ORRE_METAL_CULL),
        v(ORRE_METAL_TARGET), v(ORRE_METAL_PIPELINE), v(ORRE_METAL_SCISSOR), v(ORRE_METAL_VERTEX), v(ORRE_METAL_INDEX), v(ORRE_METAL_PRESENT),
        s.tev_writes, s.tev_stages, s.tev_state_hash, s.texture_loads,
        s.texture_unmapped, s.last_texture_physical, s.texture_uploads, s.efb.nonblack, s.efb.total,
        s.width, s.height, s.copied_xfb.nonblack, s.copied_xfb.total, s.sampled_xfb, s.last_xfb,
        s.copies_without_destination, frame->xfb_guest, frame->width, frame->height, frame->stride,
        frame->black, s.displayed_xfb_exists, s.displayed_xfb.nonblack, s.displayed_xfb.total]];
    const auto renderMS = [&](OrreRenderStage stage) { return double(s.time_ns[stage]) / 1e6; };
    if (s.events[ORRE_FIFO_PLAYED_BYTES])
        [summaries addObject:[NSString stringWithFormat:
            @"GP FIFO内訳｜命令・バッチ準備 %.1fms ／ 頂点 %.1fms ／ TEV設定 %.1fms ／ テクスチャ %.1fms"
             " ／ Metal命令発行 %.1fms ／ GPU待ち %.1fms ／ 音声期限の処理 %.1fms"
             " ／ シェーダー %.1fms ／ パイプライン %.1fms ／ 同期トークン %llu→%llu待ち",
            renderMS(ORRE_RENDER_FIFO), renderMS(ORRE_RENDER_VERTEX), renderMS(ORRE_RENDER_TEV),
            renderMS(ORRE_RENDER_TEXTURE), renderMS(ORRE_RENDER_METAL), renderMS(ORRE_RENDER_WAIT), renderMS(ORRE_RENDER_AUDIO),
            renderMS(ORRE_RENDER_SHADER), renderMS(ORRE_RENDER_PIPELINE), v(ORRE_FIFO_SYNC_TOKENS), v(ORRE_FIFO_SYNC_WAITS)]];
    if (s.events[ORRE_DRAW_TEXTURED]) {
        [summaries addObject:[NSString stringWithFormat:
            @"描画入力｜テクスチャ使用バッチ %llu 色書込無効 %llu｜テクスチャ参照 %llu 標本α全0 %llu 標本RGB全0 %llu "
             "EFB由来 %llu 代替 %llu｜直近 %ux%u format=%u 標本 %u RGB非0 %u α非0 %u｜"
             "blend=%06x z=%06x alpha=%06x scissor=%06x/%06x TEV順=%06x",
            v(ORRE_DRAW_TEXTURED), v(ORRE_DRAW_COLOR_MASKED), v(ORRE_TEXTURE_BOUND), v(ORRE_TEXTURE_TRANSPARENT),
            v(ORRE_TEXTURE_BLACK), v(ORRE_TEXTURE_FROM_EFB), v(ORRE_TEXTURE_FALLBACK), s.last_texture_width,
            s.last_texture_height, s.last_texture_format, s.texture_pixels.sampled, s.texture_pixels.nonblack,
            s.texture_pixels.nonzero_alpha, s.textured_blend, s.textured_depth, s.textured_alpha_test,
            s.textured_scissor_tl, s.textured_scissor_br, s.textured_tev_order]];
    }
    OrreAudioMetrics audio{};
    NSString *audioDepth = nil;
    if (orre_ai_take_metrics(&audio)) {
        _maximumBgmLateMs = MAX(_maximumBgmLateMs, audio.bgm_max_late_ms);
        const double rms = audio.samples ? std::sqrt(double(audio.squares) / audio.samples) / 32768.0 : 0;
        const double nonzero = audio.samples ? 100.0 * audio.nonzero / audio.samples : 0;
        NSString *conversion = audio.output_path == ORRE_AUDIO_OUTPUT_CONVERTED ? @"稼働" :
            audio.output_path == ORRE_AUDIO_OUTPUT_DIRECT ? @"32kHz直送" : @"未準備";
        latestAudio = [NSString stringWithFormat:
            @"音声計測｜sample=%llu RMS=%.6f peak=%.6f 非ゼロ=%.2f%% queue running=%d 待機=%u 返却=%u エラー=%u"
             " アプリ側バッファー全返却=%u 廃棄フレーム=%u DMA時刻の再設定=%u"
             "｜混合ピーク=%llu 範囲超過=%llu 制限=%u/%uブロック 最終クリップ=%llu DMA上限値=%llu"
             "｜入力=%uHz キュー=%uHz 変換=%@ 出力sample=%llu 上限値 +%llu/-%llu 再構築=%u セッション世代=%u OSStatus=%d"
             "｜キュー破棄 %.2fms 準備 %.2fms 開始 %.2fms",
            serial(audio.samples), rms, double(audio.peak) / 32768.0, nonzero,
            audio.running, audio.queued, audio.returned, audio.failures,
            audio.drained, audio.dropped_frames, audio.dma_rebases,
            serial(audio.mix_peak), serial(audio.mix_overrange_samples), audio.mix_limited_blocks, audio.mix_blocks,
            serial(audio.mix_clipped_samples), serial(audio.dma_rail_samples),
            static_cast<unsigned>(ORRE_AI_RATE), audio.device_rate, conversion, serial(audio.output_samples),
            serial(audio.output_rail_positive), serial(audio.output_rail_negative),
            audio.queue_rebuilds, audio.session_generation, audio.queue_status,
            double(audio.route_dispose_ns) / 1e6, double(audio.queue_prepare_ns) / 1e6,
            double(audio.queue_start_ns) / 1e6];
        if (audio.mix_level_samples) {
            latestAudio = [latestAudio stringByAppendingFormat:
                @"｜制限前後 RMS %.6f→%.6f peak %.6f→%.6f",
                std::sqrt(audio.mix_input_squares / audio.mix_level_samples) / 32768.0,
                std::sqrt(audio.mix_output_squares / audio.mix_level_samples) / 32768.0,
                double(audio.mix_peak) / 32768.0, double(audio.mix_output_peak) / 32768.0];
        }
        if (audio.target_buffers && (audio.minimum_buffers >= 0 || audio.resume_count))
            audioDepth = [NSString stringWithFormat:
                @"%u秒時点｜目標 %u ／ 実測最少 %@ ／ 最新 %u ／ 境界通過 %u（通常の返却を含む） ／ 再充填完了 %u ／ 補充無音 %u",
                sampleSecond, audio.target_buffers, audio.minimum_buffers < 0 ? @"—" :
                    [NSString stringWithFormat:@"%d", audio.minimum_buffers], audio.queued,
                audio.low_events, audio.recoveries, audio.silence_buffers];
        if (audioDepth) {
            NSMutableString *byOutput = [audioDepth mutableCopy];
            NSString *const labels[] = {@"その他", @"スピーカー", @"Bluetooth A2DP"};
            for (unsigned output = 0; output < ORRE_AUDIO_ROUTE_COUNT; ++output) {
                const OrreAudioSilence &silence = audio.route_silence[output];
                [byOutput appendFormat:@"\n%@ 補充無音 %u", labels[output], silence.count];
                if (silence.count && silence.first_ns >= _inputStartNs)
                    [byOutput appendFormat:@"（初回 %.3f秒、最終 %.3f秒）",
                        double(silence.first_ns - _inputStartNs) / 1e9, double(silence.last_ns - _inputStartNs) / 1e9];
                const OrreAudioDelay &delay = audio.route_delay[output];
                if (!delay.generation) continue;
                [byOutput appendFormat:@"\n音声遅延｜%@ 世代%u 目標%u個 ／ アプリ保持推定 %.1fms",
                    labels[output], delay.generation, delay.target, delay.app_us / 1000.0];
                if (delay.timing_available)
                    [byOutput appendFormat:@" ／ iOS出力 %.1fms・I/O周期 %.1fms ／ 合計推定 %.1fms",
                        delay.output_us / 1000.0, delay.io_us / 1000.0,
                        (delay.app_us + delay.output_us + delay.io_us) / 1000.0];
                else [byOutput appendString:@" ／ iOS出力とI/O周期は未計測"];
                if (output == ORRE_AUDIO_ROUTE_A2DP)
                    [byOutput appendFormat:@" ／ 目標割れ（20ms持続または補充無音）%u ／ 自動増加 不足 %u・無音 %u ／ 自動減少 %u",
                        delay.target_misses, delay.raised_for_miss, delay.raised_for_silence, delay.lowered];
            }
            for (unsigned i = 0; i < audio.resume_count; ++i) {
                const OrreAudioResume &resume = audio.resume[i];
                NSString *status = resume.status == ORRE_AUDIO_RESUME_TRIMMED ? @"整理済み" :
                    resume.status == ORRE_AUDIO_RESUME_WATCHING ? @"観測中" : @"整理なし";
                [byOutput appendFormat:@"\nBluetooth復帰｜世代%u %@ ／ 保持推定 %.1f→%.1fms ／ 廃棄 %.1fms ／ 経過 %.2f秒",
                    resume.generation, status, resume.before_us / 1000.0, resume.after_us / 1000.0,
                    resume.discarded_us / 1000.0, resume.elapsed_us / 1e6];
            }
            if (audio.resume_omitted)
                [byOutput appendFormat:@"\nBluetooth復帰｜記録上限を超えた古い世代 %u件", audio.resume_omitted];
            audioDepth = byOutput;
        }
        const double sourceRate = audio.window_ticks ? audio.dma_frames * 40500000.0 / audio.window_ticks : 0;
        const double convertedRatio = audio.queue_input_frames ?
            double(audio.output_samples / 2) / audio.queue_input_frames : 0;
        NSString *reason = audio.bgm_wait_checks && audio.bgm_max_late_ms >= 25.0 ? @"BGM両chの補充待ち" :
            audio.running && (audio.dma_rebases || (sourceRate > 0 && sourceRate < 31000)) ? @"原作DMA供給遅れ" :
            audio.refill_silence || audio.drained ? @"出力キュー枯渇" :
            audio.pcm_ring_overflows ? @"出力待ちPCMが上限" :
            audio.window_target_crossings && !audio.window_shallow_returns ? @"目標深さの通過のみ" : @"期限超過・枯渇の所見なし";
        latestAudio = [latestAudio stringByAppendingFormat:
            @"\n音声原因｜%@%@ ／ BGM消費 %u/半分%u標本・補充期限超過 %.1fms（実行最大 %.1fms） ／ DMA %.0ff/s ／ 出力変換 %.6f 対 基準 %.6f、補正 %+dppm ／ 出力返却 %lluf、無音補充 %lluf、回復まで %.1fms ／ PCM待ち %u/32、満杯 %u ／ 巻戻し0",
            reason, audio.queue_metrics_deferred ? @"（出力集計保留）" : @"",
            audio.bgm_position_samples, audio.bgm_half_samples, audio.bgm_max_late_ms, _maximumBgmLateMs, sourceRate,
            convertedRatio, double(audio.device_rate) / ORRE_AI_RATE, audio.output_clock_ppm,
            serial(audio.queue_played_frames), serial(audio.queue_padding_frames), double(audio.queue_starved_ns) / 1e6,
            audio.pcm_ring_depth, audio.pcm_ring_overflows];
        if (audio.output_clock_limit_ppm && !audio.queue_metrics_deferred) {
            const double dmaPpm = sourceRate > 0 ? 1e6 * (ORRE_AI_RATE / sourceRate - 1) : 0;
            const BOOL limited = abs(audio.output_clock_ppm) == audio.output_clock_limit_ppm;
            const BOOL noPressure = !audio.window_shallow_returns && !audio.drained && !audio.refill_silence &&
                !audio.dropped_frames && !audio.pcm_ring_overflows && !audio.window_target_crossings;
            latestAudio = [latestAudio stringByAppendingFormat:
                @"\n音声時計｜DMA %.0ff/s・32kHz基準の必要伸長 %+.0fppm ／ 待機・PCM滞留の偏差 %+.2f個 ／ 補正 %+dppm（上限 ±%d、%@） ／ %@",
                sourceRate, dmaPpm, audio.output_clock_error_millibuffers / 1000.0, audio.output_clock_ppm,
                audio.output_clock_limit_ppm, limited ? @"到達" : @"範囲内",
                noPressure ? @"この区間は不足・廃棄なし" : @"待機低下・枯渇・廃棄のいずれかあり"];
        }
        [summaries addObject:latestAudio];
        if (audio.window_ticks) {
            const auto ms = [](uint64_t ticks) { return double(ticks) / 40500.0; };
            const double dmaRate = audio.dma_dispatches * 40500000.0 / double(audio.window_ticks);
            if (audio.dma_active && audio.window_ticks >= 40500000 / 2 &&
                (_minimumDmaRate < 0 || dmaRate < _minimumDmaRate))
                _minimumDmaRate = dmaRate;
            const double pcmCoverage = double(audio.dma_frames) * 40500000.0 / (ORRE_AI_RATE * double(audio.window_ticks));
            NSString *timing = [NSString stringWithFormat:
                @"負荷計測｜区間 %.1fms DMA %u回/%lluフレーム 供給 %.1f%% 時刻再設定 %u"
                 "｜最大遅れ %.2fms 最大間隔 %.2fms｜PCM送信 %.2fms 原作DMA通知 %.2fms"
                 " 描画前更新 %.2fms GP FIFO再生 %.2fms DVD読込 %.2fms VI提示 %.2fms"
                 "｜DMA %.1f回/秒 最小 %.1f回/秒%@",
                ms(audio.window_ticks), audio.dma_dispatches, serial(audio.dma_frames), 100.0 * pcmCoverage, audio.dma_rebases,
                ms(audio.dma_max_late_ticks), ms(audio.dma_max_gap_ticks), ms(audio.dma_submit_ticks), ms(audio.dma_callback_ticks),
                ms(audio.work.ticks[ORRE_WORK_RENDER_PRE_UPDATE]), ms(audio.work.ticks[ORRE_WORK_FIFO_REPLAY]),
                ms(audio.work.ticks[ORRE_WORK_DVD_READ]),
                ms(audio.work.ticks[ORRE_WORK_VIDEO_PRESENT]), dmaRate, _minimumDmaRate,
                audio.window_ticks >= UINT64_C(14) * 40500000 ? @" ／ 14秒以上の計測間隔" : @""];
            latestTiming = timing;
            if (now < _transitionDiagnosticsUntil && audio.dma_active && pcmCoverage < _lowestTransitionPcmCoverage) {
                _lowestTransitionPcmCoverage = pcmCoverage;
                lowestTiming = timing;
            } else {
                [summaries addObject:timing];
            }
        }
    }
    const uint64_t measuredAt = orre_host_monotonic_ns(nullptr);
    const uint64_t bootNs = _inputStartNs;
    const auto sinceBoot = [bootNs](uint64_t ns) {
        return ns >= bootNs ? double(ns - bootNs) / 1e9 : 0.0;
    };
    const double audioEnd = sinceBoot(measuredAt);
    const double audioWindow = double(audio.window_ticks) / 40500000.0;
    const double audioStart = MAX(0.0, audioEnd - audioWindow);
    NSString *audioWindowSummary = nil;
    NSMutableArray<NSDictionary *> *trace = [NSMutableArray arrayWithCapacity:audio.trace_count];
    if (audio.window_ticks && _diagnostics) {
        const auto ms = [](uint64_t ticks) { return double(ticks) / 40500.0; };
        NSString *voices = audio.voice_samples ? [NSString stringWithFormat:
            @"%u–%u（音楽系%u–%u・効果音系%u–%u）", audio.voices_min, audio.voices_max,
            audio.music_min, audio.music_max, audio.effects_min, audio.effects_max]
            : @"未計測";
        audioWindowSummary = [NSString stringWithFormat:
            @"FIFO %.1fms ／ DMA %u（最大間隔 %.1fms） ／ DSPボイス %@ ／ DVD %.1fms"
             " ／ ARAM %u回 %.1fms ／ ARQ通知 %u回 最大待ち %.1fms ／ 待機 %u/%u%@"
             " ／ 描画ms 命令%.1f 頂点%.1f TEV%.1f 素材%.1f Metal%.1f 待ち%.1f"
             " ／ 合成%u 不足%u 未更新PCM%u ／ 効果音 要求%u 失敗%u 再生%u 停止%u",
            ms(audio.work.ticks[ORRE_WORK_FIFO_REPLAY]), audio.dma_dispatches, ms(audio.dma_max_gap_ticks),
            voices, ms(audio.work.ticks[ORRE_WORK_DVD_READ]), audio.work.aram_copies,
            ms(audio.work.ticks[ORRE_WORK_ARAM_COPY]), audio.work.arq_completions,
            ms(audio.work.max_arq_delay_ticks), audio.queued, audio.target_buffers,
            audioWindow > 2.0 ? @" ／ 2秒超の計測区間（中断等を含む）" : @"",
            renderMS(ORRE_RENDER_FIFO), renderMS(ORRE_RENDER_VERTEX), renderMS(ORRE_RENDER_TEV),
            renderMS(ORRE_RENDER_TEXTURE), renderMS(ORRE_RENDER_METAL), renderMS(ORRE_RENDER_WAIT),
            audio.synth_callbacks, audio.dma_synth_missed, audio.dma_stale,
            audio.fx_requested, audio.fx_failed, audio.fx_played, audio.fx_stopped];
        NSArray<NSString *> *routes = @[@"その他", @"スピーカー", @"Bluetooth A2DP"];
        for (unsigned i = 0; i < audio.trace_count; ++i) {
            const OrreAudioTraceEvent &event = audio.trace[i];
            NSString *name;
            BOOL includeWindows = YES;
            if (event.kind == ORRE_AUDIO_TRACE_MOVE) {
                name = [NSString stringWithFormat:@"技ID %u 演出 %u 開始", event.value, event.detail];
            } else if (event.kind == ORRE_AUDIO_TRACE_SILENCE) {
                name = [NSString stringWithFormat:@"%@ 補充無音 %uバッファー",
                    routes[event.value < routes.count ? event.value : ORRE_AUDIO_ROUTE_OTHER], event.detail];
            } else if (event.kind == ORRE_AUDIO_TRACE_DMA) {
                NSString *const phases[] = {@"FIFO・描画待ち", @"DVD", @"VI", @"描画準備", @"ARAM", @"効果音の読込"};
                static_assert(std::size(phases) == ORRE_WORK_COUNT);
                NSMutableArray<NSString *> *work = [NSMutableArray array];
                for (unsigned k = 0; k < ORRE_WORK_COUNT; ++k)
                    if (event.value & (1u << k)) [work addObject:phases[k]];
                NSString *reason = event.flags & ORRE_AUDIO_SYNTH_DSP_PENDING ? @"DSP完了待ち" :
                    event.flags & ORRE_AUDIO_SYNTH_ACTIVE ? @"合成コールバック実行中" : @"保留理由なし";
                name = [NSString stringWithFormat:
                    @"DMA 合成%@ ／ PCM %@ ／ %@ ／ 原作スレッド %08X ／ 処理 %@ ／ 通知待ち %u件",
                    event.flags & ORRE_AUDIO_DMA_NO_SYNTH ? @"なし" : @"あり",
                    event.flags & ORRE_AUDIO_DMA_STALE ? @"未更新・フェード" : @"通常",
                    reason, event.thread, work.count ? [work componentsJoinedByString:@"・"] : @"分類なし", event.detail];
                includeWindows = NO;
            } else {
                NSString *const phases[] = {@"要求", @"確保", @"確保失敗", @"再生", @"停止"};
                NSString *const reasons[] = {@"不明", @"効果音表に未登録", @"MusyXの声部開始失敗", @"音源を開けない", @"原作が失敗を返した"};
                NSString *detail = event.kind == ORRE_AUDIO_TRACE_FX_FAILED
                    ? reasons[MIN(event.detail, 4u)]
                    : event.kind == ORRE_AUDIO_TRACE_FX_REQUEST ? @"" : [NSString stringWithFormat:@"VID %u", event.detail];
                name = [NSString stringWithFormat:@"技ID %u 演出 %u 音ID %u 効果ID %u %@ %@",
                    event.move, event.sequence, event.sound, event.value,
                    phases[event.kind - ORRE_AUDIO_TRACE_FX_REQUEST], detail];
                includeWindows = NO;
            }
            [trace addObject:@{@"first":@(sinceBoot(event.first_ns)), @"last":@(sinceBoot(event.last_ns)),
                @"label":name, @"includeWindows":@(includeWindows)}];
        }
    }
    const unsigned displayed = _uiFrames.load();
    const unsigned deliveredFrames = displayed - _previousDisplayedFrames;
    const double frameWindow = _previousDisplaySample ? now - _previousDisplaySample : now - _startTime;
    const double gameFPS = frameWindow > 0 ? s.frames / frameWindow : 0;
    const double displayFPS = frameWindow > 0 ? deliveredFrames / frameWindow : 0;
    const OrreRuntime *runtime = orre_runtime_current();
    const double gameRetraces = runtime ? runtime->xd_frame.game_retraces : _previousGameRetraces;
    const double gameTimeRate = frameWindow > 0 ? (gameRetraces - _previousGameRetraces) / (frameWindow * (60000.0 / 1001)) : 0;
    const unsigned consoleStep = runtime ? runtime->xd_frame.console_step : 0;
    _previousGameRetraces = gameRetraces;
    _previousDisplayedFrames = displayed;
    _previousDisplaySample = now;
    const double maxGap = double(_maxFrameIntervalNs.exchange(0)) / 1e6;
    [self sampleQualityFor:frameWindow frames:deliveredFrames gap:maxGap
        fifo:double(audio.work.ticks[ORRE_WORK_FIFO_REPLAY]) / 40500.0
        vi:double(audio.work.ticks[ORRE_WORK_VIDEO_PRESENT]) / 40500.0 render:&s low:audio.window_target_crossings];
    const uint64_t touchNs = _maxInputDisplayNs.exchange(0);
    NSString *touchTiming = touchNs ? [NSString stringWithFormat:@"%.0fms", double(touchNs) / 1e6] : @"—";
    [summaries addObject:[NSString stringWithFormat:
        @"フレーム計測｜原作 %.1f/s（XFBコピー） ／ 表示 %.1f/s ／ 最大表示間隔 %.1fms ／ タッチ→更新画面の最大推定 %@ ／ ゲーム時計 %.1f%% ／ 原作ロック間隔 %uリトレース",
        gameFPS, displayFPS, maxGap, touchTiming, 100.0 * gameTimeRate, consoleStep]];
    NSString *sample = [NSString stringWithFormat:
        @"%u秒｜映像 F%llu 描画 %llu ／ FIFO %.1fms ／ コピー設定の分割省略 %llu ／ 音声DMA %u ／ 待機 %u/%u ／ 境界通過 %u 回復 %u ／ fps %.0f/%.0f 間隔 %.0fms 入力 %@ ／ ゲーム時計 %.0f%% ロック %uリトレース ／ GPU待ち %.0fms commit %llu 同期 %llu→%llu ／ ストリーム消費（通常の半分を含む）最大%u標本 更新前の残り %u/%u回 最大%u標本(%.1fms) BGM補充待ち %u回 超過最大 %.1fms ／ MusyX %u/%u 不足%u フェード%u ／ PCM跳び %u(境界%u) 制限 %u/%u",
        sampleSecond, serial(s.displayed_frame), v(ORRE_METAL_DRAW),
        double(audio.work.ticks[ORRE_WORK_FIFO_REPLAY]) / 40500.0, v(ORRE_COPY_SETUP_NO_FLUSH), audio.dma_dispatches,
        audio.queued, audio.target_buffers, audio.low_events, audio.recoveries, gameFPS, displayFPS, maxGap, touchTiming,
        100.0 * gameTimeRate, consoleStep, renderMS(ORRE_RENDER_WAIT), v(ORRE_METAL_COMMIT), v(ORRE_FIFO_SYNC_TOKENS), v(ORRE_FIFO_SYNC_WAITS),
        audio.stream_max_gap, audio.stream_short_checks, audio.stream_checks, audio.stream_max_short, audio.stream_max_short_ms,
        audio.bgm_wait_checks, audio.bgm_max_late_ms,
        audio.synth_callbacks, audio.dma_dispatches, audio.dma_synth_missed, audio.dma_stale,
        audio.pcm_jumps, audio.pcm_boundary_jumps,
        audio.mix_limited_blocks, audio.mix_blocks];
    const uint64_t resumed = _foregroundAudioNs.load();
    const uint64_t monotonicNow = orre_host_monotonic_ns(NULL);
    if (resumed && monotonicNow >= resumed && monotonicNow - resumed <= 15 * NSEC_PER_SEC) {
        auto since = [resumed](uint64_t tick) -> NSString * {
            return tick >= resumed ? [NSString stringWithFormat:@"+%.3fs", double(tick - resumed) / 1e9] : @"—";
        };
        sample = [sample stringByAppendingFormat:@" ／ 復帰後 %@ キュー稼働 %d PCM登録 %@ 再生開始 %@ 補充開始 %@ 充填中 %u",
            since(monotonicNow), audio.running, since(audio.queue_first_pcm_ns),
            since(audio.queue_play_ns), since(audio.refill_first_ns), audio.refilling];
    }
    if (_diagnostics && audio.target_buffers) {
        NSString *minimum = audio.window_minimum_buffers >= 0 ?
            [NSString stringWithFormat:@"%d", audio.window_minimum_buffers] : @"—";
        sample = [sample stringByAppendingFormat:
            @" ／ キュー世代%u 再構築%u PCM投入%u 最大間隔%.1fms 返却%u 最少%@ 境界通過+%u 補充域%u 全返却%u 補充無音%u",
            audio.session_generation, audio.queue_rebuilds, audio.pcm_enqueued,
            double(audio.pcm_enqueue_max_gap_ns) / 1e6, audio.returned, minimum, audio.window_target_crossings,
            audio.window_shallow_returns, audio.drained, audio.refill_silence];
        for (unsigned route = 0; route < ORRE_AUDIO_ROUTE_COUNT; ++route) {
            const OrreAudioDelay &delay = audio.route_delay[route];
            if (!delay.generation || delay.generation != audio.session_generation) continue;
            sample = [sample stringByAppendingFormat:@" ／ アプリ保持 %.1fms", delay.app_us / 1000.0];
            if (route == ORRE_AUDIO_ROUTE_A2DP)
                sample = [sample stringByAppendingFormat:@" BT目標割れ累計%u 増加累計%llu 減少累計%u",
                    delay.target_misses, serial((uint64_t)delay.raised_for_miss + delay.raised_for_silence), delay.lowered];
            break;
        }
    }
    if (_requestedLoadSlot) {
        NSString *load = _resumePlayableAt ? [NSString stringWithFormat:@"枠復元後 +%.1fs", MAX(0, now - _resumePlayableAt)] :
            _resumeLoading.load() ? @"枠復元中" : @"枠未復元";
        sample = [sample stringByAppendingFormat:@" ／ %@", load];
    }
    const unsigned droppedAudioEvents = audio.trace_dropped;
    dispatch_semaphore_t slot = _periodicSlot;
    dispatch_async(_periodicWriter, ^{
        [self recordMemoryAt:@"定期" kind:OrreBootMemoryPeriodic];
        if (audio.mix_jump_count || audio.mix_jump_omitted) {
            NSMutableArray<NSString *> *jumps = [NSMutableArray arrayWithCapacity:audio.mix_jump_count];
            for (unsigned i = 0; i < audio.mix_jump_count; ++i)
                [jumps addObject:mixJumpRow(audio.mix_jumps[i], bootNs)];
            [bootLog() recordMixJumps:jumps omitted:audio.mix_jump_omitted];
        }
        if (audioWindowSummary)
            [bootLog() recordAudioWindowFrom:audioStart to:audioEnd summary:audioWindowSummary
                                      events:trace dropped:droppedAudioEvents];
        [bootLog() recordPeriodicSample:sample audioDepth:audioDepth];
        [bootLog() recordVideoSummaries:summaries audio:latestAudio timing:latestTiming];
        if (lowestTiming) [bootLog() recordTimingSummary:lowestTiming];
        dispatch_semaphore_signal(slot);
    });
}

- (void)captureFrame:(const OrreVideoFrame *)frame image:(CGImageRef)image reason:(NSString *)reason {
    if ([self japaneseSession].core) return;
    const NSTimeInterval elapsed = NSProcessInfo.processInfo.systemUptime - _startTime;
    if (_captureIndex >= std::size(OrreBootReportSeconds) || elapsed < OrreBootReportSeconds[_captureIndex]) return;
    // 中断から戻ったときは、経過済みの枠に現在の画面を遡って入れない。
    while (_captureIndex + 1 < std::size(OrreBootReportSeconds) && elapsed >= OrreBootReportSeconds[_captureIndex + 1])
        [bootLog() recordFrameAt:OrreBootReportSeconds[_captureIndex++] summary:@"取得時点に映像通知なし" jpeg:nil];
    NSData *jpeg = image ? OrreBootReportThumbnail(image) : nil;
    [bootLog() recordFrameAt:OrreBootReportSeconds[_captureIndex++] summary:[NSString stringWithFormat:
        @"F%llu / retrace %u / XFB %08x / %@", (unsigned long long)orre_sms_gx_displayed_frame(frame->yuyv),
        frame->retrace, frame->xfb_guest, jpeg ? @"画素採取" : (reason ?: @"縮小画像の生成に失敗")] jpeg:jpeg];
}

- (void)startPresentation {
    if (_presentationClock) return;
    OrrePresentationTick *target = [OrrePresentationTick new];
    target.controller = self;
    _presentationClock = [CADisplayLink displayLinkWithTarget:target selector:@selector(tick:)];
    _presentationClock.preferredFramesPerSecond = 30;
    _presentationEnabled.store(true);
    [_presentationClock addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)showPendingFrame {
    if (!_pendingImage) return;
    _screen.image = _pendingImage;
    _pendingImage = nil;
    CGImageRef frameImage = _screen.image.CGImage;
    if (frameImage) {
        const CGSize xfb = CGSizeMake(CGImageGetWidth(frameImage), CGImageGetHeight(frameImage));
        const CGSize viewport = _screen.bounds.size;
        UIScreen *deviceScreen = _screen.window.screen;
        const CGFloat scale = deviceScreen.scale * MIN(viewport.width / xfb.width, viewport.height / xfb.height);
        const CGSize output = CGSizeMake(round(xfb.width * scale), round(xfb.height * scale));
        if (output.width > 0 && output.height > 0 &&
            (!CGSizeEqualToSize(xfb, _qualityOutputSize) || !CGSizeEqualToSize(output, _qualityPanelSize))) {
            _qualityOutputSize = xfb;
            _qualityPanelSize = output;
            const CGSize device = deviceScreen.nativeBounds.size;
            [bootLog() recordPhase:[NSString stringWithFormat:
                @"画質試作｜XFB %.0f×%.0f ／ iPhone内の実表示 %.0f×%.0f画素（パネル %.0f×%.0f） ／ UIKit拡大 %@・縮小 %@",
                xfb.width, xfb.height, output.width, output.height, device.width, device.height,
                [_screen.layer.magnificationFilter isEqualToString:kCAFilterNearest] ? @"最近傍" : @"線形",
                [_screen.layer.minificationFilter isEqualToString:kCAFilterNearest] ? @"最近傍" : @"線形"]];
        }
    }
    const uint64_t now = orre_host_monotonic_ns(nullptr);
    // UI state has one writer. The game thread drains these samples for the boot report.
    if (_lastShownFrameNs) {
        const uint64_t gap = now - _lastShownFrameNs;
        uint64_t high = _maxFrameIntervalNs.load();
        while (gap > high && !_maxFrameIntervalNs.compare_exchange_weak(high, gap)) {}
    }
    _lastShownFrameNs = now;
    if (_pendingInputAt && now >= _pendingInputAt) {
        const uint64_t latency = now - _pendingInputAt;
        uint64_t high = _maxInputDisplayNs.load();
        while (latency > high && !_maxInputDisplayNs.compare_exchange_weak(high, latency)) {}
    }
    _uiFrameID.store(_pendingFrameID);
    _uiFrames.fetch_add(1);
    _lastUIPresentedAt = NSProcessInfo.processInfo.systemUptime;
    if (!_firstFrame) {
        _firstFrame = YES;
        NSString *message = _colosseum ? @"GC6E01 原作の初回画面をUIKitに表示しました。" :
                                          @"原作の初回画面を受信しました。";
        if (_colosseum) orre_gc6e01_boot_trace(message.UTF8String);
        if (!_resumeHelpVisible) _status.text = message;
        [bootLog() recordPhase:message];
    }
    _framePending.store(false);
}

- (void)presentFrame:(const OrreVideoFrame *)frame {
    _videoCallbacks.fetch_add(1, std::memory_order_relaxed);
    @autoreleasepool {
        [self recordVideoSummary:frame];
        if (_resumeLoading.load()) return;
        if (frame->black || !frame->yuyv) {
            if (_asyncXfbId) {
                orre_sms_gx_cancel_xfb();
                _asyncXfbId = 0;
            }
            [self captureFrame:frame image:nullptr reason:frame->black ? @"VIによる黒指定" : @"XFB未選択"];
            if (!_initialBlack && !_selectedXfb) {
                _initialBlack = YES;
                [bootLog() recordPhase:@"最初の映像出力は黒画面の状態です。"];
            }
            return;
        }
        if (!_presentationEnabled.load()) return;
        const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
        [self updateAutomaticQuality:now];
        uint64_t frameID = orre_sms_gx_displayed_frame(frame->yuyv);
        if ((!_asyncXfbId && frameID && frameID == _lastSubmittedFrameID) || _framePending.exchange(true)) return;
        if (!_selectedXfb) {
            _selectedXfb = YES;
            [bootLog() recordPhase:@"映像出力が画面バッファーを選択しました。"];
        }
        int width = 0, height = 0;
        NSMutableData *pixels = nil;
        OrreVideoFrame fetched{};
        if (_renderOptimized && !_asyncXfbDisabled && frameID) {
            const OrreVideoFrame nextFrame = *frame;
            const uint64_t nextID = frameID;
            if (_asyncXfbId && orre_sms_gx_async_xfb_ready()) {
                width = _asyncWidth;
                height = _asyncHeight;
                pixels = [NSMutableData dataWithLength:(size_t)width * height * 4];
                if (pixels && orre_sms_gx_take_xfb(pixels.mutableBytes, pixels.length)) {
                    fetched = _asyncXfbFrame;
                    frame = &fetched;
                    frameID = _asyncXfbId;
                } else {
                    pixels = nil;
                    _asyncXfbDisabled = YES;
                }
                _asyncXfbId = 0;
            } else if (_asyncXfbId && now - _asyncXfbAt > 0.15) {
                _asyncXfbDisabled = YES;
            }
            if (_asyncXfbDisabled) {
                orre_sms_gx_cancel_xfb();
                _asyncXfbId = 0;
                [bootLog() recordPhase:@"画質試作｜非同期XFBの取得を同期経路に戻した"];
            } else {
                if (!_asyncXfbId && nextID != _lastSubmittedFrameID &&
                    (!pixels || nextID != frameID) &&
                    orre_sms_gx_queue_xfb(nextFrame.yuyv, &_asyncWidth, &_asyncHeight)) {
                    _asyncXfbFrame = nextFrame;
                    _asyncXfbId = nextID;
                    _asyncXfbAt = now;
                }
                if (!pixels && _asyncXfbId) {
                    _framePending.store(false);
                    return;
                }
            }
        }
        if (!pixels && (!GXPC_ReadXFB(frame->yuyv, nullptr, &width, &height) ||
            width <= 0 || height <= 0 || width > MAX(1024, _renderQuality.efb_width) ||
            height > MAX(1024, _renderQuality.efb_height))) {
            [self captureFrame:frame image:nullptr reason:@"XFBの寸法を取得できない"];
            if (!_xfbReadFailure) {
                _xfbReadFailure = YES;
                [bootLog() recordPhase:@"画面バッファーに対応するMetalの画像を取得できませんでした。"];
            }
            _framePending.store(false);
            return;
        }
        size_t stride = (size_t)width * 4;
        const BOOL alreadyRead = pixels != nil;
        if (!pixels) pixels = [NSMutableData dataWithLength:stride * (size_t)height];
        if (!pixels || (!alreadyRead && !GXPC_ReadXFB(frame->yuyv, (uint8_t *)pixels.mutableBytes, &width, &height))) {
            [self captureFrame:frame image:nullptr reason:@"XFBの画素を読み出せない"];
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
        const bool capture = _captureIndex < std::size(OrreBootReportSeconds) &&
            NSProcessInfo.processInfo.systemUptime - _startTime >= OrreBootReportSeconds[_captureIndex];
        if (!visible && !capture) {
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
            [self captureFrame:frame image:nullptr reason:@"ゲーム画素の画像を作成できない"];
            _framePending.store(false);
            return;
        }
        [self captureFrame:frame image:image reason:nil];
        if (!visible) {
            CGImageRelease(image);
            _framePending.store(false);
            return;
        }
        const uint64_t input = orre_touch_pad_snapshot(_touchPad).delivered_input_ns;
        uint64_t inputAt = 0;
        if (input && input != _sampledInputNs) {
            _sampledInputNs = input;
            _inputFrameID = frameID;
        } else if (input && frameID > _inputFrameID && _inputFrameID != UINT64_MAX) {
            inputAt = input;
            _inputFrameID = UINT64_MAX;
        }
        _lastSubmittedFrameID = frameID;
        _submittedFrame = YES;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_presentationClock) {
                self->_pendingImage = [UIImage imageWithCGImage:image];
                self->_pendingFrameID = frameID;
                self->_pendingInputAt = inputAt;
                if (!self->_pendingImage) self->_framePending.store(false);
            } else {
                self->_framePending.store(false);
            }
            CGImageRelease(image);
        });
    }
}
@end

UIViewController *orre_create_colosseum_boot_view(OrreDiscStore *store, BOOL diagnostics) {
    if (colosseumRetailEntry()) {
        NSString *build = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"不明";
        const BOOL opened = [bootLog() beginColosseumBootJournalForBuild:build];
        if (opened) orre_gc6e01_set_boot_trace(OrreWriteColosseumBootStage);
        OrreRetailController *controller = [[OrreRetailController alloc] initWithColosseumStore:store diagnostics:diagnostics];
        if (!controller && opened) {
            orre_gc6e01_set_boot_trace(nullptr);
            OrreFinishColosseumBootJournal();
        }
        return controller;
    }
    return [[OrreColosseumBootController alloc] initWithStore:store];
}

UIViewController *orre_create_xd_retail_view(OrreDiscStore *store, BOOL diagnostics) {
    return [[OrreRetailController alloc] initWithStore:store diagnostics:diagnostics loadSlot:0];
}

UIViewController *orre_load_xd_field_slot(OrreDiscStore *store, BOOL diagnostics, NSUInteger slot) {
    return [[OrreRetailController alloc] initWithStore:store diagnostics:diagnostics loadSlot:slot];
}
