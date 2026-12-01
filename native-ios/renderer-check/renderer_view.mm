#import "renderer_view.h"
#import <QuartzCore/CAMetalLayer.h>
#include "mtl/glmtl.h"
#include "synthetic_scene.h"
#include "extension_overlay.h"
#include "sms_gx/gx_pc.h"
#include <cmath>
#include <cstdlib>

static_assert(int(ORRE_OVERLAY_NOTICE) == int(GXPC_EXT_OVERLAY_NOTICE) &&
              int(ORRE_OVERLAY_STATUS) == int(GXPC_EXT_OVERLAY_STATUS) &&
              int(ORRE_OVERLAY_BANNER) == int(GXPC_EXT_OVERLAY_BANNER) &&
              int(ORRE_OVERLAY_BOARD) == int(GXPC_EXT_OVERLAY_BOARD) &&
              int(ORRE_OVERLAY_REPLAY) == int(GXPC_EXT_OVERLAY_REPLAY) &&
              int(ORRE_OVERLAY_PANELS) == int(GXPC_EXT_OVERLAY_PANELS));

/* CADisplayLinkのtargetをweakにしてviewとの循環保持を避ける。 */
@interface OrreRendererTick : NSObject
@property(nonatomic,weak) OrreExistingRendererView *view;
- (void)tick:(CADisplayLink *)link;
@end
@interface OrreExistingRendererView ()
- (void)renderFrame;
@end
@implementation OrreRendererTick
- (void)tick:(CADisplayLink *)link { (void)link; [self.view renderFrame]; }
@end
@implementation OrreExistingRendererView {
    CADisplayLink *_displayLink;
    OrreRendererTick *_tick;
    BOOL _running;
    OrreSyntheticScene _scene;
    NSMutableArray<UILabel *> *_overlayLabels;
    UIStackView *_replayOverlay;
    UIProgressView *_replayProgress;
    uint64_t _overlayRevision[ORRE_OVERLAY_PANELS];
}
+ (Class)layerClass { return CAMetalLayer.class; }
- (void)installExtensionOverlays {
    _overlayLabels = [NSMutableArray arrayWithCapacity:ORRE_OVERLAY_PANELS];
    UILayoutGuide *safe = self.safeAreaLayoutGuide;
    for (int panel = 0; panel < ORRE_OVERLAY_PANELS; ++panel) {
        UILabel *label = [UILabel new];
        label.hidden = YES;
        label.numberOfLines = 0;
        label.textColor = UIColor.whiteColor;
        label.backgroundColor = [UIColor colorWithWhite:0 alpha:0.72];
        label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
        label.adjustsFontForContentSizeCategory = YES;
        [_overlayLabels addObject:label];
        UIView *content = label;
        if (panel == ORRE_OVERLAY_REPLAY) {
            _replayProgress = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
            _replayProgress.hidden = YES;
            _replayOverlay = [[UIStackView alloc] initWithArrangedSubviews:@[label, _replayProgress]];
            _replayOverlay.axis = UILayoutConstraintAxisVertical;
            _replayOverlay.spacing = 3;
            content = _replayOverlay;
        }
        content.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:content];
        BOOL side = panel == ORRE_OVERLAY_STATUS || panel == ORRE_OVERLAY_BOARD;
        [content.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor multiplier:(side ? 0.42 : 0.9)].active = YES;
        switch (panel) {
            case ORRE_OVERLAY_STATUS:
                [label.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12].active = YES;
                [label.topAnchor constraintEqualToAnchor:safe.topAnchor constant:48].active = YES;
                break;
            case ORRE_OVERLAY_BOARD:
                [label.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12].active = YES;
                [label.topAnchor constraintEqualToAnchor:safe.topAnchor constant:48].active = YES;
                break;
            case ORRE_OVERLAY_BANNER:
                [label.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor].active = YES;
                [label.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor].active = YES;
                break;
            case ORRE_OVERLAY_REPLAY:
                [content.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor].active = YES;
                [content.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-12].active = YES;
                break;
            default:
                [label.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor].active = YES;
                [label.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12].active = YES;
                break;
        }
    }
}

