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
#include "full_test.h"
#include "video_test.h"
#include "gx_copy_test.h"
#include "gx_geometry_test.h"
#include "thread_test.h"
#include "os_threads_test.h"
#include <string.h>
#include <stdio.h>
#ifdef ORRE_INTEGRATED_RENDERER
#import "renderer_view.h"
#include "gpu_probe.h"
#ifdef ORRE_INTEGRATED_GAME_GX
#include "game_gx_probe.h"
#ifdef ORRE_INTEGRATED_FIFO
#include "fifo_probe.h"
#endif
#endif
#endif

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
@property(nonatomic, strong) UIButton *fifoButton;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@property(nonatomic, strong) id<MTLRenderPipelineState> previewPipeline;
@property(nonatomic, strong) id<MTLTexture> previewTexture;
@property(nonatomic, strong) NSString *rendererError;
@property(nonatomic, strong) NSURL *storage;
#ifdef ORRE_INTEGRATED_RENDERER
@property(nonatomic, strong) UIButton *gpuButton;
#ifdef ORRE_INTEGRATED_GAME_GX
@property(nonatomic, strong) UIButton *gameButton;
#endif
@property(nonatomic, strong) OrreExistingRendererView *existingRenderer;
#endif
@end

@implementation OrreViewController {
#ifdef ORRE_INTEGRATED_RENDERER
    OrreGuestWindow _existingWindow;
#endif
}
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
        NSError *error = nil;
        NSURL *libraryURL = [NSBundle.mainBundle URLForResource:@"orre_preview" withExtension:@"metallib"];
        id<MTLLibrary> library = libraryURL ? [device newLibraryWithURL:libraryURL error:&error] : nil;
        id<MTLFunction> vertex = [library newFunctionWithName:@"orre_preview_vertex"];
        id<MTLFunction> fragment = [library newFunctionWithName:@"orre_preview_fragment"];
        if (vertex && fragment) {
            MTLRenderPipelineDescriptor *pipeline = [[MTLRenderPipelineDescriptor alloc] init];
            pipeline.vertexFunction = vertex; pipeline.fragmentFunction = fragment;
            pipeline.colorAttachments[0].pixelFormat = metal.colorPixelFormat;
            self.previewPipeline = [device newRenderPipelineStateWithDescriptor:pipeline error:&error];
        }
        if (!self.previewPipeline) self.rendererError = error.localizedDescription ?: @"表示用シェーダーを読み込めませんでした。";
    } else {
        self.rendererError = @"Metalの表示機能を利用できません。";
    }
    UILabel *previewDescription = [[UILabel alloc] init]; previewDescription.numberOfLines = 0;
    previewDescription.font = [UIFont preferredFontForTextStyle:UIFontTextStyleCaption1];
    previewDescription.text = @"検証後に合成三角形を表示します。ゲーム画面ではありません。";
    [stack addArrangedSubview:previewDescription];
    UILabel *description = [[UILabel alloc] init];
    description.numberOfLines = 0;
    NSString *version = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"";
    description.text = [NSString stringWithFormat:@"検証版%@。原作ROMは含みません。静的コード、ディスク読み取り、OS処理と画面出力の経路を確認します。ゲーム全体の実行は、まだ実装していません。", version];
    [stack addArrangedSubview:description];
    self.testButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [self.testButton setTitle:@"静的コードとSDKを検証" forState:UIControlStateNormal];
    [self.testButton addTarget:self action:@selector(runProbe) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.testButton];
#ifdef ORRE_INTEGRATED_RENDERER
    self.gpuButton=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.gpuButton setTitle:@"既存Metalで描画を検証" forState:UIControlStateNormal];
    [self.gpuButton addTarget:self action:@selector(runExistingGPU) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.gpuButton];
    self.existingRenderer=[[OrreExistingRendererView alloc] initWithFrame:CGRectZero];
    self.existingRenderer.hidden=YES;
    [self.existingRenderer.heightAnchor constraintEqualToConstant:180].active=YES;
    [stack addArrangedSubview:self.existingRenderer];
#endif
#ifdef ORRE_INTEGRATED_GAME_GX
    self.gameButton=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.gameButton setTitle:@"原作初期化とGX描画を検証" forState:UIControlStateNormal];
    [self.gameButton addTarget:self action:@selector(runGameGX) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.gameButton];
#endif
#ifdef ORRE_INTEGRATED_FIFO
    self.fifoButton=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.fifoButton setTitle:@"FIFOとSDK接続を検証" forState:UIControlStateNormal];
    [self.fifoButton addTarget:self action:@selector(runFIFO) forControlEvents:UIControlEventTouchUpInside];
    [stack addArrangedSubview:self.fifoButton];
