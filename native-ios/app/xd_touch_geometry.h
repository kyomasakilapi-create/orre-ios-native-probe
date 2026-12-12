#ifndef ORRE_XD_TOUCH_GEOMETRY_H
#define ORRE_XD_TOUCH_GEOMETRY_H

#include <math.h>
#include <stdbool.h>
#include "xd_pad.h"

enum { OrreTouchStick = 0x2000, OrreTouchDPad = 0x4000, OrreTouchCStick = 0x8000, OrreTouchCapacity = 16 };
enum {
    OrreTouchLIndex, OrreTouchZIndex, OrreTouchRIndex, OrreTouchXIndex, OrreTouchYIndex,
    OrreTouchStartIndex, OrreTouchDPadIndex, OrreTouchAIndex, OrreTouchBIndex, OrreTouchCIndex,
    OrreTouchStickIndex, OrreTouchRegionCount
};
enum { OrreTouchRightHand, OrreTouchLeftHand, OrreTouchTwoHands, OrreTouchLayoutCount };
enum { OrreTouchLayoutWidth = 360, OrreTouchLayoutHeight = 226, OrreTouchOneHandHeight = 242 };
typedef struct { double x, y, diameter; } OrreTouchPlacement;

static const uint16_t OrreTouchRegions[OrreTouchRegionCount] = {
    ORRE_PAD_L, ORRE_PAD_Z, ORRE_PAD_R, ORRE_PAD_X, ORRE_PAD_Y, ORRE_PAD_START,
    OrreTouchDPad, ORRE_PAD_A, ORRE_PAD_B, OrreTouchCStick, OrreTouchStick
};

static inline unsigned orre_touch_layout_height(unsigned layout) {
    return layout == OrreTouchTwoHands ? OrreTouchLayoutHeight : OrreTouchOneHandHeight;
}

static inline void orre_touch_default_layout(unsigned layout, OrreTouchPlacement placements[OrreTouchRegionCount]) {
    static const OrreTouchPlacement one[OrreTouchRegionCount] = {
        {33, 28, 44}, {100, 28, 44}, {33, 79, 44}, {240, 28, 44}, {315, 28, 44},
        {169, 28, 56}, {100, 79, 48}, {311, 139, 66}, {232, 167, 66}, {169, 83, 44}, {136, 163, 108}
    };
    static const OrreTouchPlacement two[OrreTouchRegionCount] = {
        {33, 28, 44}, {218, 28, 44}, {327, 28, 44}, {318, 96, 44}, {252, 96, 44},
        {143, 28, 56}, {44, 82, 50}, {313, 158, 66}, {232, 174, 66}, {172, 104, 44}, {91, 165, 106}
    };
    for (unsigned i = 0; i < OrreTouchRegionCount; ++i) {
        placements[i] = layout == OrreTouchTwoHands ? two[i] : one[i];
        if (layout == OrreTouchLeftHand) placements[i].x = OrreTouchLayoutWidth - placements[i].x;
    }
    if (layout == OrreTouchLeftHand) {
        const double a = placements[OrreTouchAIndex].x;
        placements[OrreTouchAIndex].x = placements[OrreTouchBIndex].x;
        placements[OrreTouchBIndex].x = a;
    }
    OrreTouchPlacement *movement = &placements[OrreTouchStickIndex];
    double leftEdge = movement->diameter / 2;
    if (layout == OrreTouchLeftHand) {
        const OrreTouchPlacement a = placements[OrreTouchAIndex];
        leftEdge += a.x + a.diameter / 2 + 4;
    }
    movement->x = fmax(leftEdge, movement->x - 32);
    if (layout != OrreTouchTwoHands) {
        movement->x += 19;
        movement->y += 25;
    }
}

static inline int orre_touch_placement_fits(const OrreTouchPlacement placements[OrreTouchRegionCount],
                                             unsigned layout, unsigned index, OrreTouchPlacement proposed) {
    const double radius = proposed.diameter / 2;
    if (!isfinite(proposed.x) || !isfinite(proposed.y) || !isfinite(proposed.diameter) ||
        proposed.diameter < 36 || proposed.diameter > 126 ||
        proposed.x < radius || proposed.x > OrreTouchLayoutWidth - radius ||
        proposed.y < radius || proposed.y > orre_touch_layout_height(layout) - radius) return 0;
    for (unsigned i = 0; i < OrreTouchRegionCount; ++i) {
        if (i == index) continue;
        const OrreTouchPlacement other = placements[i];
        const double spacing = radius + other.diameter / 2 + 4;
        if (fabs(other.x - proposed.x) < spacing && fabs(other.y - proposed.y) < spacing) return 0;
    }
    return 1;
}

