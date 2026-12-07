#include "xd_message_source.h"
#include "guest_access.h"

enum { BankHeaderSize = 16, BankEntrySize = 8, TextByteLimit = 65536 };

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] << 8 | bytes[1]);
}

int orre_xd_message_source(const uint8_t *bank, size_t size, uint32_t combined_key,
                           OrreXdMessageSource *source) {
    if (!bank || !source || !combined_key || size < BankHeaderSize) return 0;
    const uint16_t group = read_be16(bank);
    const uint32_t key = combined_key & 0xfffff;
    const size_t count = read_be16(bank + 4);
    const size_t table_end = BankHeaderSize + count * BankEntrySize;
    if (group != combined_key >> 20 || bank[3] > 1 || table_end > size) return 0;

    uint32_t previous = 0;
    size_t text_offset = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeaderSize + i * BankEntrySize;
        const uint32_t entry_key = orre_read_be32(entry);
        const uint32_t offset = orre_read_be32(entry + 4);
        if (entry_key > 0xfffff || (i && entry_key <= previous) ||
            offset < table_end || size - table_end < 2 || offset > size - 2) return 0;
        if (entry_key == key) text_offset = offset;
        previous = entry_key;
    }
    if (!text_offset) return 0;

    size_t text_end = size;
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = orre_read_be32(bank + BankHeaderSize + i * BankEntrySize + 4);
        if (offset > text_offset && offset < text_end) text_end = offset;
    }
    const uint8_t *text = bank + text_offset;
    size_t limit = text_end - text_offset;
    if (limit > TextByteLimit + 2) limit = TextByteLimit + 2;
    for (size_t at = 0; limit - at >= 2;) {
        const uint16_t code = read_be16(text + at);
        if (!code) {
            *source = (OrreXdMessageSource){text, at, group, bank[3], key};
            return 1;
        }
        at += 2;
        if (code != 0xffff) continue;
        if (at == limit) return 0;
        const int payload = orre_xd_message_control_payload(text[at++]);
        if (payload < 0 || (size_t)payload > limit - at) return 0;
        at += (size_t)payload;
    }
    return 0;
}
