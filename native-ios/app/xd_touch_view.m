#import "xd_touch_view.h"
#include "xd_touch_geometry.h"
#include <string.h>

NSString *const OrreTouchHapticsSetting = @"OrreTouchHaptics";
static NSString *const LayoutSetting = @"OrreTouchLayout";
static NSString *const OpacitySetting = @"OrreTouchOpacity";
static NSString *const MovementSetting = @"OrreTouchMovementDPad";
static BOOL useFloatingDPad(void) { return [NSUserDefaults.standardUserDefaults boolForKey:MovementSetting]; }
static UISegmentedControl *movementPicker(void) {
    UISegmentedControl *picker = [[UISegmentedControl alloc] initWithItems:@[@"スティック", @"十字キー"]];
    picker.selectedSegmentIndex = useFloatingDPad();
    picker.accessibilityLabel = @"移動操作";
    return picker;
}

static NSArray<NSString *> *layoutNames(void) { return @[@"右手", @"左手", @"両手"]; }
static NSArray<NSString *> *controlNames(void) {
    return @[@"L", @"Z", @"R", @"X", @"Y", @"START", @"✛", @"A", @"B", @"C", @""];
}

static NSUInteger currentLayout(void) {
    NSInteger value = [NSUserDefaults.standardUserDefaults integerForKey:LayoutSetting];
    return value >= 0 && value < OrreTouchLayoutCount ? (NSUInteger)value : OrreTouchRightHand;
}

static CGFloat controlOpacity(void) {
    NSNumber *value = [NSUserDefaults.standardUserDefaults objectForKey:OpacitySetting];
    return value ? MIN(1, MAX(0.25, value.doubleValue)) : 0.85;
}

@interface OrreTouchView ()
@property(nonatomic) BOOL editingLayout;
@property(nonatomic) BOOL floatingDPad;
@property(nonatomic, copy) void (^selectionChanged)(NSInteger index, CGFloat diameter);
- (void)loadLayout:(NSUInteger)layout;
- (void)applyOpacity;
- (void)resizeSelection:(CGFloat)diameter;
- (void)restoreLayout;
- (void)refreshSelection;
@end

static NSString *directionName(uint16_t held) {
    NSString *vertical = held & ORRE_PAD_UP ? @"↑" : held & ORRE_PAD_DOWN ? @"↓" : @"";
    NSString *horizontal = held & ORRE_PAD_LEFT ? @"←" : held & ORRE_PAD_RIGHT ? @"→" : @"";
    return (vertical.length || horizontal.length) ? [vertical stringByAppendingString:horizontal] : @"中立";
}

