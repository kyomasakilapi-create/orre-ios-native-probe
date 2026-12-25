// UIKit/MTKView setup follows the MIT-licensed Orre iOS prototype contributors.
// See the pinned native-ios/LICENSE embedded in the built Info.plist.
#import <Foundation/Foundation.h>
#import <CoreFoundation/CoreFoundation.h>
#ifndef ORRE_PACK_SELFTEST
#import <UIKit/UIKit.h>
#import <MetalKit/MetalKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <AVFoundation/AVFoundation.h>
#import "disc_import.h"
#import "xd_disc_open.h"
#import "xd_retail_view.h"
#import "xd_field_slots.h"
#import "xd_touch_view.h"
#import "xd_text_pack.h"
#import "xd_text_pack_store.h"
#import <simd/simd.h>
#endif
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#ifndef ORRE_PACK_SELFTEST
#include "runtime_core.h"
#include "runtime_check.h"
#endif

#ifndef ORRE_PACK_SELFTEST
typedef struct { vector_float4 position, color; } ProbeVertex;
typedef struct { matrix_float4x4 mvp; vector_float4 tint; } ProbeUniforms;
#endif

static NSError *ProbeError(NSString *message) {
    return [NSError errorWithDomain:@"OrreAssetFreeProbe" code:1 userInfo:@{NSLocalizedDescriptionKey: message}];
}
static BOOL IsInteger(id value, NSInteger low, NSInteger high) {
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) return NO;
    double number = [value doubleValue];
    return isfinite(number) && number >= (double)low && number <= (double)high && floor(number) == number;
}
static BOOL IsNumber(id value, double low, double high) {
    return [value isKindOfClass:NSNumber.class] && CFGetTypeID((__bridge CFTypeRef)value) != CFBooleanGetTypeID() && isfinite([value doubleValue]) && [value doubleValue] >= low && [value doubleValue] <= high;
}
static NSDictionary *DefaultPack(void) {
    return @{ @"schema_version": @1, @"pack_id": @"fixture.asset-free", @"pack_version": @1,
              @"label": @"自作キューブ（標準）", @"cube_color": @[@1.0, @0.8, @0.4, @1.0], @"rotation_speed": @0.8 };
}
static BOOL ValidatePack(id candidate, NSError **error) {
    NSSet *keys = [NSSet setWithArray:@[@"schema_version", @"pack_id", @"pack_version", @"label", @"cube_color", @"rotation_speed"]];
    if (![candidate isKindOfClass:NSDictionary.class] || ![[NSSet setWithArray:[candidate allKeys]] isEqualToSet:keys]) {
        if (error) *error = ProbeError(@"packの項目が仕様と一致しません。"); return NO;
    }
    NSDictionary *pack = candidate;
    NSString *identifier = pack[@"pack_id"], *label = pack[@"label"];
    if (!IsInteger(pack[@"schema_version"], 1, 1) || !IsInteger(pack[@"pack_version"], 1, 1000000) ||
        ![identifier isKindOfClass:NSString.class] || identifier.length < 9 || identifier.length > 80 || ![identifier hasPrefix:@"fixture."] ||
        ![label isKindOfClass:NSString.class] || !label.length || label.length > 80 || !IsNumber(pack[@"rotation_speed"], 0.0, 3.0)) {
        if (error) *error = ProbeError(@"packの版・ID・日本語ラベル・回転速度が不正です。"); return NO;
    }
    NSCharacterSet *allowed = [NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyz0123456789.-"];
    if ([identifier rangeOfCharacterFromSet:allowed.invertedSet].location != NSNotFound) {
        if (error) *error = ProbeError(@"pack IDにはfixture.で始まる英小文字・数字・ドット・ハイフンを指定してください。"); return NO;
    }
    NSArray *color = pack[@"cube_color"];
    if (![color isKindOfClass:NSArray.class] || color.count != 4) {
        if (error) *error = ProbeError(@"cube_colorはRGBAの4要素です。"); return NO;
    }
    for (id component in color) if (!IsNumber(component, 0.0, 1.0)) {
        if (error) *error = ProbeError(@"色成分は0以上1以下の数値です。"); return NO;
    }
    return YES;
}
static NSDictionary *ReadSmallJSON(NSURL *url, NSError **error) {
    NSFileHandle *file = [NSFileHandle fileHandleForReadingFromURL:url error:error];
    if (!file) return nil;
    NSData *data = [file readDataUpToLength:65537 error:error];
    [file closeFile];
    if (!data || data.length > 65536) {
        if (error && !*error) *error = ProbeError(@"JSONは64KiB以下にしてください。"); return nil;
    }
    NSError *parseError = nil;
    id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:&parseError];
    if (!parsed) {
        if (error) *error = ProbeError(@"内容をJSONとして読めません。GitHubのWebページではなく、JSONファイル本体を保存してください。"); return nil;
    }
    if (![parsed isKindOfClass:NSDictionary.class]) {
        if (error && !*error) *error = ProbeError(@"JSONの最上位はobjectである必要があります。"); return nil;
    }
    return parsed;
}

static NSDictionary *ReadProbeSave(NSURL *url, NSError **error) {
    NSDictionary *state = ReadSmallJSON(url, error);
    NSSet *keys = [NSSet setWithArray:@[@"schema_version",@"launch_count",@"interaction_count",@"selected_pack"]];
    if (state && [[NSSet setWithArray:state.allKeys] isEqualToSet:keys] && IsInteger(state[@"schema_version"],1,1) &&
        IsInteger(state[@"launch_count"],0,1000000) && IsInteger(state[@"interaction_count"],0,1000000) &&
        ValidatePack(state[@"selected_pack"], error)) return state;
    if (error && !*error) *error = ProbeError(@"未対応または壊れたsaveを保持しました。");
    return nil;
}

static BOOL WriteProbeSave(NSURL *url, NSInteger launches, NSInteger interactions, NSDictionary *pack, NSError **error) {
    if (!ValidatePack(pack, error)) return NO;
    NSDictionary *state = @{@"schema_version":@1,@"launch_count":@(launches),@"interaction_count":@(interactions),@"selected_pack":pack};
    NSData *data = [NSJSONSerialization dataWithJSONObject:state options:NSJSONWritingPrettyPrinted error:error];
    return data && [data writeToURL:url options:NSDataWritingAtomic error:error];
}

