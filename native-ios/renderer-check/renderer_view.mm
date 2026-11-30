#import "renderer_view.h"
#import <QuartzCore/CAMetalLayer.h>
#include "mtl/glmtl.h"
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
    void (*_clearColor)(float,float,float,float);
    void (*_clear)(unsigned);
}
+ (Class)layerClass { return CAMetalLayer.class; }
- (BOOL)startWithWindow:(OrreGuestWindow *)window {
    if(!NSThread.isMainThread || _running || glmtl::active() || !orre_renderer_memory_acquire(window)) return NO;
    glmtl::InitInfo info{};
    info.metalLayer=(__bridge void *)self.layer; info.vsync=1;
    if(!glmtl::init(info)) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
    _clearColor=reinterpret_cast<decltype(_clearColor)>(glmtl::getProc("glClearColor"));
    _clear=reinterpret_cast<decltype(_clear)>(glmtl::getProc("glClear"));
    if(!_clearColor || !_clear) { glmtl::shutdown(); orre_renderer_memory_release(); return NO; }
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
    glmtl::setDefaultFramebufferSize(static_cast<int>(width),static_cast<int>(height));
    /* この段階の合成フレーム。原作GX/TEVの動作や原作ゲーム画面とは扱わない。 */
    _clearColor(0.04f,0.18f,0.28f,1.0f); _clear(0x00004000u);
    glmtl::present();
}
- (void)stopRenderer {
    if(!NSThread.isMainThread) std::abort();
    if(!_running) return;
    [_displayLink invalidate]; _displayLink=nil; _tick=nil;
    glmtl::shutdown();
    if(!orre_renderer_memory_release()) std::abort();
    _running=NO;
}
- (void)dealloc {
    if(_running && !NSThread.isMainThread) std::abort();
    [self stopRenderer];
}
@end
