#include "runtime_core.h"
#include <stdio.h>

uint32_t colo_msg_glyph_pad(uint32_t source, int32_t width, int32_t height);
void colo_msg_glyph_at(uint32_t source, int32_t width, int32_t height, int32_t x, int32_t y, uint32_t image);
void orre_rules_font_opened(uint32_t first);
void orre_rules_font_closing(uint32_t first);

static int valid_glyph(OrreRuntime *runtime, uint32_t source, int32_t width, int32_t height) {
    return runtime && width > 0 && width <= 255 && height > 0 && height <= 255 &&
           orre_guest_pointer(runtime->window, source, (size_t)((width + 1) / 2) * height);
}

/* 原作IRのC++名と、移植後の32ビット引数をそのまま公開する。 */
uint32_t _Z18colo_msg_glyph_padmll(uint32_t source, int32_t width, int32_t height) {
    if (!valid_glyph(orre_runtime_current(), source, width, height)) return 0;
    return colo_msg_glyph_pad(source, width, height);
}

void _Z17colo_msg_glyph_atmllllm(uint32_t source, int32_t width, int32_t height, int32_t x, int32_t y, uint32_t image) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!valid_glyph(runtime, source, width, height) ||
        x < 0 || x >= 512 || y < 0 || y >= 512 || !orre_guest_pointer(runtime->window, image, 1)) return;
    colo_msg_glyph_at(source, width, height, x, y, image);
}

void orre_xd_font_opened(const void *first) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (runtime && orre_guest_checked(runtime->window, first, 8, &address)) orre_rules_font_opened(address);
}

void orre_xd_font_closing(const void *first) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (runtime && orre_guest_checked(runtime->window, first, 8, &address)) orre_rules_font_closing(address);
}

#include "xd_japanese.h"
#include <string.h>

enum { JapaneseTextBudget = 2 * 1024 * 1024, JapaneseSourceLimit = 65536 };

static void *japanese_copy(OrreRuntime *runtime, const void *bytes, size_t size) {
    if (!bytes || !size || size > UINT32_MAX) return NULL;
    uint32_t address = orre_guest_low_alloc(runtime->window, (uint32_t)size);
    void *target = address ? orre_guest_pointer(runtime->window, address, size) : NULL;
    if (target) memcpy(target, bytes, size);
    return target;
}

static void *text_alloc(const void *bytes, size_t size, int official) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !bytes || !size) return NULL;
    size_t *used = official ? &locale->official_text_bytes : &locale->text_bytes;
    void **pool = official ? &locale->official_text_pool : &locale->text_pool;
    if (size > JapaneseTextBudget - *used) return NULL;
    if (!*pool) {
        uint32_t base = orre_guest_low_alloc(runtime->window, JapaneseTextBudget);
        *pool = base ? orre_guest_pointer(runtime->window, base, JapaneseTextBudget) : NULL;
    }
    if (!*pool) return NULL;
    uint8_t *pointer = (uint8_t *)*pool + *used;
    memcpy(pointer, bytes, size);
    *used += (size + 1) & ~(size_t)1;
    return pointer;
}

void *orre_xd_japanese_text_alloc(const void *bytes, size_t size) { return text_alloc(bytes, size, 0); }
void *orre_xd_official_text_alloc(const void *bytes, size_t size) { return text_alloc(bytes, size, 1); }

static int official_pointer(const OrreXdJapanese *locale, const void *text) {
    return locale && locale->official_text_pool &&
        (uintptr_t)text - (uintptr_t)locale->official_text_pool < locale->official_text_bytes;
}

int orre_xd_official_pointer(const void *text) {
    OrreRuntime *runtime = orre_runtime_current();
    return official_pointer(runtime ? runtime->xd_japanese : NULL, text);
}

void orre_xd_japanese_drawn(const void *base, const void *cursor) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !locale->drawn) return;
    if (official_pointer(locale, cursor)) locale->drawn(locale->context, cursor);
    else if (official_pointer(locale, base)) locale->drawn(locale->context, base);
}

uint64_t orre_xd_official_label(const void *text, unsigned font) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    return official_pointer(locale, text) && locale->label ? locale->label(locale->context, text, font) : 0;
}

