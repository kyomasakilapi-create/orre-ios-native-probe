#ifndef ORRE_XD_TOUCH_GEOMETRY_H
#define ORRE_XD_TOUCH_GEOMETRY_H

#include <math.h>
#include "xd_pad.h"

enum { OrreTouchStick = 0x2000, OrreTouchDPad = 0x4000, OrreTouchCapacity = 16 };
typedef struct {
    uintptr_t id;
    uint16_t region, buttons;
    double origin_x, origin_y;
    int8_t x, y;
} OrreTouchContact;
typedef struct { OrreTouchContact contacts[OrreTouchCapacity]; } OrreTouchContacts;

static inline uint16_t orre_touch_direction(double x, double y) {
    if (hypot(x, y) < 9.0) return 0;
    static const uint16_t directions[] = {
        ORRE_PAD_RIGHT, ORRE_PAD_RIGHT | ORRE_PAD_UP, ORRE_PAD_UP, ORRE_PAD_UP | ORRE_PAD_LEFT,
        ORRE_PAD_LEFT, ORRE_PAD_LEFT | ORRE_PAD_DOWN, ORRE_PAD_DOWN, ORRE_PAD_DOWN | ORRE_PAD_RIGHT
    };
    const double sector = atan2(-y, x) / 0.7853981633974483;
    return directions[((int)floor(sector + 0.5) + 8) % 8];
}

static inline void orre_touch_contact_move(OrreTouchContact *touch, double x, double y, int inside) {
    const double dx = x - touch->origin_x, dy = y - touch->origin_y;
    if (touch->region == OrreTouchStick) {
        const double length = hypot(dx, dy);
        const double scale = length > 6.0 ? 127.0 * fmin(1.0, (length - 6.0) / 48.0) / length : 0;
        touch->x = (int8_t)lround(dx * scale);
        touch->y = (int8_t)lround(-dy * scale);
    } else {
        touch->buttons = touch->region == OrreTouchDPad ? orre_touch_direction(dx, dy) : inside ? touch->region : 0;
    }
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
        if (contact->id && contact->region == region && (region == OrreTouchStick || region == OrreTouchDPad))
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
        }
    }
    return state;
}
#endif