@implementation OrreTouchView {
    OrreTouchContacts _touches;
    CGRect _hits[OrreTouchRegionCount];
    OrreTouchPlacement _placements[OrreTouchRegionCount];
    NSUInteger _layout;
    NSInteger _selected;
    uintptr_t _editingTouch;
    CGPoint _dragOffset, _layoutOrigin;
    CGFloat _layoutScale;
    CGSize _lastSize;
    NSArray<UILabel *> *_caps;
    UIView *_knob, *_cKnob;
    UIImpactFeedbackGenerator *_feedback;
    uint16_t _displayedButtons;
    BOOL _active, _watchingOrientation;
    UIDeviceOrientation _orientation;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    self.multipleTouchEnabled = YES;
    self.clipsToBounds = YES;
    _selected = -1;
    self.backgroundColor = UIColor.secondarySystemBackgroundColor;
    NSMutableArray<UILabel *> *caps = [NSMutableArray array];
    for (NSString *name in controlNames()) {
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
    _knob = [UIView new];
    _cKnob = [UIView new];
    for (UIView *knob in @[_knob, _cKnob]) {
        knob.backgroundColor = UIColor.secondaryLabelColor;
        knob.userInteractionEnabled = NO;
        knob.hidden = YES;
        [self addSubview:knob];
    }
    _floatingDPad = useFloatingDPad();
    [self loadLayout:currentLayout()];
    [self applyOpacity];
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

- (NSString *)layoutKey {
    return [NSString stringWithFormat:@"OrreTouchPlacement.%lu", (unsigned long)_layout];
}

- (void)loadLayout:(NSUInteger)layout {
    _layout = layout;
    _selected = -1;
    _editingTouch = 0;
    orre_touch_default_layout((unsigned)_layout, _placements);
    NSArray *saved = [NSUserDefaults.standardUserDefaults arrayForKey:[self layoutKey]];
    if (saved.count == OrreTouchRegionCount) {
        OrreTouchPlacement placements[OrreTouchRegionCount];
        BOOL valid = YES;
        for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
            NSArray *entry = saved[i];
            if (![entry isKindOfClass:NSArray.class] || [entry count] != 3 ||
                ![entry[0] isKindOfClass:NSNumber.class] || ![entry[1] isKindOfClass:NSNumber.class] ||
                ![entry[2] isKindOfClass:NSNumber.class]) {
                valid = NO;
                break;
            }
            placements[i] = (OrreTouchPlacement){[entry[0] doubleValue], [entry[1] doubleValue],
                                               [entry[2] doubleValue]};
        }
        for (NSUInteger i = 0; valid && i < OrreTouchRegionCount; ++i)
            valid = orre_touch_placement_fits(placements, (unsigned)i, placements[i]);
        if (valid) memcpy(_placements, placements, sizeof _placements);
    }
    [self resetInput];
    [self setNeedsLayout];
    if (self.selectionChanged) self.selectionChanged(-1, 0);
}

- (void)saveLayout {
    NSMutableArray *saved = [NSMutableArray arrayWithCapacity:OrreTouchRegionCount];
    for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
        OrreTouchPlacement p = _placements[i];
        [saved addObject:@[@(p.x), @(p.y), @(p.diameter)]];
    }
    [NSUserDefaults.standardUserDefaults setObject:saved forKey:[self layoutKey]];
}

- (void)setFloatingDPad:(BOOL)floatingDPad {
    if (_floatingDPad == floatingDPad) return;
    _floatingDPad = floatingDPad;
    [self resetInput];
}

- (void)applyOpacity {
    for (UILabel *cap in _caps) cap.alpha = controlOpacity();
    _knob.alpha = _cKnob.alpha = controlOpacity();
}

- (void)refreshSelection {
    if (self.selectionChanged)
        self.selectionChanged(_selected, _selected < 0 ? 0 : _placements[_selected].diameter);
}

- (void)restoreLayout {
    [NSUserDefaults.standardUserDefaults removeObjectForKey:[self layoutKey]];
    [self loadLayout:_layout];
}

- (void)resizeSelection:(CGFloat)diameter {
    if (_selected < 0) return;
    OrreTouchPlacement proposed = _placements[_selected];
    proposed.diameter = diameter;
    if (!orre_touch_placement_fits(_placements, (unsigned)_selected, proposed)) return;
    _placements[_selected] = proposed;
    [self saveLayout];
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGSize size = self.bounds.size;
    if (!CGSizeEqualToSize(_lastSize, size)) {
        _lastSize = size;
        _editingTouch = 0;
        [self resetInput];
    }
    _layoutScale = MIN(size.width / OrreTouchLayoutWidth, size.height / OrreTouchLayoutHeight);
    _layoutOrigin = CGPointMake((size.width - OrreTouchLayoutWidth * _layoutScale) / 2,
                               size.height - OrreTouchLayoutHeight * _layoutScale);
    for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
        OrreTouchPlacement p = _placements[i];
        CGFloat d = p.diameter * _layoutScale;
        _hits[i] = CGRectMake(_layoutOrigin.x + p.x * _layoutScale - d / 2,
                             _layoutOrigin.y + p.y * _layoutScale - d / 2, d, d);
        UILabel *cap = _caps[i];
        CGFloat fontSize = i == OrreTouchAIndex || i == OrreTouchBIndex || i == OrreTouchDPadIndex ? 25 : 14;
        cap.font = [UIFont systemFontOfSize:MAX(8, fontSize * _layoutScale) weight:UIFontWeightSemibold];
        cap.layer.borderWidth = _editingLayout && i == _selected ? 2 : 0;
        cap.layer.borderColor = UIColor.systemBlueColor.CGColor;
        cap.frame = CGRectInset(_hits[i], 2 * _layoutScale, 2 * _layoutScale);
        cap.layer.cornerRadius = i == OrreTouchDPadIndex || i == OrreTouchStartIndex ||
            i == OrreTouchLIndex || i == OrreTouchRIndex ? 10 * _layoutScale : cap.bounds.size.width / 2;
    }
    [self displayState:orre_touch_contacts_state(&_touches)];
}