#ifdef ORRE_PACK_SELFTEST
#define PACK_CHECK(condition, name) do { if (!(condition)) { fprintf(stderr, "FAIL: pack %s\n", name); return 1; } ++checks; } while (0)
int main(void) { @autoreleasepool {
    unsigned checks = 0; NSError *error = nil;
    NSURL *directory = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    PACK_CHECK([NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:NO attributes:nil error:&error], "temporary directory");
    NSMutableDictionary *valid = [DefaultPack() mutableCopy]; valid[@"pack_version"] = @2;
    valid[@"label"] = @"自作パック導入テスト"; valid[@"cube_color"] = @[@0.3,@0.8,@1.0,@1.0]; valid[@"rotation_speed"] = @1.2;
    NSData *json = [NSJSONSerialization dataWithJSONObject:valid options:0 error:&error];
    for (NSString *name in @[@"pack.json",@"pack.json.txt",@"pack"]) {
        NSURL *url = [directory URLByAppendingPathComponent:name]; error = nil;
        PACK_CHECK([json writeToURL:url options:NSDataWritingAtomic error:&error], "fixture write");
        NSDictionary *read = ReadSmallJSON(url,&error);
        PACK_CHECK(read && ValidatePack(read,&error) && [read isEqualToDictionary:valid], "content accepted regardless of extension");
    }
    NSMutableDictionary *bad = [valid mutableCopy]; bad[@"schema_version"] = @99;
    PACK_CHECK(!ValidatePack(bad,&error), "schema99 rejected");
    bad = [valid mutableCopy]; bad[@"schema_version"] = @YES;
    PACK_CHECK(!ValidatePack(bad,&error), "boolean schema rejected");
    bad = [valid mutableCopy]; bad[@"cube_color"] = @[@2,@0,@0,@1];
    PACK_CHECK(!ValidatePack(bad,&error), "invalid color rejected");
    bad = [valid mutableCopy]; [bad removeObjectForKey:@"pack_id"];
    PACK_CHECK(!ValidatePack(bad,&error), "missing key rejected");
    NSURL *url = [directory URLByAppendingPathComponent:@"misnamed.json"];
    for (NSData *data in @[[ @"<html>GitHub page</html>" dataUsingEncoding:NSUTF8StringEncoding], [@"{\"schema_version\":" dataUsingEncoding:NSUTF8StringEncoding], [@"[]" dataUsingEncoding:NSUTF8StringEncoding], [NSMutableData dataWithLength:65537]]) {
        error = nil; PACK_CHECK([data writeToURL:url options:NSDataWritingAtomic error:&error], "malformed fixture write");
        PACK_CHECK(ReadSmallJSON(url,&error) == nil && error != nil, "nonpack and oversized content rejected");
    }
    NSURL *save = [directory URLByAppendingPathComponent:@"probe-save.json"];
    error = nil;
    PACK_CHECK(WriteProbeSave(save, 19, 7, valid, &error), "preserve save schema");
    NSDictionary *roundtrip = ReadProbeSave(save, &error);
    PACK_CHECK([roundtrip[@"launch_count"] integerValue] == 19 && [roundtrip[@"interaction_count"] integerValue] == 7 &&
        [roundtrip[@"selected_pack"] isEqual:valid], "reopen old counters and selected pack");
    NSData *unchanged = [NSData dataWithContentsOfURL:save];
    PACK_CHECK(!WriteProbeSave(save, 20, 8, bad, &error) && [unchanged isEqual:[NSData dataWithContentsOfURL:save]],
        "failed save leaves previous data");
    NSData *invalid = [@"{\"schema_version\":2}" dataUsingEncoding:NSUTF8StringEncoding];
    PACK_CHECK([invalid writeToURL:save atomically:YES], "corrupt save fixture");
    error = nil;
    PACK_CHECK(!ReadProbeSave(save, &error) && error && [invalid isEqual:[NSData dataWithContentsOfURL:save]],
        "invalid old data is held");
    PACK_CHECK([NSFileManager.defaultManager removeItemAtURL:directory error:&error], "fixture cleanup");
    printf("PASS: native pack %u checks\n",checks); return 0;
} }
#else
static NSString *RunNativeRuntimeTest(void) {
    char message[1024]; orre_assetfree_runtime_selftest(message, sizeof(message));
    return [NSString stringWithUTF8String:message] ?: @"FAIL：結果を日本語へ変換できません。";
}

static matrix_float4x4 CubeMatrix(float angle, float aspect) {
    float cosine = cosf(angle), sine = sinf(angle);
    matrix_float4x4 rotation = { .columns = { {cosine, 0, -sine, 0}, {0, 1, 0, 0}, {sine, 0, cosine, 0}, {0, 0, 0, 1} } };
    matrix_float4x4 translation = matrix_identity_float4x4;
    translation.columns[3] = (vector_float4){0, 0, -4.5f, 1};
    float y = 1.0f / tanf(0.65f), z = 100.0f / (0.1f - 100.0f);
    matrix_float4x4 projection = { .columns = { {y/aspect, 0, 0, 0}, {0, y, 0, 0}, {0, 0, z, -1}, {0, 0, z*0.1f, 0} } };
    return simd_mul(projection, simd_mul(translation, rotation));
}

@interface ProbeController : UIViewController <MTKViewDelegate, UIDocumentPickerDelegate>
@property(nonatomic,strong) UILabel *status;
@property(nonatomic,strong) UILabel *runtimeStatus;
@property(nonatomic,strong) UILabel *saveStatus;
@property(nonatomic,strong) UILabel *packStatus;
@property(nonatomic,strong) UILabel *packFeedback;
@property(nonatomic,strong) UILabel *discStatus;
@property(nonatomic,strong) UILabel *languageSourceStatus;
@property(nonatomic,strong) UILabel *officialXdSourceStatus;
@property(nonatomic) OrreDiscRole pickedSourceRole;
@property(nonatomic,strong) UILabel *languageSourceFeedback;
@property(nonatomic,strong) UILabel *installedDiscsStatus;
@property(nonatomic,strong) UIDocumentPickerViewController *languageSourcePicker;
@property(nonatomic,strong) UILabel *xdJapaneseDisplayStatus;
@property(nonatomic,strong) UILabel *comparisonStatus;
@property(nonatomic) BOOL japaneseSourceReady;
@property(nonatomic,strong) NSArray<UIButton *> *discControls;
@property(nonatomic,strong) UIButton *retailButton;
@property(nonatomic,strong) UILabel *lastRetailStatus;
@property(nonatomic,strong) OrreDiscStore *discStore;
@property(nonatomic,strong) NSProgress *discProgress;
@property(nonatomic,strong) UILabel *xdTextPackStatus;
@property(nonatomic,strong) UIButton *xdTextPackButton;
@property(nonatomic,strong) UIDocumentPickerViewController *xdTextPackPicker;
@property(nonatomic,strong) NSProgress *xdTextPackProgress;
@property(nonatomic,strong) UIButton *runtimeButton;
@property(nonatomic,strong) UIButton *saveButton;
@property(nonatomic,strong) UIButton *packButton;
@property(nonatomic,strong) MTKView *metalView;
@property(nonatomic,strong) id<MTLCommandQueue> queue;
@property(nonatomic,strong) id<MTLRenderPipelineState> pipeline;
@property(nonatomic,strong) id<MTLDepthStencilState> depth;
@property(nonatomic,strong) id<MTLBuffer> vertices;
@property(nonatomic,strong) AVAudioPlayer *audioPlayer;
@property(nonatomic,strong) NSURL *storage;
@property(nonatomic,strong) NSDictionary *pack;
@property(nonatomic) NSInteger launchCount, interactionCount;
@property(nonatomic) BOOL storageHealthy;
@property(nonatomic) BOOL autoBootEvaluated;
@property(nonatomic) float angle;
@property(nonatomic,strong) UISwitch *renderOptimize, *autoQuality;
@property(nonatomic,strong) NSMutableArray<UISegmentedControl *> *qualityChoices;
- (BOOL)persist:(NSError **)error;
@end

static NSString *DiscRoleTitle(OrreDiscRole role) {
    switch (role) {
        case OrreDiscRuntime: return @"XD 実行用（GXXE01）";
        case OrreDiscColosseumRuntime: return @"コロシアム 実行用（GC6E01）";
        case OrreDiscColosseumComparison: return @"日本語パック 比較用（GC6E01）";
        case OrreDiscLanguageSource: return @"XD日本語の素材用ディスクを登録（GC6J01）";
        case OrreDiscXdOfficialSource: return @"XD日本語 正式版の素材（GXXJ01）";
    }
    return nil;
}

static NSDictionary<NSString *, NSNumber *> *recommendedRenderSettings(void) {
    return @{OrreRenderScaleSetting:@2, OrreRenderAnisotropySetting:@4, OrreRenderMsaaSetting:@0,
        OrreRenderOptimizeSetting:@YES, OrreRenderAutoSetting:@YES};
}

