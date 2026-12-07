#ifndef ORRE_XD_MESSAGE_SOURCE_H
#define ORRE_XD_MESSAGE_SOURCE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *bytes;
    size_t length;
    uint16_t group;
    uint8_t font;
    uint32_t key;
} OrreXdMessageSource;

/* The caller supplies the verified extent of an unconverted BE message bank.
 * The returned slice borrows that bank and excludes the final 00 00. */
int orre_xd_message_source(const uint8_t *bank, size_t size, uint32_t combined_key,
                           OrreXdMessageSource *source);

/* -1 is an unrecognized XD control. The returned width excludes the opcode. */
static inline int orre_xd_message_control_payload(uint8_t code) {
    if (code > 0x6e || (code >= 0x0a && code <= 0x0c) ||
        (code >= 0x3a && code <= 0x3c) || code == 0x3f || code == 0x40) return -1;
    switch (code) {
        case 0x08: return 4;
        case 0x07: case 0x09: case 0x38: case 0x52: case 0x53:
        case 0x54: case 0x5b: case 0x5c: return 1;
        default: return 0;
    }
}

#endif
