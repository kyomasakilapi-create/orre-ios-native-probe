#import "renderer_view.h"
#import <QuartzCore/CAMetalLayer.h>
#include "mtl/glmtl.h"
#include "synthetic_scene.h"
#include <cmath>
#include <cstdlib>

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
}
+ (Class)layerClass { return CAMetalLayer.class; }
- (BOOL)startWithWindow:(OrreGuestWindow *)window {
    if(!NSThread.isMainThread || _running || glmtl::active() || !orre_renderer_memory_acquire(window)) return NO;
    glmtl::InitInfo info{};
    info.metalLayer=(__bridge void *)self.layer; info.vsync=1;
    if(!glmtl::init(info)) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
    if(!_scene.open()) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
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
    }
}
- (void)stopRenderer {
    if(!NSThread.isMainThread) std::abort();
    if(!_running) return;
    [_displayLink invalidate]; _displayLink=nil; _tick=nil;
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