- (void)displayStick:(NSUInteger)index knob:(UIView *)knob x:(int8_t)x y:(int8_t)y {
    CGRect rect = _hits[index];
    CGFloat diameter = CGRectGetWidth(rect) - 4 * _layoutScale;
    CGPoint center = CGPointMake(CGRectGetMidX(rect), CGRectGetMidY(rect));
    BOOL dragging = NO;
    for (unsigned i = 0; i < OrreTouchCapacity; ++i) {
        const OrreTouchContact *contact = &_touches.contacts[i];
        if (contact->id && contact->region == OrreTouchRegions[index]) {
            center = CGPointMake(contact->origin_x, contact->origin_y);
            dragging = YES;
            break;
        }
    }
    UILabel *base = _caps[index];
    base.center = center;
    base.layer.borderWidth = _editingLayout && index == _selected ? 2 : 1;
    base.layer.borderColor = (_editingLayout && index == _selected ? UIColor.systemBlueColor : UIColor.separatorColor).CGColor;
    if (index == OrreTouchCIndex) base.text = dragging ? @"" : @"C";
    if (index == OrreTouchStickIndex) {
        uint16_t sector = orre_touch_direction(x, -y);
        base.text = _floatingDPad ? (sector ? directionName(sector) : @"✛") : @"";
    }
    if (dragging) [self bringSubviewToFront:base];
    const CGFloat knobDiameter = MAX(0, diameter * 0.30);
    knob.bounds = CGRectMake(0, 0, knobDiameter, knobDiameter);
    knob.layer.cornerRadius = knobDiameter / 2;
    knob.hidden = !dragging || (index == OrreTouchStickIndex && _floatingDPad);
    knob.center = CGPointMake(center.x + x * diameter / 360, center.y - y * diameter / 360);
    if (dragging) [self bringSubviewToFront:knob];
}

- (void)displayState:(OrreTouchPadSnapshot)state {
    for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
        const uint16_t mask = i == OrreTouchDPadIndex ? ORRE_PAD_UP | ORRE_PAD_DOWN | ORRE_PAD_LEFT | ORRE_PAD_RIGHT :
            OrreTouchRegions[i];
        UILabel *cap = _caps[i];
        UIColor *base = i == OrreTouchAIndex ? [UIColor.systemBlueColor colorWithAlphaComponent:0.26]
            : UIColor.tertiarySystemFillColor;
        cap.backgroundColor = state.buttons & mask ? UIColor.systemBlueColor : base;
        cap.textColor = state.buttons & mask ? UIColor.whiteColor : UIColor.labelColor;
        if (i == OrreTouchDPadIndex) cap.text = state.buttons & mask ? directionName(state.buttons) : @"✛";
    }
    [self displayStick:OrreTouchStickIndex knob:_knob x:state.x y:state.y];
    [self displayStick:OrreTouchCIndex knob:_cKnob x:state.cx y:state.cy];
    _displayedButtons = state.buttons;
}

