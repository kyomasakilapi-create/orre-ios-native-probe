#import "xd_touch_view.h"
#include "xd_touch_geometry.h"

NSString *const OrreTouchHapticsSetting = @"OrreTouchHaptics";
enum { SmallButtons = 6, RegionCount = 10, DPadIndex = 6, AIndex = 7, BIndex = 8, StickIndex = 9 };
static const uint16_t Regions[] = { ORRE_PAD_L, ORRE_PAD_Z, ORRE_PAD_R, ORRE_PAD_X, ORRE_PAD_Y, ORRE_PAD_START,
    OrreTouchDPad, ORRE_PAD_A, ORRE_PAD_B, OrreTouchStick };

static NSString *directionName(uint16_t held) {
    NSString *vertical = held & ORRE_PAD_UP ? @"↑" : held & ORRE_PAD_DOWN ? @"↓" : @"";
    NSString *horizontal = held & ORRE_PAD_LEFT ? @"←" : held & ORRE_PAD_RIGHT ? @"→" : @"";
    return (vertical.length || horizontal.length) ? [vertical stringByAppendingString:horizontal] : @"中立";
}

@implementation OrreTouchView {
    OrreTouchContacts _touches;
    CGRect _hits[RegionCount];
    CGSize _lastSize;
    NSArray<UILabel *> *_caps;
    UILabel *_stickBase;
    UIView *_knob;
    UIImpactFeedbackGenerator *_feedback;
    uint16_t _displayedButtons;
    BOOL _active, _watchingOrientation;
    UIDeviceOrientation _orientation;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    self.multipleTouchEnabled = YES;
    self.backgroundColor = UIColor.secondarySystemBackgroundColor;
    NSMutableArray<UILabel *> *caps = [NSMutableArray array];
    for (NSString *name in @[@"L", @"Z", @"R", @"X", @"Y", @"START", @"✛", @"A", @"B", @"移動"]) {
        UILabel *cap = [UILabel new];
        cap.text = name;
        cap.textAlignment = NSTextAlignmentCenter;
        cap.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
        cap.backgroundColor = UIColor.tertiarySystemFillColor;
        cap.clipsToBounds = YES;
        cap.layer.cornerRadius = 12;
        [self addSubview:cap];
        [caps addObject:cap];
    }
    _caps = [caps copy];
    _stickBase = _caps[StickIndex];
    _knob = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 28, 28)];
    _knob.layer.cornerRadius = 14;
    _knob.backgroundColor = UIColor.secondaryLabelColor;
    _knob.userInteractionEnabled = NO;
    _knob.hidden = YES;
    [self addSubview:_knob];
    _feedback = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    return self;
}

- (void)didMoveToWindow {
    [super didMoveToWindow];
    if (self.window && !_watchingOrientation) {
        _watchingOrientation = YES;
        [UIDevice.currentDevice beginGeneratingDeviceOrientationNotifications];
        _orientation = UIDevice.currentDevice.orientation;
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(orientationChanged:)
            name:UIDeviceOrientationDidChangeNotification object:nil];
    } else if (!self.window && _watchingOrientation) {
        [self stopWatchingOrientation];
    }
}

- (void)stopWatchingOrientation {
    [NSNotificationCenter.defaultCenter removeObserver:self name:UIDeviceOrientationDidChangeNotification object:nil];
    [UIDevice.currentDevice endGeneratingDeviceOrientationNotifications];
    _watchingOrientation = NO;
}

- (void)dealloc {
    if (_watchingOrientation) [self stopWatchingOrientation];
}

- (void)orientationChanged:(NSNotification *)notification {
    (void)notification;
    UIDeviceOrientation next = UIDevice.currentDevice.orientation;
    if (!UIDeviceOrientationIsValidInterfaceOrientation(next) || _orientation == next) return;
    _orientation = next;
    [self resetInput];
}

- (void)setInputActive:(BOOL)active {
    if (!active) {
        _active = NO;
        [self resetInput];
    } else if (!_active) {
        _active = YES;
        if (self.input) orre_touch_pad_set_active(self.input, 1);
    }
}