#endif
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
    id<MTLTexture> texture = self.previewTexture;
    if (self.previewPipeline && texture && view.drawableSize.width > 0 && view.drawableSize.height > 0) {
        float imageAspect = (float)texture.width / (float)texture.height;
        float viewAspect = (float)(view.drawableSize.width / view.drawableSize.height);
        float scale[2] = {1, 1};
        if (viewAspect > imageAspect) scale[0] = imageAspect / viewAspect;
        else scale[1] = viewAspect / imageAspect;
        [encoder setRenderPipelineState:self.previewPipeline];
        [encoder setVertexBytes:scale length:sizeof(scale) atIndex:0];
        [encoder setFragmentTexture:texture atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    [encoder endEncoding];
    [buffer presentDrawable:drawable];
    [buffer commit];
}
- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {}

- (void)stopExistingRenderer {
#ifdef ORRE_INTEGRATED_RENDERER
    [self.existingRenderer stopRenderer];
    self.existingRenderer.hidden=YES;
    orre_guest_window_close(&_existingWindow);
#endif
}
#ifdef ORRE_INTEGRATED_RENDERER
- (void)runExistingGPU {
    [self stopExistingRenderer];
    self.fifoButton.enabled=NO; self.gpuButton.enabled=NO; self.testButton.enabled=NO; self.selectButton.enabled=NO;
#ifdef ORRE_INTEGRATED_GAME_GX
    self.gameButton.enabled=NO;
#endif
    self.status.text=@"既存Metal描画部で合成画像を検証しています…";
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.05*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        NSURL *output=[self.storage URLByAppendingPathComponent:@"gpu" isDirectory:YES];
        NSError *error=nil;
        BOOL directory=[NSFileManager.defaultManager createDirectoryAtURL:output withIntermediateDirectories:YES attributes:nil error:&error];
        char message[2048]={0};
        int code=directory ? orre_existing_gpu_test(output.fileSystemRepresentation,message,sizeof(message)) : 2;
        NSString *detail=directory ? [NSString stringWithUTF8String:message] : error.localizedDescription;
        BOOL visible=NO;
        if(code==0 && orre_guest_window_open(&self->_existingWindow)) {
            visible=[self.existingRenderer startWithWindow:&self->_existingWindow];
            if(!visible) orre_guest_window_close(&self->_existingWindow);
            self.existingRenderer.hidden=!visible;
        }
        self.status.text=[NSString stringWithFormat:@"%@\n%@\n%@",code==0&&visible?@"既存Metalの検証：成功":@"既存Metalの検証：確認が必要です",detail?:@"結果を取得できませんでした。",visible?@"追加された三角形は既存Metal描画部の表示です。ゲーム画面ではありません。":@"画面への接続は未確認です。"];
        [self.status.text writeToURL:[self.storage URLByAppendingPathComponent:@"gpu-result.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        self.fifoButton.enabled=YES; self.gpuButton.enabled=YES; self.testButton.enabled=YES; self.selectButton.enabled=YES;
#ifdef ORRE_INTEGRATED_GAME_GX
        self.gameButton.enabled=YES;
#endif
    });
}
#endif
- (void)dealloc { [self stopExistingRenderer]; }

#ifdef ORRE_INTEGRATED_GAME_GX
- (void)runGameGX {
    [self runGameGraphics:NO];
}
#ifdef ORRE_INTEGRATED_FIFO
- (void)runFIFO { [self runGameGraphics:YES]; }
#endif
- (void)runGameGraphics:(BOOL)fifo {
    [self stopExistingRenderer];
    self.fifoButton.enabled=NO;self.gameButton.enabled=NO;self.gpuButton.enabled=NO;self.testButton.enabled=NO;self.selectButton.enabled=NO;
    self.previewTexture=nil;self.status.text=fifo?@"FIFOの記録・GP実行・SDKの出力を検証しています…":@"原作の行列初期化と、GXからMetalへの描画を検証しています…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSURL *output=[self.storage URLByAppendingPathComponent:fifo?@"fifo":@"game-gx" isDirectory:YES];
        NSError *error=nil;BOOL directory=[NSFileManager.defaultManager createDirectoryAtURL:output withIntermediateDirectories:YES attributes:nil error:&error];
        NSMutableData *pixels=[NSMutableData dataWithLength:64*64*4];char message[2048]={0};
        int code=2;
        if(directory) {
#ifdef ORRE_INTEGRATED_FIFO
            if(fifo)code=orre_fifo_device_test(output.fileSystemRepresentation,pixels.mutableBytes,pixels.length,message,sizeof(message));else
#endif
            code=orre_game_gx_test(output.fileSystemRepresentation,pixels.mutableBytes,pixels.length,message,sizeof(message));
        }
        NSString *detail=directory?[NSString stringWithUTF8String:message]:error.localizedDescription;
        id<MTLTexture> texture=nil;
        if(code==0 && self.previewPipeline) {
            MTLTextureDescriptor *descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
            descriptor.usage=MTLTextureUsageShaderRead;descriptor.storageMode=MTLStorageModeShared;
            texture=[self.queue.device newTextureWithDescriptor:descriptor];
            if(texture)[texture replaceRegion:MTLRegionMake2D(0,0,64,64) mipmapLevel:0 withBytes:pixels.bytes bytesPerRow:64*4];
        }
        BOOL success=code==0 && texture!=nil;
        NSString *label=fifo?@"FIFOとSDK接続":@"原作初期化とGX描画";
        NSString *result=[NSString stringWithFormat:@"%@：%@\n%@\n%@",label,success?@"成功":@"確認が必要です",detail?:@"結果を取得できませんでした。",@"表示は自作の合成頂点です。ゲーム全体の起動は未実装です。"];
        [result writeToURL:[self.storage URLByAppendingPathComponent:fifo?@"fifo-result.txt":@"game-gx-result.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        dispatch_async(dispatch_get_main_queue(),^{
            self.previewTexture=texture;self.status.text=result;
            self.fifoButton.enabled=YES;self.gameButton.enabled=YES;self.gpuButton.enabled=YES;self.testButton.enabled=YES;self.selectButton.enabled=YES;
        });
    });
}
#endif