- (void)publishCancelled:(BOOL)cancelled {
    OrreTouchPadSnapshot state = orre_touch_contacts_state(&_touches);
    BOOL pressed = (state.buttons & ~_displayedButtons) != 0;
    if (self.input) orre_touch_pad_set_state(self.input, state, cancelled);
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
    if (_editingLayout) {
        if (_editingTouch) return;
        UITouch *touch = touches.anyObject;
        CGPoint point = [touch locationInView:self];
        _selected = -1;
        for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
            if (!CGRectContainsPoint(_hits[i], point)) continue;
            _selected = (NSInteger)i;
            _editingTouch = (uintptr_t)(__bridge void *)touch;
            _dragOffset = CGPointMake(point.x - CGRectGetMidX(_hits[i]), point.y - CGRectGetMidY(_hits[i]));
            break;
        }
        [self setNeedsLayout];
        [self refreshSelection];
        return;
    }
    if (!_active) return;
    for (UITouch *touch in touches) {
        CGPoint point = [touch locationInView:self];
        for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
            if (!CGRectContainsPoint(_hits[i], point)) continue;
            CGPoint origin = i == OrreTouchDPadIndex ? CGPointMake(CGRectGetMidX(_hits[i]), CGRectGetMidY(_hits[i])) : point;
            OrreTouchContact *contact = orre_touch_begin_contact(&_touches, (uintptr_t)(__bridge void *)touch,
                OrreTouchRegions[i], origin.x, origin.y);
            if (contact) orre_touch_contact_move(contact, point.x, point.y, 1);
            break;
        }
    }
    [self publishCancelled:NO];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    (void)event;
    if (_editingLayout) {
        for (UITouch *touch in touches) {
            if ((uintptr_t)(__bridge void *)touch != _editingTouch || _selected < 0 || !_layoutScale) continue;
            CGPoint point = [touch locationInView:self];
            OrreTouchPlacement proposed = _placements[_selected];
            const CGFloat r = proposed.diameter / 2;
            proposed.x = MIN(OrreTouchLayoutWidth - r, MAX(r, (point.x - _dragOffset.x - _layoutOrigin.x) / _layoutScale));
            proposed.y = MIN(OrreTouchLayoutHeight - r, MAX(r, (point.y - _dragOffset.y - _layoutOrigin.y) / _layoutScale));
            if (orre_touch_placement_fits(_placements, (unsigned)_selected, proposed)) {
                _placements[_selected] = proposed;
                [self setNeedsLayout];
            }
        }
        return;
    }
    if (!_active) return;
    for (UITouch *touch in touches) {
        OrreTouchContact *contact = orre_touch_find_contact(&_touches, (uintptr_t)(__bridge void *)touch);
        if (!contact) continue;
        CGPoint point = [touch locationInView:self];
        for (NSUInteger i = 0; i < OrreTouchRegionCount; ++i) {
            if (OrreTouchRegions[i] != contact->region) continue;
            if (i == OrreTouchStickIndex && _floatingDPad)
                orre_touch_move_floating_dpad(contact, point.x, point.y);
            else
                orre_touch_contact_move(contact, point.x, point.y, CGRectContainsPoint(_hits[i], point));
            break;
        }
    }
    [self publishCancelled:NO];
}