typedef struct {
    uintptr_t id;
    uint16_t region, buttons;
    double origin_x, origin_y;
    int8_t x, y;
} OrreTouchContact;
typedef struct { OrreTouchContact contacts[OrreTouchCapacity]; } OrreTouchContacts;

static inline int orre_touch_sector(double x, double y) {
    if (hypot(x, y) < 9.0) return -1;
    const double sector = atan2(-y, x) / 0.7853981633974483;
    return ((int)floor(sector + 0.5) + 8) % 8;
}

static inline uint16_t orre_touch_direction(double x, double y) {
    const int sector = orre_touch_sector(x, y);
    if (sector < 0) return 0;
    static const uint16_t directions[] = {
        ORRE_PAD_RIGHT, ORRE_PAD_RIGHT | ORRE_PAD_UP, ORRE_PAD_UP, ORRE_PAD_UP | ORRE_PAD_LEFT,
        ORRE_PAD_LEFT, ORRE_PAD_LEFT | ORRE_PAD_DOWN, ORRE_PAD_DOWN, ORRE_PAD_DOWN | ORRE_PAD_RIGHT
    };
    return directions[sector];
}

static inline void orre_touch_contact_move(OrreTouchContact *touch, double x, double y, int inside) {
    const double dx = x - touch->origin_x, dy = y - touch->origin_y;
    if (touch->region == OrreTouchStick || touch->region == OrreTouchCStick) {
        const double length = hypot(dx, dy);
        const double travel = touch->region == OrreTouchCStick ? 25.0 : 48.0;
        const double scale = length > 6.0 ? 127.0 * fmin(1.0, (length - 6.0) / travel) / length : 0;
        touch->x = (int8_t)lround(dx * scale);
        touch->y = (int8_t)lround(-dy * scale);
    } else {
        touch->buttons = touch->region == OrreTouchDPad ? orre_touch_direction(dx, dy) : inside ? touch->region : 0;
    }
}

static inline void orre_touch_move_dpad_axes(OrreTouchContact *touch, double x, double y) {
    const uint16_t direction = orre_touch_direction(x - touch->origin_x, y - touch->origin_y);
    const bool horizontal = direction & (ORRE_PAD_LEFT | ORRE_PAD_RIGHT);
    const bool vertical = direction & (ORRE_PAD_UP | ORRE_PAD_DOWN);
    const int strength = horizontal && vertical ? 90 : 127;
    touch->x = direction & ORRE_PAD_LEFT ? -strength : direction & ORRE_PAD_RIGHT ? strength : 0;
    touch->y = direction & ORRE_PAD_DOWN ? -strength : direction & ORRE_PAD_UP ? strength : 0;
}

static inline OrreTouchContact *orre_touch_find_contact(OrreTouchContacts *touches, uintptr_t id) {
    if (id) for (unsigned i = 0; i < OrreTouchCapacity; ++i)
        if (touches->contacts[i].id == id) return &touches->contacts[i];
    return NULL;
}

static inline OrreTouchContact *orre_touch_begin_contact(OrreTouchContacts *touches, uintptr_t id,
                                                          uint16_t region, double x, double y) {
    if (!id || !region || orre_touch_find_contact(touches, id)) return NULL;
    OrreTouchContact *empty = NULL;
    for (unsigned i = 0; i < OrreTouchCapacity; ++i) {
        OrreTouchContact *contact = &touches->contacts[i];
        if (!contact->id && !empty) empty = contact;
        if (contact->id && contact->region == region &&
            (region == OrreTouchStick || region == OrreTouchCStick || region == OrreTouchDPad))
            return NULL;
    }
    if (empty) {
        *empty = (OrreTouchContact){.id = id, .region = region, .origin_x = x, .origin_y = y};
        orre_touch_contact_move(empty, x, y, 1);
    }
    return empty;
}

static inline OrreTouchPadSnapshot orre_touch_contacts_state(const OrreTouchContacts *touches) {
    OrreTouchPadSnapshot state = {0};
    for (unsigned i = 0; i < OrreTouchCapacity; ++i) {
        const OrreTouchContact *touch = &touches->contacts[i];
        if (!touch->id) continue;
        state.buttons |= touch->buttons;
        if (touch->region == OrreTouchStick) {
            state.stick_held = 1;
            state.x = touch->x;
            state.y = touch->y;
        } else if (touch->region == OrreTouchCStick) {
            state.substick_held = 1;
            state.cx = touch->x;
            state.cy = touch->y;
        }
    }
    return state;
}
#endif
