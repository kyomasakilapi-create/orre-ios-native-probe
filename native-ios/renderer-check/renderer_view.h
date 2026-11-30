#import <UIKit/UIKit.h>
#include "guest_bridge.h"
/* 既存MTKViewとは別の描画面。全操作とpresentはメインスレッドに限定する。 */
@interface OrreExistingRendererView : UIView
- (BOOL)startWithWindow:(OrreGuestWindow *)window;
- (void)stopRenderer;
@end