- (void)removeTouches:(NSSet<UITouch *> *)touches cancelled:(BOOL)cancelled {
    for (UITouch *touch in touches) {
        uintptr_t touchID = (uintptr_t)(__bridge void *)touch;
        if (_editingLayout) {
            if (touchID == _editingTouch) {
                _editingTouch = 0;
                [self saveLayout];
            }
        } else {
            OrreTouchContact *contact = orre_touch_find_contact(&_touches, touchID);
            if (contact) *contact = (OrreTouchContact){0};
        }
    }
    if (!_editingLayout) [self publishCancelled:cancelled];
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

@interface OrreTouchSettingsController : UIViewController
@end

@implementation OrreTouchSettingsController {
    OrreTouchView *_preview;
    UISlider *_size;
    UISegmentedControl *_mode;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"操作の設定";
    self.view.backgroundColor = UIColor.systemBackgroundColor;

    _mode = [[UISegmentedControl alloc] initWithItems:layoutNames()];
    _mode.selectedSegmentIndex = currentLayout();
    _mode.accessibilityLabel = @"操作の配置";
    [_mode addTarget:self action:@selector(changeLayout:) forControlEvents:UIControlEventValueChanged];

    UISlider *opacity = [UISlider new];
    opacity.minimumValue = 0.25;
    opacity.maximumValue = 1;
    opacity.value = controlOpacity();
    opacity.accessibilityLabel = @"ボタンの不透明度";
    [opacity addTarget:self action:@selector(changeOpacity:) forControlEvents:UIControlEventValueChanged];

    _size = [UISlider new];
    _size.minimumValue = 36;
    _size.maximumValue = 126;
    _size.enabled = NO;
    _size.accessibilityLabel = @"選んだ操作の大きさ";
    [_size addTarget:self action:@selector(changeSize:) forControlEvents:UIControlEventValueChanged];
    [_size addTarget:self action:@selector(finishResize) forControlEvents:
        UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];

    UIButton *reset = [UIButton buttonWithType:UIButtonTypeSystem];
    [reset setTitle:@"初期配置に戻す" forState:UIControlStateNormal];
    [reset addTarget:self action:@selector(resetLayout) forControlEvents:UIControlEventTouchUpInside];

    UISegmentedControl *movement = movementPicker();
    [movement addTarget:self action:@selector(changeMovement:) forControlEvents:UIControlEventValueChanged];
    UIStackView *settings = [[UIStackView alloc] initWithArrangedSubviews:@[_mode, movement,
        [self row:@"不透明度" slider:opacity], [self row:@"大きさ" slider:_size], reset]];
    settings.axis = UILayoutConstraintAxisVertical;
    settings.spacing = 8;
    settings.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:settings];

    _preview = [OrreTouchView new];
    _preview.editingLayout = YES;
    _preview.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_preview];
    __weak OrreTouchSettingsController *weakSelf = self;
    _preview.selectionChanged = ^(NSInteger index, CGFloat diameter) {
        [weakSelf selectControl:index diameter:diameter];
    };

    UILabel *hint = [UILabel new];
    hint.text = @"下の操作をドラッグして移動";
    hint.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    hint.textColor = UIColor.secondaryLabelColor;
    [settings addArrangedSubview:hint];
    UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [settings.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
        [settings.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
        [settings.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        [_preview.topAnchor constraintEqualToAnchor:settings.bottomAnchor constant:8],
        [_preview.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:6],
        [_preview.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-6],
        [_preview.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor]
    ]];
}