@implementation ProbeController
- (UILabel *)label:(NSString *)text stack:(UIStackView *)stack {
    UILabel *label = [UILabel new]; label.numberOfLines = 0; label.text = text;
    label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody]; [stack addArrangedSubview:label]; return label;
}
- (UIButton *)button:(NSString *)text action:(SEL)action stack:(UIStackView *)stack {
    UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem]; [button setTitle:text forState:UIControlStateNormal];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [button.heightAnchor constraintGreaterThanOrEqualToConstant:44].active = YES;
    [stack addArrangedSubview:button]; return button;
}
- (void)viewDidLoad {
    [super viewDidLoad]; self.title = @"Orre 自作検証"; self.view.backgroundColor = UIColor.systemBackgroundColor;
    UIScrollView *scroll = [UIScrollView new]; scroll.translatesAutoresizingMaskIntoConstraints = NO; [self.view addSubview:scroll];
    UIStackView *stack = [UIStackView new]; stack.axis = UILayoutConstraintAxisVertical; stack.spacing = 12; stack.translatesAutoresizingMaskIntoConstraints = NO; [scroll addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor], [scroll.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor], [scroll.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor],
        [stack.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor constant:16], [stack.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor constant:-16],
        [stack.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor constant:16], [stack.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor constant:-16],
        [stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor constant:-32]]];
    self.status = [self label:@"日本語・タッチ・Metal・保存を確認する素材なしアプリです。" stack:stack];
    [self label:[NSString stringWithFormat:@"版 %@ / build %@",[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"],[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"]] stack:stack];
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    self.metalView = [[MTKView alloc] initWithFrame:CGRectZero device:device]; self.metalView.delegate = self;
    self.metalView.preferredFramesPerSecond = 30; self.metalView.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
    self.metalView.clearColor = MTLClearColorMake(0.025, 0.04, 0.06, 1); self.metalView.clearDepth = 1.0;
    [self.metalView.heightAnchor constraintEqualToConstant:220].active = YES; [stack addArrangedSubview:self.metalView];
    [self configureMetal:device];
    self.runtimeStatus = [self label:@"自作runtime：未実行" stack:stack];
    self.runtimeButton = [self button:@"自作runtimeを検証" action:@selector(runRuntime) stack:stack];
    self.packStatus = [self label:@"自作pack：標準" stack:stack];
    self.packButton = [self button:@"自作JSON packを取り込む" action:@selector(selectPack) stack:stack];
    self.packFeedback = [self label:@"ファイルの内容を検査します。保存済みの自作JSONを選んでください。" stack:stack];
    self.discStatus = [self label:@"実行用ディスク：未選択" stack:stack];
    NSMutableArray<UIButton *> *discControls=[NSMutableArray array];
    for (NSNumber *option in @[@(OrreDiscRuntime),@(OrreDiscColosseumRuntime),
                               @(OrreDiscColosseumComparison)]) {
        OrreDiscRole role=(OrreDiscRole)option.integerValue;
        UIButton *button=[self button:DiscRoleTitle(role) action:@selector(selectDisc:) stack:stack];
        button.tag=role;
        [discControls addObject:button];
    }
    [discControls addObject:[self button:@"起動するタイトルを選ぶ" action:@selector(selectRuntime:) stack:stack]];
    self.comparisonStatus = [self label:@"比較用ディスク：未選択" stack:stack];
    [self label:@"取り込み済みディスク" stack:stack];
    self.installedDiscsStatus = [self label:@"登録なし" stack:stack];
    [self label:@"XDの日本語表示" stack:stack];
    UIButton *languageDisc = [self button:DiscRoleTitle(OrreDiscLanguageSource) action:@selector(selectLanguageSourceFile:) stack:stack];
    languageDisc.tag = OrreDiscLanguageSource;
    UIButton *officialDisc = [self button:DiscRoleTitle(OrreDiscXdOfficialSource) action:@selector(selectLanguageSourceFile:) stack:stack];
    officialDisc.tag = OrreDiscXdOfficialSource;
    self.officialXdSourceStatus = [self label:@"GXXJ01 素材用ディスク：未選択" stack:stack];
    [discControls addObjectsFromArray:@[languageDisc, officialDisc]];
    self.discControls=discControls;
    self.languageSourceStatus = [self label:@"GC6J01 素材用ディスク：未選択" stack:stack];
    self.languageSourceFeedback = [self label:@"" stack:stack];
    self.languageSourceFeedback.hidden = YES;
    [self button:@"ディスク取り込みを中断" action:@selector(cancelDiscImport) stack:stack];
    self.xdTextPackButton = [self button:@"XD独自訳のJSONを取り込む" action:@selector(selectXdTextPack) stack:stack];
    self.xdTextPackStatus = [self label:@"北米版XDを取り込んでから、ファイルAppに保存した訳文JSONを選択してください。" stack:stack];
    [NSUserDefaults.standardUserDefaults registerDefaults:@{@"OrreDiagnostics": @YES, @"OrreXdJapaneseRequested": @NO}];
    UISwitch *japanese = [UISwitch new];
    japanese.on = [NSUserDefaults.standardUserDefaults boolForKey:@"OrreXdJapaneseRequested"];
    japanese.accessibilityLabel = @"XDの日本語表示を希望する";
    [japanese addTarget:self action:@selector(changeXdJapanese:) forControlEvents:UIControlEventValueChanged];
    UIStackView *japaneseSetting = [UIStackView new];
    japaneseSetting.spacing = 12;
    japaneseSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"XDの日本語表示を希望する" stack:japaneseSetting];
    [japaneseSetting addArrangedSubview:japanese];
    [stack addArrangedSubview:japaneseSetting];
    self.xdJapaneseDisplayStatus = [self label:@"日本語表示の状態を確認中" stack:stack];
    UISwitch *diagnostics = [UISwitch new];
    diagnostics.on = [NSUserDefaults.standardUserDefaults boolForKey:@"OrreDiagnostics"];
    diagnostics.accessibilityLabel = @"原作起動の診断モード";
    [diagnostics addTarget:self action:@selector(changeDiagnostics:) forControlEvents:UIControlEventValueChanged];
    UIStackView *diagnosticsSetting = [UIStackView new];
    diagnosticsSetting.spacing = 12;
    diagnosticsSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"原作起動の診断モード" stack:diagnosticsSetting];
    [diagnosticsSetting addArrangedSubview:diagnostics];
    [stack addArrangedSubview:diagnosticsSetting];
    UISwitch *silentModeAudio = [UISwitch new];
    silentModeAudio.on = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioInSilentModeSetting];
    silentModeAudio.accessibilityLabel = @"マナーモードでも音を出す";
    [silentModeAudio addTarget:self action:@selector(changeSilentModeAudio:) forControlEvents:UIControlEventValueChanged];
    UIStackView *audioSetting = [UIStackView new];
    audioSetting.spacing = 12;
    audioSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"マナーモードでも音を出す" stack:audioSetting];
    [audioSetting addArrangedSubview:silentModeAudio];
    [stack addArrangedSubview:audioSetting];
    UISwitch *prioritizeAudio = [UISwitch new];
    prioritizeAudio.on = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioPrioritizeOthersSetting];
    prioritizeAudio.accessibilityLabel = @"ほかのアプリの音を優先する";
    [prioritizeAudio addTarget:self action:@selector(changePrioritizeAudio:) forControlEvents:UIControlEventValueChanged];
    UIStackView *prioritySetting = [UIStackView new];
    prioritySetting.spacing = 12;
    prioritySetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"ほかのアプリの音を優先する" stack:prioritySetting];
    [prioritySetting addArrangedSubview:prioritizeAudio];
    [stack addArrangedSubview:prioritySetting];
    [self label:@"画質（次の原作起動から反映）" stack:stack];
    [self button:@"おすすめ設定に戻す" action:@selector(resetRecommendedQuality) stack:stack];
    [self label:@"3倍は実表示より大きく描いて縮小するため、負荷が増えます。" stack:stack];
    UISwitch *renderOptimize = [UISwitch new];
    self.renderOptimize = renderOptimize;
    renderOptimize.on = [NSUserDefaults.standardUserDefaults boolForKey:OrreRenderOptimizeSetting];
    renderOptimize.accessibilityLabel = @"描画の軽量化";
    [renderOptimize addTarget:self action:@selector(changeRenderOptimize:) forControlEvents:UIControlEventValueChanged];
    UIStackView *renderSetting = [UIStackView new];
    renderSetting.spacing = 12;
    renderSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"描画の軽量化" stack:renderSetting];
    [renderSetting addArrangedSubview:renderOptimize];
    [stack addArrangedSubview:renderSetting];
    UISwitch *autoQuality = [UISwitch new];
    self.autoQuality = autoQuality;
    autoQuality.on = [NSUserDefaults.standardUserDefaults boolForKey:OrreRenderAutoSetting];
    autoQuality.accessibilityLabel = @"30fpsに合わせて描画倍率を自動調整";
    [autoQuality addTarget:self action:@selector(changeAutoQuality:) forControlEvents:UIControlEventValueChanged];
    UIStackView *autoSetting = [UIStackView new];
    autoSetting.spacing = 12;
    autoSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"描画倍率の自動調整（30fps）" stack:autoSetting];
    [autoSetting addArrangedSubview:autoQuality];
    [stack addArrangedSubview:autoSetting];
    self.qualityChoices = [NSMutableArray arrayWithCapacity:3];
    [self addQualityChoice:@"描画倍率" labels:@[@"1倍", @"2倍", @"3倍"] values:@[@1, @2, @3]
        key:OrreRenderScaleSetting tag:0 stack:stack];
    [self addQualityChoice:@"絵のなめらか表示" labels:@[@"原作設定", @"異方性4x", @"異方性16x"] values:@[@0, @4, @16]
        key:OrreRenderAnisotropySetting tag:1 stack:stack];
    [self addQualityChoice:@"ギザギザ消し" labels:@[@"なし", @"MSAA 2x", @"MSAA 4x"] values:@[@0, @2, @4]
        key:OrreRenderMsaaSetting tag:2 stack:stack];
    [self label:@"タッチ操作" stack:stack];
    [self button:@"入力テスト" action:@selector(openInputTest) stack:stack];
    [self button:@"操作の設定" action:@selector(openTouchSettings) stack:stack];
    [NSUserDefaults.standardUserDefaults registerDefaults:@{OrreTouchHapticsSetting: @YES}];
    UISwitch *haptics = [UISwitch new];
    haptics.on = [NSUserDefaults.standardUserDefaults boolForKey:OrreTouchHapticsSetting];
    haptics.accessibilityLabel = @"タッチ操作の振動";
    [haptics addTarget:self action:@selector(changeTouchHaptics:) forControlEvents:UIControlEventValueChanged];
    UIStackView *touchSetting = [UIStackView new];
    touchSetting.spacing = 12;
    touchSetting.alignment = UIStackViewAlignmentCenter;
    [self label:@"タッチ操作の振動" stack:touchSetting];
    [touchSetting addArrangedSubview:haptics];
    [stack addArrangedSubview:touchSetting];
    self.retailButton = [self button:@"原作を起動" action:@selector(startRetail) stack:stack];
    [self button:@"その場セーブを読み込む" action:@selector(openFieldSlots) stack:stack];
    self.lastRetailStatus = [self label:@"" stack:stack];
    [self button:@"原作起動報告" action:@selector(openBootLog) stack:stack];
    NSURL *documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    NSURL *support=[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    self.discStore=[[OrreDiscStore alloc] initWithSupport:support documents:documents];
    [self refreshDiscSelection];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(backgroundDisc:) name:UIApplicationDidEnterBackgroundNotification object:nil];
    self.saveStatus = [self label:@"保存：読み込み中" stack:stack];
    self.saveButton = [self button:@"タッチ回数を保存（＋1）" action:@selector(incrementSave) stack:stack];
    [self button:@"自作確認音を再生" action:@selector(playTone) stack:stack];
    [self button:@"ライセンスを表示" action:@selector(showLicense) stack:stack];
    [self loadSave]; [self runRuntime];
}
- (void)backgroundDisc:(NSNotification *)notification {
    (void)notification;
    [self.discProgress cancel];
    [self.xdTextPackProgress cancel];
}
- (void)cancelDiscImport { [self.discProgress cancel]; }
- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    self.metalView.paused = NO;
    NSString *phase = orre_xd_last_boot_message();
    self.lastRetailStatus.hidden = !phase.length;
    self.lastRetailStatus.text = phase ? [@"前回の原作起動　" stringByAppendingString:phase] : @"";
}
- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    [self startRetailAutomaticallyIfReady];
}
- (void)viewDidDisappear:(BOOL)animated {
    [super viewDidDisappear:animated];
    self.metalView.paused = YES;
}
- (void)addQualityChoice:(NSString *)title labels:(NSArray<NSString *> *)labels values:(NSArray<NSNumber *> *)values
                     key:(NSString *)key tag:(NSInteger)tag stack:(UIStackView *)stack {
    [self label:title stack:stack];
    UISegmentedControl *control = [[UISegmentedControl alloc] initWithItems:labels];
    control.accessibilityLabel = title;
    control.tag = tag;
    NSInteger saved = [NSUserDefaults.standardUserDefaults integerForKey:key];
    NSUInteger selected = [values indexOfObject:@(saved)];
    control.selectedSegmentIndex = selected == NSNotFound ? 0 : selected;
    [control addTarget:self action:@selector(changeQualityChoice:) forControlEvents:UIControlEventValueChanged];
    [stack addArrangedSubview:control];
    [self.qualityChoices addObject:control];
}

