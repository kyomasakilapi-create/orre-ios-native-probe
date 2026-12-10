#import <UIKit/UIKit.h>
#include "xd_pad.h"

FOUNDATION_EXPORT NSString *const OrreTouchHapticsSetting;

@interface OrreTouchView : UIView
@property(nonatomic, assign) OrreTouchPad *input;
@property(nonatomic, copy) void (^stateChanged)(OrreTouchPadSnapshot state);
- (void)setInputActive:(BOOL)active;
- (void)resetInput;
@end

FOUNDATION_EXPORT UIViewController *orre_create_xd_input_test_view(void);
FOUNDATION_EXPORT UIViewController *orre_create_xd_touch_settings_view(void);