- (void)resetInput {
    _touches = (OrreTouchContacts){0};
    if (self.input) {
        orre_touch_pad_set_active(self.input, 0);
        if (_active) orre_touch_pad_set_active(self.input, 1);
    }
    [self displayState:(OrreTouchPadSnapshot){0}];
    if (self.stateChanged) self.stateChanged(orre_touch_pad_snapshot(self.input));
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGSize size = self.bounds.size;
    if (!CGSizeEqualToSize(_lastSize, size)) {
        _lastSize = size;
        [self resetInput];
    }

    // Points for minimum targets and fractions for placement are kept together for future layout settings.
    const CGFloat inset = 12, smallHit = 44, smallVisual = 34, topHeight = 96;
    const CGFloat dpadSide = 86, stickFraction = 0.53, actionSpacing = 8;
    const CGFloat w = size.width, h = size.height;
    const CGFloat dpadLeft = w - inset - dpadSide;
    const CGFloat column = MAX(smallHit, (dpadLeft - inset - 8) / 3);
    for (NSUInteger i = 0; i < SmallButtons; ++i)
        _hits[i] = CGRectMake(inset + (i % 3) * column, 4 + (i / 3) * 44, column, smallHit);
    _hits[DPadIndex] = CGRectMake(dpadLeft, 4, dpadSide, 88);
    const CGFloat split = w * stickFraction;
    const CGFloat actionWidth = MIN(88, MAX(44, (w - split - inset - actionSpacing) / 2));
    const CGFloat actionHeight = MIN(88, MAX(44, h - topHeight - 4));
    const CGFloat actionY = topHeight + MAX(0, (h - topHeight - actionHeight) * 0.44);
    _hits[AIndex] = CGRectMake(w - inset - actionWidth, actionY, actionWidth, actionHeight);
    _hits[BIndex] = CGRectOffset(_hits[AIndex], -actionWidth - actionSpacing, 0);
    _hits[StickIndex] = CGRectMake(0, topHeight, MAX(44, CGRectGetMinX(_hits[BIndex]) - 4), MAX(44, h - topHeight));
    for (NSUInteger i = 0; i < StickIndex; ++i) {
        CGRect rect = _hits[i];
        CGFloat padX = i < SmallButtons ? MAX(4, (rect.size.width - 49) / 2) : 4;
        CGFloat padY = i < SmallButtons ? (smallHit - smallVisual) / 2 : 4;
        _caps[i].frame = CGRectInset(rect, padX, padY);
        if (i == AIndex || i == BIndex) {
            _caps[i].font = [UIFont systemFontOfSize:25 weight:UIFontWeightBold];
            _caps[i].layer.cornerRadius = MIN(rect.size.width, rect.size.height) / 2 - 4;
        } else if (i == DPadIndex) {
            _caps[i].font = [UIFont systemFontOfSize:30 weight:UIFontWeightSemibold];
        }
    }
    [self displayState:orre_touch_contacts_state(&_touches)];
}

- (void)displayState:(OrreTouchPadSnapshot)state {
    for (NSUInteger i = 0; i < StickIndex; ++i) {
        const uint16_t mask = i == DPadIndex ? ORRE_PAD_UP | ORRE_PAD_DOWN | ORRE_PAD_LEFT | ORRE_PAD_RIGHT : Regions[i];
        UILabel *cap = _caps[i];
        cap.backgroundColor = state.buttons & mask ? UIColor.systemBlueColor : UIColor.tertiarySystemFillColor;
        cap.textColor = state.buttons & mask ? UIColor.whiteColor : UIColor.labelColor;
        if (i == DPadIndex) cap.text = state.buttons & mask ? directionName(state.buttons) : @"✛";
    }
    CGPoint center = CGPointMake(CGRectGetMidX(_hits[StickIndex]), CGRectGetMidY(_hits[StickIndex]));
    BOOL dragging = NO;
    for (unsigned i = 0; i < OrreTouchCapacity; ++i) {
        const OrreTouchContact *contact = &_touches.contacts[i];
        if (contact->id && contact->region == OrreTouchStick) {
            center = CGPointMake(contact->origin_x, contact->origin_y);
            dragging = YES;
            break;
        }
    }
    CGFloat diameter = MIN(98, MAX(44, CGRectGetHeight(_hits[StickIndex]) - 8));
    _stickBase.bounds = CGRectMake(0, 0, diameter, diameter);
    _stickBase.center = center;
    _stickBase.layer.cornerRadius = diameter / 2;
    _stickBase.text = dragging ? @"" : @"移動";
    _knob.hidden = !dragging;
    _knob.center = CGPointMake(center.x + state.x * 0.24, center.y - state.y * 0.24);
    _displayedButtons = state.buttons;
}