- (void)resetRecommendedQuality {
    NSUserDefaults *settings = NSUserDefaults.standardUserDefaults;
    [recommendedRenderSettings() enumerateKeysAndObjectsUsingBlock:^(NSString *key, NSNumber *value, BOOL *stop) {
        (void)stop;
        [settings setObject:value forKey:key];
    }];
    self.renderOptimize.on = YES;
    self.autoQuality.on = YES;
    for (UISegmentedControl *control in self.qualityChoices)
        control.selectedSegmentIndex = control.tag == 2 ? 0 : 1;
}

- (void)changeRenderOptimize:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:OrreRenderOptimizeSetting];
}

- (void)changeAutoQuality:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:OrreRenderAutoSetting];
}

- (void)changeQualityChoice:(UISegmentedControl *)sender {
    NSArray<NSString *> *keys = @[OrreRenderScaleSetting, OrreRenderAnisotropySetting, OrreRenderMsaaSetting];
    static const NSInteger values[][3] = {{1, 2, 3}, {0, 4, 16}, {0, 2, 4}};
    const NSInteger index = sender.selectedSegmentIndex;
    if (sender.tag < 0 || sender.tag >= (NSInteger)keys.count || index < 0 || index >= 3) return;
    [NSUserDefaults.standardUserDefaults setInteger:values[sender.tag][index] forKey:keys[sender.tag]];
}