static int report_text_once(unsigned kind, uint32_t key) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->xd_japanese || !key) return 0;
    uint32_t *reported = runtime->xd_text_reported[kind];
    for (unsigned i = 0; i < 24; ++i) {
        if (reported[i] == key) return 0;
        if (reported[i]) continue;
        reported[i] = key;
        return 1;
    }
    return 0;
}

void orre_xd_japanese_label_report(uint32_t key, unsigned rows, int box, int line, int y, int step) {
    if (!report_text_once(0, key)) return;
    char message[200];
    snprintf(message, sizeof message,
        "ボタン文字｜GSmsgPrintRect→_msgMainSub %08X ／ %u行 ／ 枠高 %d ／ 行高 %d ／ 開始Y %d ／ 行送り %d",
        key, rows, box, line, y, step);
    orre_xd_startup_diagnostic(message);
}

void orre_xd_title_sprite_report(uint32_t key, unsigned sprite, int x, int y, int width, int height,
                                 int item_y, int label_top) {
    if (!report_text_once(1, key)) return;
    char message[256];
    snprintf(message, sizeof message,
        "タイトル文字｜winSpriteDraw→GSmsgPrintRect %08X ／ スプライト %04X ／ XY %d,%d ／ 枠 %dx%d ／ BIOS Y %d ／ 共通枠上端Y %d",
        key, sprite, x, y, width, height, item_y, label_top);
    orre_xd_startup_diagnostic(message);
}

void orre_xd_trainer_battle(unsigned encounter) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) return;
    runtime->xd_trainer_encounter = encounter;
    runtime->xd_trainer_reported = 0;
    memset(runtime->xd_trainers, 0, sizeof runtime->xd_trainers);
}

void orre_xd_trainer_buffer(unsigned row, unsigned key, const void *hero_name, const void *disc_name) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->xd_japanese || !key) return;
    for (unsigned i = 0; i < sizeof runtime->xd_trainers / sizeof runtime->xd_trainers[0]; ++i) {
        if (runtime->xd_trainers[i].key && runtime->xd_trainers[i].row != row) continue;
        runtime->xd_trainers[i].row = row;
        runtime->xd_trainers[i].key = key;
        if (hero_name) runtime->xd_trainers[i].hero_name = hero_name;
        if (disc_name) runtime->xd_trainers[i].disc_name = disc_name;
        return;
    }
}

const void *orre_xd_trainer_insert(unsigned code, const void *pointer, unsigned key, int draw) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->xd_japanese || (key && code != 0x59)) return pointer;
    for (unsigned i = 0; i < sizeof runtime->xd_trainers / sizeof runtime->xd_trainers[0]; ++i) {
        if (!runtime->xd_trainers[i].key) continue;
        const void *disc = runtime->xd_trainers[i].disc_name;
        if (key ? key != runtime->xd_trainers[i].key :
            !pointer || (pointer != runtime->xd_trainers[i].hero_name && pointer != disc)) continue;
        if (draw && !runtime->xd_trainer_reported) {
            runtime->xd_trainer_reported = 1;
            const char *function = code == 0x59 ? "msgctrlNpc" : code == 0x23 ? "msgctrlTrainerName" :
                code == 0x25 ? "msgctrlTrainerEnename" : code == 0x26 ? "msgctrlTrainerEnename2" : "_msgCallCtrlFunc";
            char message[268];
            snprintf(message, sizeof message,
                "戦闘文の名前｜%s / 制御 %02X ／ 対戦 %u ／ DECK/DTNR 行 %u キー %08X ／ %s",
                function, code, runtime->xd_trainer_encounter, runtime->xd_trainers[i].row,
                runtime->xd_trainers[i].key, disc ? "日本版の名前バンク" : key ? "msgFindB" : "Heroの名前欄");
            orre_xd_startup_diagnostic(message);
        }
        return disc ? disc : pointer;
    }
    return pointer;
}

unsigned orre_xd_official_spacing(const void *text) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    return official_pointer(locale, text) && locale->spacing ? locale->spacing(locale->context, text) : 0;
}

void *orre_xd_official_trainer_name(const void *table, unsigned row, unsigned original_key, const void *bank, const void *original) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    return locale && locale->trainer_name && table && original_key
        ? locale->trainer_name(locale->context, table, row, original_key, bank, original) : NULL;
}