- (void)publishCancelled:(BOOL)cancelled {
    OrreTouchPadSnapshot state = orre_touch_contacts_state(&_touches);
    BOOL pressed = (state.buttons & ~_displayedButtons) != 0;
    if (self.input) orre_touch_pad_set_state(self.input, state.buttons, state.x, state.y, state.stick_held, cancelled);
    [self displayState:state];
    if (pressed && !cancelled &&
        (![NSUserDefaults.standardUserDefaults objectForKey:OrreTouchHapticsSetting] ||
         [NSUserDefaults.standardUserDefaults boolForKey:OrreTouchHapticsSetting])) {
        [_feedback impactOccurred];
        [_feedback prepare];
    }
    if (self.stateChanged) self.stateChanged(orre_touch_pad_snapshot(self.input));
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (!_active) return;
    for (UITouch *touch in touches) {
        CGPoint point = [touch locationInView:self];
        for (NSUInteger i = 0; i < RegionCount; ++i) {
            if (!CGRectContainsPoint(_hits[i], point)) continue;
            CGPoint origin = i == DPadIndex ? CGPointMake(CGRectGetMidX(_hits[i]), CGRectGetMidY(_hits[i])) : point;
            OrreTouchContact *contact = orre_touch_begin_contact(&_touches, (uintptr_t)(__bridge void *)touch,
                Regions[i], origin.x, origin.y);
            if (contact) orre_touch_contact_move(contact, point.x, point.y, 1);
            break;
        }
    }
    [self publishCancelled:NO];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (!_active) return;
    for (UITouch *touch in touches) {
        OrreTouchContact *contact = orre_touch_find_contact(&_touches, (uintptr_t)(__bridge void *)touch);
        if (!contact) continue;
        CGPoint point = [touch locationInView:self];
        for (NSUInteger i = 0; i < RegionCount; ++i) {
            if (Regions[i] != contact->region) continue;
            orre_touch_contact_move(contact, point.x, point.y, CGRectContainsPoint(_hits[i], point));
            break;
        }
    }
    [self publishCancelled:NO];
}

- (void)removeTouches:(NSSet<UITouch *> *)touches cancelled:(BOOL)cancelled {
    for (UITouch *touch in touches) {
        OrreTouchContact *contact = orre_touch_find_contact(&_touches, (uintptr_t)(__bridge void *)touch);
        if (contact) *contact = (OrreTouchContact){0};
    }
    [self publishCancelled:cancelled];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    [self removeTouches:touches cancelled:NO];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    [self removeTouches:touches cancelled:YES];
}

@end

@interface OrreInputTestController : UIViewController
@end

@implementation OrreInputTestController {
    OrreTouchView *_controls;
    OrreTouchPad *_input;
    UILabel *_values;
    BOOL _visible;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    orre_touch_pad_close(_input);
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"入力テスト";
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    _input = orre_touch_pad_open();
    _values = [UILabel new];
    _values.numberOfLines = 0;
    _values.font = [UIFont monospacedDigitSystemFontOfSize:14 weight:UIFontWeightRegular];
    _values.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_values];
    _controls = [OrreTouchView new];
    _controls.input = _input;
    _controls.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_controls];
    __weak OrreInputTestController *weakSelf = self;
    _controls.stateChanged = ^(OrreTouchPadSnapshot state) { [weakSelf showState:state]; };
    [self showState:(OrreTouchPadSnapshot){0}];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    NSLayoutConstraint *half = [_controls.heightAnchor constraintEqualToAnchor:safe.heightAnchor multiplier:0.5];
    half.priority = UILayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[
        [_values.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
        [_values.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
        [_values.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12],
        [_values.bottomAnchor constraintLessThanOrEqualToAnchor:_controls.topAnchor],
        [_controls.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [_controls.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [_controls.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
        [_controls.heightAnchor constraintGreaterThanOrEqualToConstant:148], half
    ]];
    NSNotificationCenter *events = NSNotificationCenter.defaultCenter;
    [events addObserver:self selector:@selector(inputResigned:) name:UIApplicationWillResignActiveNotification object:nil];
    [events addObserver:self selector:@selector(inputResigned:) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [events addObserver:self selector:@selector(inputResumed:) name:UIApplicationDidBecomeActiveNotification object:nil];
}

- (void)showState:(OrreTouchPadSnapshot)state {
    if (!_input) {
        _values.text = @"入力を初期化できません。";
        return;
    }
    NSMutableString *buttons = [NSMutableString string];
    NSArray<NSString *> *names = @[@"L", @"Z", @"R", @"X", @"Y", @"START", @"A", @"B"];
    for (NSUInteger i = 0; i < names.count; ++i) {
        NSUInteger index = i < SmallButtons ? i : i + 1;
        [buttons appendFormat:@"%@ %@%@", names[i], state.buttons & Regions[index] ? @"●" : @"○", i == 3 ? @"\n" : @"  "];
    }
    _values.text = [NSString stringWithFormat:@"メイン X %+d   Y %+d\nC X 0   Y 0\n十字キー %@\n%@\n押しっぱなし検出 %u件",
        state.x, state.y, directionName(state.buttons), buttons, state.forced_releases];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    _visible = YES;
    [_controls setInputActive:UIApplication.sharedApplication.applicationState == UIApplicationStateActive];
}

- (void)viewWillDisappear:(BOOL)animated {
    [super viewWillDisappear:animated];
    _visible = NO;
    [_controls setInputActive:NO];
}

- (void)inputResigned:(NSNotification *)notification {
    (void)notification;
    [_controls setInputActive:NO];
}

- (void)inputResumed:(NSNotification *)notification {
    (void)notification;
    [_controls setInputActive:_visible];
}

@end

UIViewController *orre_create_xd_input_test_view(void) { return [OrreInputTestController new]; }