- (void)changeDiagnostics:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:@"OrreDiagnostics"];
}

- (void)changeXdJapanese:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:@"OrreXdJapaneseRequested"];
    [self refreshJapaneseSource];
}

- (void)changePrioritizeAudio:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:OrreAudioPrioritizeOthersSetting];
}

- (void)changeSilentModeAudio:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:OrreAudioInSilentModeSetting];
}

- (void)changeTouchHaptics:(UISwitch *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.on forKey:OrreTouchHapticsSetting];
}

- (void)openTouchSettings {
    [self.navigationController pushViewController:orre_create_xd_touch_settings_view() animated:YES];
}

- (void)openInputTest {
    [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"OrreTouchSetupOpened"];
    [self.navigationController pushViewController:orre_create_xd_input_test_view() animated:YES];
}

- (void)startRetailAutomaticallyIfReady {
    if (self.autoBootEvaluated || self.discProgress || self.xdTextPackProgress || self.xdTextPackPicker || self.languageSourcePicker ||
        !self.runtimeButton.enabled || !self.view.window ||
        self.navigationController.topViewController != self || self.presentedViewController) return;
    self.autoBootEvaluated = YES;
    if (orre_xd_has_unfinished_boot()) {
        [self openBootLog];
        return;
    }
    if (![NSUserDefaults.standardUserDefaults boolForKey:@"OrreTouchSetupOpened"]) return;
    if ([NSUserDefaults.standardUserDefaults boolForKey:@"OrreXdJapaneseRequested"] && !self.japaneseSourceReady) return;
    for (NSUInteger slot = 1; slot <= ORRE_XD_FIELD_SAVE_SLOTS; ++slot)
        if ([NSFileManager.defaultManager fileExistsAtPath:OrreXdFieldSlotURL(self.discStore.root, slot).path]) return;
    NSDictionary *current = [self.discStore selectedRuntime:NULL];
    if ([current[@"pinned_xd"] boolValue]) [self startRetail];
}

