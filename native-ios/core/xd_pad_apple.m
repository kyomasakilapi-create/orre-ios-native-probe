#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#import "xd_pad.h"
#include <math.h>

@interface OrreApplePad : NSObject {
@public
    GCController *_controllers[ORRE_PAD_PORTS];
    CHHapticEngine *_engines[ORRE_PAD_PORTS];
    id<CHHapticAdvancedPatternPlayer> _motors[ORRE_PAD_PORTS];
}
@end

@implementation OrreApplePad
@end

static int8_t stick(float value) {
    return (int8_t)lroundf(fmaxf(-1, fminf(1, value)) * 127.0f);
}

static uint8_t pressure(float value) {
    return (uint8_t)lroundf(fmaxf(0, fminf(1, value)) * 255.0f);
}

static void stop(OrreApplePad *pad, unsigned port) {
    [pad->_motors[port] stopAtTime:CHHapticTimeImmediate error:NULL];
    pad->_motors[port] = nil;
}

static void read_controllers(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    (void)polling;
    @autoreleasepool {
        OrreApplePad *pad = (__bridge OrreApplePad *)context;
        NSArray<GCController *> *available = [GCController controllers];
        for (unsigned port = 0; port < ORRE_PAD_PORTS; ++port) {
            GCController *previous = pad->_controllers[port];
            if (previous && ![available containsObject:previous]) {
                stop(pad, port);
                pad->_engines[port] = nil;
                pad->_controllers[port] = nil;
            }
        }
        // 割当済みの端子は、別のコントローラーを抜き差ししても維持する。
        for (GCController *controller in available) {
            if (!controller.extendedGamepad) continue;
            unsigned free_port = ORRE_PAD_PORTS;
            int assigned = 0;
            for (unsigned port = 0; port < ORRE_PAD_PORTS; ++port) {
                if (pad->_controllers[port] == controller) assigned = 1;
                if (!pad->_controllers[port] && free_port == ORRE_PAD_PORTS) free_port = port;
            }
            if (!assigned && free_port < ORRE_PAD_PORTS) pad->_controllers[free_port] = controller;
        }
        for (unsigned port = 0; port < ORRE_PAD_PORTS; ++port) {
            GCController *controller = pad->_controllers[port];
            GCExtendedGamepad *gamepad = controller.extendedGamepad;
            if (!gamepad) continue;
            GCControllerDirectionPad *dpad = gamepad.dpad;
            OrrePadSample *sample = &samples[port];
            sample->connected = 1;
            sample->rumble = controller.haptics != nil;
            sample->stick_x = stick(gamepad.leftThumbstick.xAxis.value);
            sample->stick_y = stick(gamepad.leftThumbstick.yAxis.value);
            sample->substick_x = stick(gamepad.rightThumbstick.xAxis.value);
            sample->substick_y = stick(gamepad.rightThumbstick.yAxis.value);
            sample->left = gamepad.leftShoulder.isPressed ? 255 : pressure(gamepad.leftTrigger.value);
            sample->right = pressure(gamepad.rightTrigger.value);
            sample->analog_a = pressure(gamepad.buttonA.value);
            sample->analog_b = pressure(gamepad.buttonB.value);
            sample->buttons = (dpad.left.isPressed ? ORRE_PAD_LEFT : 0) | (dpad.right.isPressed ? ORRE_PAD_RIGHT : 0) |
                              (dpad.down.isPressed ? ORRE_PAD_DOWN : 0) | (dpad.up.isPressed ? ORRE_PAD_UP : 0) |
                              (gamepad.rightShoulder.isPressed ? ORRE_PAD_Z : 0) |
                              (sample->right >= 242 ? ORRE_PAD_R : 0) | (sample->left >= 242 ? ORRE_PAD_L : 0) |
                              (gamepad.buttonA.isPressed ? ORRE_PAD_A : 0) | (gamepad.buttonB.isPressed ? ORRE_PAD_B : 0) |
                              (gamepad.buttonX.isPressed ? ORRE_PAD_X : 0) | (gamepad.buttonY.isPressed ? ORRE_PAD_Y : 0) |
                              (gamepad.buttonMenu.isPressed ? ORRE_PAD_START : 0);
        }
    }
}

static void set_motor(void *context, unsigned port, int enabled) {
    @autoreleasepool {
        OrreApplePad *pad = (__bridge OrreApplePad *)context;
        if (!enabled) {
            stop(pad, port);
            return;
        }
        GCController *controller = pad->_controllers[port];
        // 入力採取の間に切断されたポートでも、保持中のエンジンでは振動を始めない。
        if (!controller.haptics || ![[GCController controllers] containsObject:controller]) {
            stop(pad, port);
            pad->_engines[port] = nil;
            return;
        }
        if (pad->_motors[port]) return;
        CHHapticEngine *engine = pad->_engines[port];
        if (!engine) {
            engine = [controller.haptics createEngineWithLocality:GCHapticsLocalityDefault];
            if (!engine || ![engine startAndReturnError:NULL]) return;
            pad->_engines[port] = engine;
        }
        CHHapticEvent *pulse = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
            parameters:@[[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:1]]
            relativeTime:0 duration:1];
        CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[pulse] parameters:@[] error:NULL];
        if (!pattern) return;
        id<CHHapticAdvancedPatternPlayer> motor = [engine createAdvancedPlayerWithPattern:pattern error:NULL];
        motor.loopEnabled = YES;
        if ([motor startAtTime:CHHapticTimeImmediate error:NULL]) pad->_motors[port] = motor;
    }
}

static void dispose(void *context) {
    @autoreleasepool {
        OrreApplePad *pad = (__bridge_transfer OrreApplePad *)context;
        for (unsigned port = 0; port < ORRE_PAD_PORTS; ++port) stop(pad, port);
    }
}

OrrePadBackend orre_apple_pad_backend(void) {
    return (OrrePadBackend){(__bridge_retained void *)[OrreApplePad new], read_controllers, set_motor, dispose, NULL};
}