static int fsys_origin(OrreRuntime *runtime, OrreXdTextOrigin *origin, const char *archive) {
    const char *name = orre_guest_checked(runtime->window, archive, sizeof origin->archive - 6, NULL);
    if (!name) return 0;
    const char *end = memchr(name, 0, sizeof origin->archive - 6);
    if (!end || end == name) return 0;
    const size_t length = (size_t)(end - name);
    memcpy(origin->archive, name, length);
    memcpy(origin->archive + length, ".fsys", 6);
    return 1;
}

void orre_xd_japanese_origin(const void *bank, unsigned kind, const char *archive, unsigned resource) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !locale->origin || !bank) return;
    OrreXdTextOrigin source = {.kind = kind, .resource = resource};
    if (kind != ORRE_XD_ORIGIN_FSYS || fsys_origin(runtime, &source, archive))
        locale->origin(locale->context, bank, &source);
}

void orre_xd_japanese_title_images(const char *archive, unsigned resource, void *data, unsigned size) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !locale->title_images || !size) return;
    OrreXdTextOrigin source = {.kind = ORRE_XD_ORIGIN_FSYS, .resource = resource};
    void *checked = orre_guest_checked(runtime->window, data, size, NULL);
    if (checked && fsys_origin(runtime, &source, archive))
        locale->title_images(locale->context, &source, checked, size);
}

uint32_t orre_xd_native_text_lines(uint32_t font, uint32_t height);

void orre_xd_japanese_box(uint32_t key, uint32_t kind, uint32_t width, uint32_t lines) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !key || kind >= ORRE_TEXT_KIND_COUNT || width > 1024 || lines > 512) return;
    const unsigned slot = (key ^ (key >> 7) ^ (key >> 20)) % 128;
    if (locale->boxes[slot].key == key && locale->boxes[slot].box.width && !width) return;
    locale->boxes[slot].key = key;
    locale->boxes[slot].box = (OrreXdTextBox){kind, width, lines};
}

uint8_t *orre_xd_japanese_message(uint32_t key, uint32_t font, uint8_t *original, const void *bank) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || !locale->translate || font > 1) return original;
    size_t extent = JapaneseSourceLimit;
    const void *native = NULL;
    while (extent >= 2 && !(native = orre_guest_checked(runtime->window, original, extent, NULL))) extent /= 2;
    if (!native) return original;
    const unsigned slot = (key ^ (key >> 7) ^ (key >> 20)) % 128;
    OrreXdTextBox box = {0};
    if (locale->boxes[slot].key == key) box = locale->boxes[slot].box;
    if (box.lines) box.lines = orre_xd_native_text_lines(font, box.lines);
    void *translated = locale->translate(locale->context, key, font, native, extent, box, bank);
    return translated ? translated : original;
}

static void *glyph_bank(uint32_t font, uint32_t code, uint32_t *entry_offset, int official) {
    OrreRuntime *runtime = orre_runtime_current();
    OrreXdJapanese *locale = runtime ? runtime->xd_japanese : NULL;
    if (!locale || font > 1 || code > 0xffff) return NULL;
    const void *source = official ? locale->official_banks[font] : locale->banks[font];
    const size_t size = official ? locale->official_sizes[font] : locale->sizes[font];
    void **guest = official ? &locale->guest_official_banks[font] : &locale->guest_banks[font];
    if (!source) return NULL;
    if (!*guest) *guest = japanese_copy(runtime, source, size);
    if (!*guest) return NULL;
    uint8_t *bank = (uint8_t *)*guest + 8;
    unsigned lo = 0, hi = (unsigned)bank[0] << 8 | bank[1];
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        uint8_t *entry = bank + 16 + 8 * mid;
        unsigned value = (unsigned)entry[0] << 8 | entry[1];
        if (code < value) hi = mid;
        else if (code > value) lo = mid + 1;
        else {
            // The AOT caller loads its 32-bit stack slot in guest byte order.
            orre_write_be32((unsigned char *)entry_offset, (uint32_t)(entry - bank));
            return bank;
        }
    }
    return NULL;
}

void *orre_xd_japanese_glyph(uint32_t font, uint32_t code, uint32_t *entry_offset) {
    return glyph_bank(font, code, entry_offset, 0);
}

void *orre_xd_official_glyph(uint32_t font, uint32_t code, uint32_t *entry_offset) {
    return glyph_bank(font, code, entry_offset, 1);
}