- (void)startRetail {
    if (self.discProgress || self.xdTextPackProgress || self.xdTextPackPicker || self.languageSourcePicker || !self.runtimeButton.enabled) return;
    NSDictionary *selection=[self.discStore selectedRuntime:NULL];
    if ([selection[@"game_id"] isEqual:@"GC6E01"]) {
        [self.navigationController pushViewController:orre_create_colosseum_boot_view(self.discStore,
            [NSUserDefaults.standardUserDefaults boolForKey:@"OrreDiagnostics"]) animated:YES];
        return;
    }
    [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"OrreTouchSetupOpened"];
    [self.navigationController pushViewController:orre_create_xd_retail_view(self.discStore,
        [NSUserDefaults.standardUserDefaults boolForKey:@"OrreDiagnostics"]) animated:YES];
}
- (void)openFieldSlots {
    if (self.discProgress || self.xdTextPackProgress || self.xdTextPackPicker || self.languageSourcePicker) return;
    NSDictionary *runtime = [self.discStore selectedRuntime:NULL];
    BOOL canLoad = [runtime[@"pinned_xd"] boolValue];
    UIAlertController *menu = [UIAlertController alertControllerWithTitle:@"その場セーブを読み込む"
        message:canLoad ? nil : @"北米版XDの固定ディスクを選択してください。" preferredStyle:UIAlertControllerStyleAlert];
    for (NSUInteger slot = 1; slot <= ORRE_XD_FIELD_SAVE_SLOTS; ++slot) {
        NSURL *url = OrreXdFieldSlotURL(self.discStore.root, slot);
        BOOL used = [NSFileManager.defaultManager fileExistsAtPath:url.path];
        NSString *title = [NSString stringWithFormat:@"枠 %lu%@", (unsigned long)slot, used ? @"" : @"（空）"];
        UIAlertAction *action = [UIAlertAction actionWithTitle:title style:UIAlertActionStyleDefault
            handler:^(__unused UIAlertAction *action) { [self confirmFieldLoad:slot]; }];
        action.enabled = canLoad && used;
        [menu addAction:action];
    }
    [menu addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:menu animated:YES completion:nil];
}
- (void)confirmFieldLoad:(NSUInteger)slot {
    UIAlertController *confirm = [UIAlertController alertControllerWithTitle:@"この地点から再開しますか？"
        message:[NSString stringWithFormat:@"枠 %lu のフィールドを読み込みます。原作のタイトル画面で A を押してください。", (unsigned long)slot]
        preferredStyle:UIAlertControllerStyleAlert];
    [confirm addAction:[UIAlertAction actionWithTitle:@"キャンセル" style:UIAlertActionStyleCancel handler:nil]];
    [confirm addAction:[UIAlertAction actionWithTitle:@"読み込む" style:UIAlertActionStyleDefault handler:^(__unused UIAlertAction *action) {
        [self.navigationController pushViewController:orre_load_xd_field_slot(self.discStore,
            [NSUserDefaults.standardUserDefaults boolForKey:@"OrreDiagnostics"], slot) animated:YES];
    }]];
    [self presentViewController:confirm animated:YES completion:nil];
}
- (void)openBootLog {
    [self.navigationController pushViewController:orre_create_xd_boot_log_view() animated:YES];
}
- (void)refreshDiscSelection {
    NSError *runtimeError=nil;
    NSDictionary *runtime=[self.discStore selectedRuntime:&runtimeError];
    self.discStatus.text=runtimeError.localizedDescription ?: (runtime ? [NSString stringWithFormat:
        @"実行用ディスク：%@ / rev%@",runtime[@"game_id"],runtime[@"revision"]] : @"実行用ディスク：未選択");
    NSError *comparisonError=nil;
    NSDictionary *comparison=[self.discStore currentColosseumComparison:&comparisonError];
    self.comparisonStatus.text=comparisonError.localizedDescription ?:
        [NSString stringWithFormat:@"比較用ディスク：%@",comparison[@"game_id"] ?: @"未選択"];
    [self refreshJapaneseSource];
}
- (void)refreshJapaneseSource {
    if (self.discProgress) return;
    NSError *error=nil;
    NSDictionary *receipt=[self.discStore inspectLanguageSource:&error];
    NSError *officialError=nil;
    NSDictionary *official=[self.discStore inspectOfficialXdSource:&officialError];
    const BOOL officialReady=official && !officialError;
    self.officialXdSourceStatus.text=OrreOfficialXdSourceStatus(official,officialError);
    self.japaneseSourceReady=(receipt && !error) || officialReady;
    self.languageSourceStatus.text=OrreJapaneseSourceStatus(receipt,error);
    NSMutableArray<NSString *> *installed=[NSMutableArray array];
    if ([self.discStore runtimeForGameID:@"GXXE01" error:NULL])
        [installed addObject:@"XD 実行用（GXXE01）"];
    if ([self.discStore runtimeForGameID:@"GC6E01" error:NULL])
        [installed addObject:@"コロシアム 実行用（GC6E01）"];
    if ([self.discStore currentColosseumComparison:NULL])
        [installed addObject:@"日本語パック 比較用（GC6E01）"];
    if (officialReady) [installed addObject:@"XD日本語 正式版の素材（GXXJ01）"];
    if (receipt && !error) [installed addObject:@"XD日本語 素材用（GC6J01）"];
    self.installedDiscsStatus.text=installed.count ? [installed componentsJoinedByString:@"\n"] : @"登録なし";
    self.xdJapaneseDisplayStatus.text=OrreJapaneseDisplayStatus(
        [NSUserDefaults.standardUserDefaults boolForKey:@"OrreXdJapaneseRequested"],officialReady ? official : receipt, officialReady ? nil : error);
}
- (void)selectRuntime:(UIButton *)sender {
    if (self.discProgress || self.xdTextPackProgress) return;
    UIAlertController *chooser=[UIAlertController alertControllerWithTitle:@"起動するタイトル"
        message:nil preferredStyle:UIAlertControllerStyleActionSheet];
    NSArray *gameIDs=@[@"GXXE01",@"GC6E01"];
    NSArray *titles=@[@"XD",@"コロシアム"];
    for (NSUInteger i=0;i<gameIDs.count;++i) {
        NSString *gameID=gameIDs[i];
        UIAlertAction *choice=[UIAlertAction actionWithTitle:titles[i] style:UIAlertActionStyleDefault handler:^(UIAlertAction *action){
            (void)action;
            NSError *error=nil;
            if ([self.discStore selectRuntimeGameID:gameID error:&error]) [self refreshDiscSelection];
            else self.discStatus.text=error.localizedDescription;
        }];
        choice.enabled=[self.discStore runtimeForGameID:gameID error:NULL]!=nil;
        [chooser addAction:choice];
    }
    [chooser addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    chooser.popoverPresentationController.sourceView=sender;
    chooser.popoverPresentationController.sourceRect=sender.bounds;
    [self presentViewController:chooser animated:YES completion:nil];
}
- (void)selectLanguageSourceFile:(UIButton *)sender {
    if (self.discProgress || self.xdTextPackProgress || self.languageSourcePicker || self.presentedViewController) return;
    UIDocumentPickerViewController *picker=[[UIDocumentPickerViewController alloc]
        initForOpeningContentTypes:@[UTTypeData] asCopy:NO];
    picker.delegate=self;
    picker.allowsMultipleSelection=NO;
    self.languageSourcePicker=picker;
    self.pickedSourceRole=(OrreDiscRole)sender.tag;
    [self refreshMediaActions];
    self.languageSourceFeedback.text=sender.tag == OrreDiscXdOfficialSource ?
        @"ファイルAppで日本版XDのISO・GCM・RVZを選択してください。" :
        @"ファイルAppで日本版コロシアムのISO・GCM・RVZを選択してください。";
    self.languageSourceFeedback.hidden=NO;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)selectDisc:(UIButton *)sender {
    if (self.discProgress || self.xdTextPackProgress) return;
    OrreDiscRole role=(OrreDiscRole)sender.tag;
    UILabel *status=role==OrreDiscColosseumComparison ? self.comparisonStatus : self.discStatus;
    NSError *error = nil;
    NSArray<NSURL *> *files = [self.discStore candidates:&error];
    const BOOL canReuse=role==OrreDiscColosseumComparison && [self.discStore runtimeForGameID:@"GC6E01" error:NULL]!=nil;
    if (error || (!files.count && !canReuse)) {
        NSString *title = error ? @"DiscInboxを開けません" : @"DiscInboxにISO/RVZがありません";
        NSString *message = error ? error.localizedDescription : [NSString stringWithFormat:
            @"%@に端末内のISO/RVZをコピーし、もう一度このボタンを押してください。", OrreDiscInboxLocation];
        status.text = message;
        UIAlertController *notice = [UIAlertController alertControllerWithTitle:title message:message preferredStyle:UIAlertControllerStyleAlert];
        [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
        [self presentViewController:notice animated:YES completion:nil];
        return;
    }
    UIAlertController *chooser=[UIAlertController alertControllerWithTitle:DiscRoleTitle(role) message:nil preferredStyle:UIAlertControllerStyleActionSheet];
    if (canReuse) [chooser addAction:[UIAlertAction actionWithTitle:@"取り込み済みのGC6E01を比較用に指定"
        style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
            (void)action;
            NSError *reuseError=nil;
            if ([self.discStore selectInstalledColosseumForComparison:&reuseError]) [self refreshDiscSelection];
            else status.text=reuseError.localizedDescription;
        }]];
    for (NSURL *url in files) [chooser addAction:[UIAlertAction actionWithTitle:url.lastPathComponent style:UIAlertActionStyleDefault handler:^(UIAlertAction *action){ (void)action; [self importDisc:url role:role]; }]];
    [chooser addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleCancel handler:nil]];
    chooser.popoverPresentationController.sourceView=sender;
    chooser.popoverPresentationController.sourceRect=sender.bounds;
    [self presentViewController:chooser animated:YES completion:nil];
}
- (void)importDisc:(NSURL *)url role:(OrreDiscRole)role {
    if (self.discProgress || self.xdTextPackProgress) return;
    self.discProgress=[NSProgress progressWithTotalUnitCount:1];
    [self refreshMediaActions];
    const BOOL picked=role==OrreDiscLanguageSource || role==OrreDiscXdOfficialSource;
    UILabel *status=picked ? self.languageSourceFeedback :
        role==OrreDiscColosseumComparison ? self.comparisonStatus : self.discStatus;
    status.hidden=NO;
    status.text=@"ディスクを端末内でコピー・検査中… 中断時は旧ディスクを維持します。";
    NSProgress *progress=self.discProgress;
    NSTimer *timer=[NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *tick){
        (void)tick; status.text=[NSString stringWithFormat:@"端末内で取り込み中：%lld / %lld bytes",progress.completedUnitCount,progress.totalUnitCount];
    }];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSError *error=nil;
        NSDictionary *receipt=picked ?
            [self.discStore importPickedSourceURL:url role:role progress:progress error:&error] :
            [self.discStore importURL:url role:role progress:progress error:&error];
        NSString *message=error.localizedDescription;
        if (picked && receipt) {
            NSDictionary *stored=role == OrreDiscXdOfficialSource ? [self.discStore inspectOfficialXdSource:&error] :
                [self.discStore inspectLanguageSource:&error];
            NSString *identity=[NSString stringWithFormat:@"ファイル名 %@ ／ ディスクID %@",
                receipt[@"original_filename"],receipt[@"game_id"]];
            if (error || ![receipt[@"directory"] isEqual:stored[@"directory"]]) {
                message=[NSString stringWithFormat:@"%@\n%@",identity,
                    error.localizedDescription ?: @"保存された登録情報を確認できません。"];
                receipt=nil;
            } else {
                message=role == OrreDiscXdOfficialSource ? OrreOfficialXdSourceStatus(stored,nil) :
                    [@"GC6J01 を日本語の素材用として登録しました。\n" stringByAppendingString:identity];
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [timer invalidate];
            self.discProgress=nil;
            [self refreshMediaActions];
            if (receipt) [self refreshDiscSelection];
            else [self refreshJapaneseSource];
            if (!receipt || picked)
                status.text=message ?: @"選択したディスクの登録情報を確認できません。";
            if (picked && self.view.window && !self.presentedViewController) {
                UIAlertController *notice=[UIAlertController alertControllerWithTitle:
                    (receipt ? @"素材用ディスクの登録完了" : @"素材用ディスクの登録に失敗")
                    message:status.text preferredStyle:UIAlertControllerStyleAlert];
                [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleDefault handler:nil]];
                [self presentViewController:notice animated:YES completion:nil];
            }
        });
    });
}
- (void)refreshMediaActions {
    BOOL busy = self.discProgress || self.xdTextPackProgress || self.languageSourcePicker;
    for (UIButton *button in self.discControls) button.enabled = !busy;
    self.xdTextPackButton.enabled = !busy;
    self.retailButton.enabled = !busy && self.runtimeButton.enabled;
}
- (void)configureMetal:(id<MTLDevice>)device {
    if (!device) { self.status.text = @"FAIL：Metal deviceを作成できません。"; return; }
    self.queue = [device newCommandQueue];
    NSError *error = nil;
    NSURL *shader = [NSBundle.mainBundle URLForResource:@"probe" withExtension:@"metallib"];
    id<MTLLibrary> library = shader ? [device newLibraryWithURL:shader error:&error] : nil;
    MTLRenderPipelineDescriptor *descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = [library newFunctionWithName:@"probe_vertex"]; descriptor.fragmentFunction = [library newFunctionWithName:@"probe_fragment"];
    descriptor.colorAttachments[0].pixelFormat = self.metalView.colorPixelFormat; descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    if (descriptor.vertexFunction && descriptor.fragmentFunction) self.pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    MTLDepthStencilDescriptor *depth = [MTLDepthStencilDescriptor new]; depth.depthCompareFunction = MTLCompareFunctionLess; depth.depthWriteEnabled = YES; self.depth = [device newDepthStencilStateWithDescriptor:depth];
    const float points[8][3] = {{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
    const unsigned indices[36] = {0,2,1,0,3,2,4,5,6,4,6,7,0,4,7,0,7,3,1,2,6,1,6,5,3,7,6,3,6,2,0,1,5,0,5,4};
    ProbeVertex vertices[36];
    for (unsigned i=0; i<36; ++i) { const float *p = points[indices[i]]; vertices[i].position = (vector_float4){p[0],p[1],p[2],1}; vertices[i].color = (vector_float4){0.65f+0.25f*p[0],0.65f+0.25f*p[1],0.65f+0.25f*p[2],1}; }
    self.vertices = [device newBufferWithBytes:vertices length:sizeof(vertices) options:MTLResourceStorageModeShared];
    if (!self.pipeline || !self.queue || !self.depth || !self.vertices) self.status.text = [NSString stringWithFormat:@"FAIL：Metal準備 %@", error.localizedDescription ?: @"resource不足"];
}
- (void)drawInMTKView:(MTKView *)view {
    if (!self.pipeline || !self.vertices || !self.depth || view.drawableSize.width <= 0 || view.drawableSize.height <= 0) return;
    MTLRenderPassDescriptor *pass = view.currentRenderPassDescriptor; id<CAMetalDrawable> drawable = view.currentDrawable;
    if (!pass || !drawable) return;
    self.angle += [self.pack[@"rotation_speed"] floatValue] / 30.0f;
    NSArray *color = self.pack[@"cube_color"] ?: DefaultPack()[@"cube_color"];
    ProbeUniforms uniforms = {CubeMatrix(self.angle, (float)(view.drawableSize.width/view.drawableSize.height)), {[color[0] floatValue],[color[1] floatValue],[color[2] floatValue],[color[3] floatValue]}};
    id<MTLCommandBuffer> command = [self.queue commandBuffer]; id<MTLRenderCommandEncoder> encoder = [command renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:self.pipeline]; [encoder setDepthStencilState:self.depth]; [encoder setCullMode:MTLCullModeNone];
    [encoder setVertexBuffer:self.vertices offset:0 atIndex:0]; [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:36]; [encoder endEncoding]; [command presentDrawable:drawable]; [command commit];
}
- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size { (void)view; (void)size; }
- (void)runRuntime {
    self.runtimeButton.enabled = NO; self.runtimeStatus.text = @"自作runtime：実行中…";
    self.retailButton.enabled = NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSString *result = RunNativeRuntimeTest();
        dispatch_async(dispatch_get_main_queue(), ^{
            self.runtimeStatus.text = result;
            self.runtimeButton.enabled = YES;
            [self refreshMediaActions];
            [self startRetailAutomaticallyIfReady];
        });
    });
}
- (void)loadSave {
    self.pack = DefaultPack(); self.storageHealthy = YES;
    NSURL *documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    self.storage = [documents URLByAppendingPathComponent:@"OrreAssetFree" isDirectory:YES];
    NSError *error = nil;
    if (![NSFileManager.defaultManager createDirectoryAtURL:self.storage withIntermediateDirectories:YES attributes:nil error:&error]) self.storageHealthy = NO;
    NSURL *save = [self.storage URLByAppendingPathComponent:@"probe-save.json"];
    if (self.storageHealthy && [NSFileManager.defaultManager fileExistsAtPath:save.path]) {
        NSDictionary *state = ReadProbeSave(save, &error);
        if (!state) self.storageHealthy = NO;
        else { self.launchCount = [state[@"launch_count"] integerValue]; self.interactionCount = [state[@"interaction_count"] integerValue]; self.pack = state[@"selected_pack"]; }
    }
    if (self.storageHealthy) { self.launchCount = MIN(1000000,self.launchCount+1); if (![self persist:&error]) self.storageHealthy = NO; }
    self.packButton.enabled = self.saveButton.enabled = self.storageHealthy;
    if (!self.storageHealthy) self.saveStatus.text = [NSString stringWithFormat:@"FAIL：%@\n既存saveは上書きしません。",error.localizedDescription ?: @"保存領域を利用できません。"];
    [self refreshLabels];
}
- (void)refreshLabels {
    self.packStatus.text = [NSString stringWithFormat:@"自作pack：%@\n%@ / v%@", self.pack[@"label"],self.pack[@"pack_id"],self.pack[@"pack_version"]];
    if (self.storageHealthy) self.saveStatus.text = [NSString stringWithFormat:@"保存：起動 %ld回／タッチ %ld回\nアプリ終了・再起動後も値を確認してください。",(long)self.launchCount,(long)self.interactionCount];
}
- (BOOL)persist:(NSError **)error {
    return self.storageHealthy && self.storage && WriteProbeSave([self.storage URLByAppendingPathComponent:@"probe-save.json"],
        self.launchCount, self.interactionCount, self.pack, error);
}
- (void)incrementSave {
    NSInteger previous = self.interactionCount; self.interactionCount = MIN(1000000,self.interactionCount+1);
    NSError *error = nil;
    if (![self persist:&error]) { self.interactionCount = previous; self.saveStatus.text = [NSString stringWithFormat:@"FAIL：保存 %@",error.localizedDescription ?: @"失敗"]; return; }
    [self refreshLabels];
}
- (void)selectPack {
    if (self.xdTextPackProgress) return;
    // Some download/provider routes label valid JSON as text or generic data.
    // Selection is broad; ReadSmallJSON/ValidatePack remain the acceptance gate.
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES]; picker.delegate = self;
    self.packFeedback.text = @"保存済みの自作JSONを選択してください。クラウドのファイルは先に端末へダウンロードしてください。";
    [self presentViewController:picker animated:YES completion:nil];
}
- (void)selectXdTextPack {
    if (self.discProgress || self.xdTextPackProgress || self.xdTextPackPicker || self.languageSourcePicker || self.presentedViewController) return;
    // ファイルAppで一般データと表示されるJSONも選択できる。内容はストアで検査する。
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc]
        initForOpeningContentTypes:@[UTTypeData] asCopy:YES];
    picker.delegate = self;
    self.xdTextPackPicker = picker;
    self.xdTextPackStatus.text = @"ファイルAppに保存したXD独自訳のJSONを選択してください。";
    [self presentViewController:picker animated:YES completion:nil];
}
- (void)importXdTextPack:(NSURL *)url {
    if (self.discProgress || self.xdTextPackProgress) return;
    NSProgress *progress = [NSProgress progressWithTotalUnitCount:1];
    self.xdTextPackProgress = progress;
    self.xdTextPackStatus.text = @"北米版XDと訳文JSONを検査しています。";
    [self refreshMediaActions];
    OrreDiscStore *discStore = self.discStore;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSError *validationError = nil;
        OrreRetailDisc *disc = progress.cancelled ? nil :
            [[OrreRetailDisc alloc] initWithStore:discStore gameID:@"GXXE01" error:&validationError];
        OrreXdTextPack *pack = nil;
        if (disc && !progress.cancelled) {
            const OrreDiscRevision revision = disc.revision;
            OrreXdTextPackStore *store = [[OrreXdTextPackStore alloc] initWithRoot:discStore.root];
            pack = [store importFromURL:url revision:&revision beforeActivation:^BOOL{
                return !progress.cancelled;
            } error:&validationError];
        }
        NSString *status;
        if (pack) {
            status = [NSString stringWithFormat:@"取り込み・検証成功　%@ ／ 版 %@ ／ %lu件",
                pack.packID, pack.version, (unsigned long)pack.entryCount];
        } else if (progress.cancelled) {
            status = @"取り込みを中断しました。以前のパックを保持しました。";
        } else if (!disc) {
            status = [NSString stringWithFormat:@"取り込み失敗　%@", validationError.localizedDescription ?: @"北米版XD（GXXE01 rev0）が見つかりません。"];
        } else {
            status = [NSString stringWithFormat:@"検証失敗　%@", validationError.localizedDescription ?: @"パックを保存できませんでした。"];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.xdTextPackProgress = nil;
            self.xdTextPackStatus.text = status;
            [self refreshMediaActions];
            UIAlertController *notice = [UIAlertController alertControllerWithTitle:@"XD日本語パック"
                message:status preferredStyle:UIAlertControllerStyleAlert];
            [notice addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleDefault handler:nil]];
            if (self.view.window && !self.presentedViewController)
                [self presentViewController:notice animated:YES completion:nil];
        });
    });
}
- (void)playTone {
    const uint32_t frames = 8820, payload = frames * 2;
    NSMutableData *wave = [NSMutableData dataWithLength:44 + payload]; unsigned char *bytes = wave.mutableBytes;
    memcpy(bytes,"RIFF",4); uint32_t riff = CFSwapInt32HostToLittle(36 + payload); memcpy(bytes+4,&riff,4);
    memcpy(bytes+8,"WAVEfmt ",8); uint32_t format = CFSwapInt32HostToLittle(16); memcpy(bytes+16,&format,4);
    uint16_t pcm = CFSwapInt16HostToLittle(1), bits = CFSwapInt16HostToLittle(16), alignment = CFSwapInt16HostToLittle(2);
    memcpy(bytes+20,&pcm,2); memcpy(bytes+22,&pcm,2);
    uint32_t rate = CFSwapInt32HostToLittle(44100), byteRate = CFSwapInt32HostToLittle(88200);
    memcpy(bytes+24,&rate,4); memcpy(bytes+28,&byteRate,4); memcpy(bytes+32,&alignment,2); memcpy(bytes+34,&bits,2);
    memcpy(bytes+36,"data",4); uint32_t dataSize = CFSwapInt32HostToLittle(payload); memcpy(bytes+40,&dataSize,4);
    for (uint32_t i=0;i<frames;++i) { float envelope = sinf((float)M_PI * (float)i / (float)frames); int16_t sample = (int16_t)(6000.0f * envelope * sinf(2.0f*(float)M_PI*440.0f*(float)i/44100.0f)); uint16_t encoded = CFSwapInt16HostToLittle((uint16_t)sample); memcpy(bytes+44+i*2,&encoded,2); }
    NSError *error = nil;
    BOOL playInSilentMode = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioInSilentModeSetting];
    BOOL prioritizeOthers = [NSUserDefaults.standardUserDefaults boolForKey:OrreAudioPrioritizeOthersSetting];
    if (!orre_configure_audio_category(playInSilentMode, prioritizeOthers, &error)) {
        self.status.text = [NSString stringWithFormat:@"FAIL：音声設定 %@", error.localizedDescription];
        return;
    }
    self.audioPlayer = [[AVAudioPlayer alloc] initWithData:wave fileTypeHint:AVFileTypeWAVE error:&error];
    self.audioPlayer.volume = prioritizeOthers && AVAudioSession.sharedInstance.secondaryAudioShouldBeSilencedHint ? 0 : 1;
    BOOL played = self.audioPlayer && [self.audioPlayer play];
    self.status.text = played ? @"自作確認音を再生しました。消音設定・音量と、実際に聞こえることを確認してください。" : [NSString stringWithFormat:@"FAIL：音声 %@",error.localizedDescription ?: @"再生開始失敗"];
}
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if (controller == self.languageSourcePicker) {
        self.languageSourcePicker = nil;
        if (urls.count == 1) [self importDisc:urls.firstObject role:self.pickedSourceRole];
        else {
            self.languageSourceFeedback.text = @"素材用ディスクのファイルを1件選択してください。";
            [self refreshMediaActions];
        }
        return;
    }
    if (controller == self.xdTextPackPicker) {
        self.xdTextPackPicker = nil;
        if (urls.count == 1) [self importXdTextPack:urls.firstObject];
        else self.xdTextPackStatus.text = @"JSONを1件選択してください。以前のパックを保持しました。";
        return;
    }
    if (urls.count != 1) return;
    NSURL *url = urls.firstObject; BOOL scoped = [url startAccessingSecurityScopedResource];
    NSError *error = nil; NSDictionary *candidate = ReadSmallJSON(url,&error);
    BOOL valid = candidate && ValidatePack(candidate,&error);
    if (scoped) [url stopAccessingSecurityScopedResource];
    NSDictionary *previous = self.pack;
    if (valid) { self.pack = candidate; valid = [self persist:&error]; if (!valid) self.pack = previous; }
    self.status.text = valid ? @"PASS：自作JSON packを導入・保存しました。" : [NSString stringWithFormat:@"拒否：%@",error.localizedDescription ?: @"不正なpack"];
    self.packFeedback.text = self.status.text;
    [self refreshLabels];
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:valid ? @"取り込み完了" : @"取り込みできませんでした" message:self.status.text preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleDefault handler:nil]];
    [controller dismissViewControllerAnimated:YES completion:^{ [self presentViewController:alert animated:YES completion:nil]; }];
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller {
    if (controller == self.languageSourcePicker) {
        self.languageSourcePicker = nil;
        self.languageSourceFeedback.text = @"素材用ディスクの選択をキャンセルしました。";
        [self refreshMediaActions];
        return;
    }
    if (controller == self.xdTextPackPicker) {
        self.xdTextPackPicker = nil;
        self.xdTextPackStatus.text = @"選択をキャンセルしました。以前のパックを保持しました。";
        return;
    }
    self.packFeedback.text = @"選択をキャンセルしました。導入済みパックは維持しています。";
}
- (void)showLicense {
    NSString *notice = [NSBundle.mainBundle objectForInfoDictionaryKey:@"OrreThirdPartyLicense"] ?: @"ライセンス文がありません。ビルドを確認してください。";
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"再利用コードのMITライセンス" message:notice preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"閉じる" style:UIAlertActionStyleDefault handler:nil]]; [self presentViewController:alert animated:YES completion:nil];
}
@end

@interface ProbeAppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation ProbeAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)application; (void)options;
    [NSUserDefaults.standardUserDefaults registerDefaults:recommendedRenderSettings()];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[UINavigationController alloc] initWithRootViewController:[ProbeController new]];
    [self.window makeKeyAndVisible]; return YES;
}
@end
int main(int argc,char **argv) { @autoreleasepool { return UIApplicationMain(argc,argv,nil,NSStringFromClass(ProbeAppDelegate.class)); } }
#endif