- (void)runProbe {
    [self stopExistingRenderer];
#ifdef ORRE_INTEGRATED_RENDERER
    self.gpuButton.enabled=NO;
#endif
#ifdef ORRE_INTEGRATED_GAME_GX
    self.gameButton.enabled=NO;
#endif
    self.fifoButton.enabled=NO;
    self.testButton.enabled = NO;
    self.selectButton.enabled = NO;
    self.previewTexture = nil;
    self.status.text = @"静的変換とデータ領域を検証しています…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        char message[8192];
        NSString *fixture = [NSBundle.mainBundle pathForResource:@"runtime_fixture" ofType:@"iso"];
        int success = orre_probe_run_all(fixture.fileSystemRepresentation, message, sizeof(message));
        id<MTLTexture> texture = nil;
        if (success) {
            OrrePreviewImage preview;
            if (self.previewPipeline && orre_gx_geometry_test_image(&preview)) {
                MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:preview.width height:preview.height mipmapped:NO];
                descriptor.usage = MTLTextureUsageShaderRead; descriptor.storageMode = MTLStorageModeShared;
                texture = [self.queue.device newTextureWithDescriptor:descriptor];
                if (texture) [texture replaceRegion:MTLRegionMake2D(0, 0, preview.width, preview.height) mipmapLevel:0 withBytes:preview.rgba bytesPerRow:preview.width * 4];
            }
            if (!texture) {
                success = 0;
                size_t used = strlen(message);
                snprintf(message + used, sizeof(message) - used, "\n画面表示の準備に失敗しました：%s", (self.rendererError ?: @"合成フレームを表示できませんでした。").UTF8String);
            }
        }
        NSString *detail = [NSString stringWithUTF8String:message] ?: @"検証結果の文字列を読み取れませんでした。";
        NSString *result = [NSString stringWithFormat:@"%@\n%@", success ? @"成功" : @"確認が必要です", detail];
        NSData *log = [result dataUsingEncoding:NSUTF8StringEncoding];
        [log writeToURL:[self.storage URLByAppendingPathComponent:@"probe-result.txt"] options:NSDataWritingAtomic error:nil];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.previewTexture = texture;
            self.status.text = result;
            self.fifoButton.enabled=YES;
            self.testButton.enabled = YES;
            self.selectButton.enabled = YES;
#ifdef ORRE_INTEGRATED_RENDERER
            self.gpuButton.enabled=YES;
#endif
#ifdef ORRE_INTEGRATED_GAME_GX
            self.gameButton.enabled=YES;
#endif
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
    [self stopExistingRenderer];
#ifdef ORRE_INTEGRATED_RENDERER
    self.gpuButton.enabled=NO;
#endif
#ifdef ORRE_INTEGRATED_GAME_GX
    self.gameButton.enabled=NO;
#endif
    self.fifoButton.enabled=NO;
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
            self.fifoButton.enabled=YES;
            self.testButton.enabled = YES;
            self.selectButton.enabled = YES;
#ifdef ORRE_INTEGRATED_RENDERER
            self.gpuButton.enabled=YES;
#endif
#ifdef ORRE_INTEGRATED_GAME_GX
            self.gameButton.enabled=YES;
#endif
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