- (UIStackView *)row:(NSString *)title slider:(UISlider *)slider {
    UILabel *label = [UILabel new];
    label.text = title;
    [label setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    UIStackView *row = [[UIStackView alloc] initWithArrangedSubviews:@[label, slider]];
    row.spacing = 16;
    row.alignment = UIStackViewAlignmentCenter;
    return row;
}

- (void)selectControl:(NSInteger)index diameter:(CGFloat)diameter {
    _size.enabled = index >= 0;
    if (index >= 0) _size.value = diameter;
}

- (void)changeLayout:(UISegmentedControl *)sender {
    [NSUserDefaults.standardUserDefaults setInteger:sender.selectedSegmentIndex forKey:LayoutSetting];
    [_preview loadLayout:currentLayout()];
}

- (void)changeMovement:(UISegmentedControl *)sender {
    [NSUserDefaults.standardUserDefaults setBool:sender.selectedSegmentIndex == 1 forKey:MovementSetting];
    _preview.floatingDPad = useFloatingDPad();
}

- (void)changeOpacity:(UISlider *)sender {
    [NSUserDefaults.standardUserDefaults setDouble:sender.value forKey:OpacitySetting];
    [_preview applyOpacity];
}

- (void)changeSize:(UISlider *)sender {
    [_preview resizeSelection:sender.value];
}

- (void)finishResize {
    [_preview refreshSelection];
}

- (void)resetLayout {
    [_preview restoreLayout];
}

@end

UIViewController *orre_create_xd_touch_settings_view(void) { return [OrreTouchSettingsController new]; }

@interface OrreInputTestController : UIViewController
@end

@implementation OrreInputTestController {
    OrreTouchView *_controls;
    OrreTouchPad *_input;
    UILabel *_values;
    UISegmentedControl *_mode, *_movement;
    uint16_t _seen[OrreTouchLayoutCount], _seenStick[OrreTouchLayoutCount], _seenC[OrreTouchLayoutCount];
    BOOL _visible;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    orre_touch_pad_close(_input);
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"入力テスト";
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"操作の設定"
        style:UIBarButtonItemStylePlain target:self action:@selector(openSettings)];
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    _input = orre_touch_pad_open();
    _values = [UILabel new];
    _values.numberOfLines = 0;
    _values.font = [UIFont monospacedDigitSystemFontOfSize:14 weight:UIFontWeightRegular];
    _values.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_values];
    _mode = [[UISegmentedControl alloc] initWithItems:layoutNames()];
    _mode.selectedSegmentIndex = currentLayout();
    _mode.accessibilityLabel = @"テストする配置";
    [_mode addTarget:self action:@selector(changeTestLayout) forControlEvents:UIControlEventValueChanged];
    _mode.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_mode];
    _movement = movementPicker();
    _movement.translatesAutoresizingMaskIntoConstraints = NO;
    [_movement addTarget:self action:@selector(changeTestMovement) forControlEvents:UIControlEventValueChanged];
    [self.view addSubview:_movement];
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
        [_mode.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
        [_mode.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
        [_mode.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-12],
        [_movement.topAnchor constraintEqualToAnchor:_mode.bottomAnchor constant:8],
        [_movement.leadingAnchor constraintEqualToAnchor:_mode.leadingAnchor],
        [_movement.trailingAnchor constraintEqualToAnchor:_mode.trailingAnchor],
        [_values.topAnchor constraintEqualToAnchor:_movement.bottomAnchor constant:8],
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

- (void)openSettings {
    [self.navigationController pushViewController:orre_create_xd_touch_settings_view() animated:YES];
}

- (void)changeTestLayout {
    [_controls loadLayout:(NSUInteger)_mode.selectedSegmentIndex];
}

- (void)changeTestMovement {
    _seenStick[_mode.selectedSegmentIndex] = 0;
    _controls.floatingDPad = _movement.selectedSegmentIndex == 1;
}

- (void)showState:(OrreTouchPadSnapshot)state {
    if (!_input) {
        _values.text = @"入力を初期化できません。";
        return;
    }
    const NSUInteger layout = (NSUInteger)_mode.selectedSegmentIndex;
    const uint16_t directions = ORRE_PAD_UP | ORRE_PAD_DOWN | ORRE_PAD_LEFT | ORRE_PAD_RIGHT;
    const NSUInteger indices[] = {OrreTouchLIndex, OrreTouchZIndex, OrreTouchRIndex, OrreTouchStartIndex,
        OrreTouchXIndex, OrreTouchYIndex, OrreTouchAIndex, OrreTouchBIndex};
    OrrePadSample sample = orre_touch_pad_sample(_input, NULL, 1);
    orre_touch_pad_latched(_input);
    _seen[layout] |= sample.buttons;
    if (sample.touch_stick && hypot(sample.stick_x, sample.stick_y) >= 64)
        _seenStick[layout] |= orre_touch_direction(sample.stick_x, -sample.stick_y);
    if (sample.touch_substick && hypot(sample.substick_x, sample.substick_y) >= 64)
        _seenC[layout] |= orre_touch_direction(sample.substick_x, -sample.substick_y);
    NSMutableString *buttons = [NSMutableString string];
    BOOL complete = (_seen[layout] & directions) == directions && _seenStick[layout] == directions &&
        _seenC[layout] == directions;
    NSArray<NSString *> *names = controlNames();
    for (NSUInteger i = 0; i < sizeof indices / sizeof indices[0]; ++i) {
        NSUInteger index = indices[i];
        uint16_t mask = OrreTouchRegions[index];
        BOOL seen = (_seen[layout] & mask) != 0;
        complete &= seen;
        [buttons appendFormat:@"%@ %@%@", names[index], state.buttons & mask ? @"●" : seen ? @"✓" : @"○",
            i == 3 ? @"\n" : @"  "];
    }
    _values.text = [NSString stringWithFormat:@"%@　十字 %@\nスティック X %+d  Y %+d　C X %+d  Y %+d\n%@\n強制解除 %u件",
        complete ? @"全入力確認済み" : @"全ボタンと両スティックの4方向を確認",
        directionName(state.buttons), sample.stick_x, sample.stick_y, sample.substick_x, sample.substick_y, buttons, state.forced_releases];
}

- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    _mode.selectedSegmentIndex = currentLayout();
    _movement.selectedSegmentIndex = useFloatingDPad();
    _controls.floatingDPad = useFloatingDPad();
    [_controls loadLayout:currentLayout()];
    [_controls applyOpacity];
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