- (void)updateExtensionOverlays {
    for (int panel = 0; panel < ORRE_OVERLAY_PANELS; ++panel) {
        char text[ORRE_OVERLAY_TEXT_CAPACITY];
        if (!orre_renderer_overlay_read(panel, text, &_overlayRevision[panel])) continue;
        NSString *value = [NSString stringWithUTF8String:text];
        NSMutableAttributedString *visible = [[NSMutableAttributedString alloc] initWithString:@""];
        if (panel == ORRE_OVERLAY_REPLAY) _replayProgress.hidden = YES;
        for (NSString *rawLine in [value componentsSeparatedByString:@"\n"]) {
            NSString *line = rawLine;
            if (panel == ORRE_OVERLAY_REPLAY && [line hasPrefix:@"\001bar "]) {
                NSScanner *scanner = [NSScanner scannerWithString:[line substringFromIndex:5]];
                NSInteger at, total;
                if ([scanner scanInteger:&at] && [scanner scanInteger:&total] && total > 0) {
                    _replayProgress.progress = float(MAX(0, MIN(at, total))) / float(total);
                    _replayProgress.hidden = NO;
                }
                continue;
            }
            UIColor *colour = UIColor.whiteColor;
            NSRange prefix = [line rangeOfString:@"#[0-9A-Fa-f]{6} " options:NSRegularExpressionSearch | NSAnchoredSearch];
            if (prefix.location != NSNotFound) {
                NSScanner *scanner = [NSScanner scannerWithString:[line substringWithRange:NSMakeRange(1, 6)]];
                unsigned rgb;
                if ([scanner scanHexInt:&rgb])
                    colour = [UIColor colorWithRed:(rgb >> 16) / 255.0 green:((rgb >> 8) & 255) / 255.0
                                             blue:(rgb & 255) / 255.0 alpha:1];
                line = [line substringFromIndex:NSMaxRange(prefix)];
            }
            if (visible.length)
                [visible appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"]];
            [visible appendAttributedString:[[NSAttributedString alloc] initWithString:line
                                                                            attributes:@{NSForegroundColorAttributeName: colour}]];
        }
        UILabel *label = _overlayLabels[panel];
        label.attributedText = visible;
        label.hidden = !visible.length;
    }
}

- (BOOL)startWithWindow:(OrreGuestWindow *)window {
    if(!NSThread.isMainThread || _running || glmtl::active() || !orre_renderer_memory_acquire(window)) return NO;
    glmtl::InitInfo info{};
    info.metalLayer=(__bridge void *)self.layer; info.vsync=1;
    if(!glmtl::init(info)) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
    if(!_scene.open()) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
    [self installExtensionOverlays];
    _running=YES;
    _tick=[OrreRendererTick new]; _tick.view=self;
    _displayLink=[CADisplayLink displayLinkWithTarget:_tick selector:@selector(tick:)];
    _displayLink.preferredFramesPerSecond=60;
    [_displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    return YES;
}
- (void)renderFrame {
    if(!NSThread.isMainThread) std::abort();
    if(!_running || !self.window || self.hidden || UIApplication.sharedApplication.applicationState!=UIApplicationStateActive) return;
    const double scale=self.window.screen.scale;
    const double width=self.bounds.size.width*scale, height=self.bounds.size.height*scale;
    if(!std::isfinite(width) || !std::isfinite(height) || width<1 || height<1 || width>8192 || height>8192) return;
    self.contentScaleFactor=scale;
    /* Macの画素検査と同じ自作三角形。原作ゲーム画面ではない。 */
    @autoreleasepool {
        if(!_scene.draw(static_cast<int>(width),static_cast<int>(height),false)) std::abort();
        glmtl::present();
        [self updateExtensionOverlays];
    }
}
- (void)stopRenderer {
    if(!NSThread.isMainThread) std::abort();
    if(!_running) return;
    [_displayLink invalidate]; _displayLink=nil; _tick=nil;
    for (UILabel *label in _overlayLabels) [label removeFromSuperview];
    _overlayLabels = nil;
    [_replayOverlay removeFromSuperview];
    _replayOverlay = nil;
    _replayProgress = nil;
    orre_renderer_overlay_clear();
    _scene.close();
    glmtl::shutdown();
    if(!orre_renderer_memory_release()) std::abort();
    _running=NO;
}
- (void)dealloc {
    if(_running && !NSThread.isMainThread) std::abort();
    [self stopRenderer];
}
@end
