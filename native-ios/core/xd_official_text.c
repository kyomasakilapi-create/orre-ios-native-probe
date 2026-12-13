#include "xd_official_text.h"
#include "xd_message_source.h"
#include "xd_japanese_fonts.h"
#include "guest_access.h"
#include <stdlib.h>
#include <string.h>

enum { MaxSection = 32 * 1024 * 1024, MaxArchiveMembers = 8192, NameSize = 128, MaxCatalog = 8 * 1024 * 1024 };
typedef struct { uint32_t offset, size, stored, id, type; char name[NameSize]; } Member;
typedef struct { unsigned group, font; int failed; uint8_t *catalog; size_t size; } Search;

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

static int file_read(OrreDiscReader *disc, OrreDiscFile file, uint64_t offset, void *bytes, size_t size) {
    return orre_disc_reader_read_file(disc, file.entry, offset, bytes, size);
}

static int fsys_member(OrreDiscReader *disc, OrreDiscFile file, unsigned id, const char *name,
                       unsigned type, Member *out) {
    uint8_t header[0x40], pointer[4];
    if (!file_read(disc, file, 0, header, sizeof header) || memcmp(header, "FSYS", 4) ||
        !file_read(disc, file, orre_read_be32(header + 0x18), pointer, sizeof pointer)) return 0;
    const unsigned count = orre_read_be32(header + 0x0c);
    if (!count || count > MaxArchiveMembers) return 0;
    const uint32_t offset = orre_read_be32(pointer);
    uint8_t *table = malloc(count * 4);
    if (!table) return 0;
    unsigned found = 0;
    if (file_read(disc, file, offset, table, count * 4)) {
        for (unsigned i = 0; i < count; ++i) {
            uint8_t row[0x28];
            if (!file_read(disc, file, orre_read_be32(table + 4 * i), row, sizeof row)) { found = 0; break; }
            Member member = {.offset = orre_read_be32(row+4), .size = orre_read_be32(row+8),
                .id = orre_read_be32(row), .type = orre_read_be32(row+0x20)};
            const unsigned compressed = orre_read_be32(row+0x0c) >> 31;
            member.stored = compressed ? orre_read_be32(row+0x14) : member.size;
            if (name ? (type && member.type != type) : member.id != id) continue;
            const uint32_t name_at = orre_read_be32(row+0x24);
            const size_t available = name_at < file.size ? file.size - name_at : 0;
            const size_t length = available < sizeof member.name ? available : sizeof member.name;
            if (!name_at || !length || !file_read(disc, file, name_at, member.name, length) ||
                !member.name[0] || !memchr(member.name, 0, length)) continue;
            if (name && strcmp(name, member.name)) continue;
            *out = member;
            ++found;
        }
    }
    free(table);
    return found == 1;
}

static uint8_t *load_member(OrreDiscReader *disc, OrreDiscFile file, Member member) {
    if (!member.stored || !member.size || member.stored > MaxSection || member.size > MaxSection) return NULL;
    uint8_t *packed = malloc(member.stored);
    if (!packed) return NULL;
    if (!file_read(disc, file, member.offset, packed, member.stored)) { free(packed); return NULL; }
    if (member.stored == member.size && (member.stored < 4 || memcmp(packed, "LZSS", 4))) return packed;
    uint8_t *plain = malloc(member.size);
    if (plain && !orre_xd_fsys_lzss(packed, member.stored, plain, member.size)) { free(plain); plain = NULL; }
    free(packed);
    return plain;
}

uint8_t *orre_xd_paired_member(OrreDiscReader *jp, OrreDiscReader *us, const char *archive,
    uint32_t resource, uint8_t **english, size_t *english_size, size_t *japanese_size) {
    *english = NULL;
    *english_size = *japanese_size = 0;
    OrreDiscFile original, localized;
    Member in, out;
    if (!jp || !us || !archive || !orre_disc_reader_find(us, archive, &original) ||
        !fsys_member(us, original, resource, NULL, 0, &in) ||
        !orre_disc_reader_find(jp, archive, &localized) ||
        !fsys_member(jp, localized, 0, in.name, in.type, &out) || out.type != in.type) return NULL;
    uint8_t *japanese = load_member(jp, localized, out);
    if (!japanese) return NULL;
    *english = load_member(us, original, in);
    if (!*english) { free(japanese); return NULL; }
    *english_size = in.size;
    *japanese_size = out.size;
    return japanese;
}

enum { DeckHeader = 0x10, TrainerRow = 0x38 };

static const uint8_t *trainer_record(const uint8_t *deck, size_t size, unsigned row) {
    if (!deck || size < DeckHeader || memcmp(deck, "DECK", 4)) return NULL;
    const size_t declared = orre_read_be32(deck+4);
    if (declared < DeckHeader || declared > size) return NULL;
    size = declared;
    const uint8_t *record = NULL;
    for (size_t offset = DeckHeader; offset < size;) {
        const uint8_t *part = deck + offset;
        if (size - offset < DeckHeader) return NULL;
        const size_t length = orre_read_be32(part+4);
        if (length < DeckHeader || length > size - offset) return NULL;
        if (!memcmp(part, "DTNR", 4)) {
            const unsigned count = orre_read_be32(part+8);
            if (record || count > (length - DeckHeader) / TrainerRow || row >= count) return NULL;
            record = part + DeckHeader + row * TrainerRow;
        }
        offset += length;
    }
    return record;
}

uint32_t orre_xd_trainer_name_key(const uint8_t *english, size_t english_size,
    const uint8_t *japanese, size_t japanese_size, unsigned row, unsigned english_key) {
    const uint8_t *en = trainer_record(english, english_size, row);
    const uint8_t *ja = trainer_record(japanese, japanese_size, row);
    if (!en || !ja || be16(en+6) != english_key || en[5] != ja[5] || be16(en+0x10) != be16(ja+0x10)) return 0;
    return be16(ja+6);
}

int orre_xd_plain_name(const uint8_t *text, size_t size, unsigned limit) {
    if (!text || size < 4 || (size & 1) || size / 2 - 1 > limit || be16(text + size - 2)) return 0;
    for (size_t at = 0; at < size - 2; at += 2)
        if (be16(text+at) < 0x20 || be16(text+at) >= 0xfffe) return 0;
    return 1;
}

enum { FlashHeader = 0x30, TextureHeader = 0x80 };
typedef struct { size_t offset, length; uint64_t role; } TitleImage;

static void title_shape(const uint8_t *shape, size_t size, TitleImage *images,
                        OrreXdTitleImageInfo *info, unsigned count) {
    if (size < 0x1c) return;
    const size_t offset = orre_read_be32(shape + 8), fills = orre_read_be32(shape + 4);
    if (offset < 0x1c || offset > size || fills > (size - offset) / 0x80) return;
    for (size_t j = 0; j < fills; ++j) {
        const uint8_t *style = shape + offset + j * 0x80;
        if (!(style[0] & 0x40)) continue;
        const unsigned id = be16(style + 0x66);
        for (unsigned i = 0; i < count; ++i) {
            OrreXdTitleImageInfo *image = &info[i];
            if (image->id != id || !images[i].length) continue;
            if (!image->fills++) image->shape = orre_read_be32(shape);
            // Match the drawn size and local placement. Image and shape IDs can differ.
            uint64_t role = UINT64_C(14695981039346656037);
            for (unsigned n = 0; n < 6; ++n) {
                int64_t value = (int32_t)orre_read_be32(style + 0x68 + n * 4);
                if (n < 4) value *= n < 2 ? image->width : image->height;
                role = (role ^ (uint64_t)value) * UINT64_C(1099511628211);
            }
            images[i].role += role;
            break;
        }
    }
}

static int title_catalog(const uint8_t *data, size_t size, TitleImage images[ORRE_XD_TITLE_IMAGES],
                         OrreXdTitleImageInfo info[ORRE_XD_TITLE_IMAGES], unsigned *count) {
    *count = 0;
    if (!data || size < FlashHeader || orre_read_be32(data+0x14)) return 0;
    size_t limit = 0;
    unsigned depth = 0;
    for (size_t pos = FlashHeader; size - pos >= 8;) {
        const unsigned tag = orre_read_be32(data+pos), length = orre_read_be32(data+pos+4);
        pos += 8;
        if (length > size - pos) return 0;
        const size_t end = pos + length;
        if (!tag) {
            if (!depth) { limit = pos - 8; break; }
            --depth;
        } else if (tag == 39) {
            if (length < 4 || depth >= 32) return 0;
            ++depth;
        } else if (tag == 20 || tag == 36) {
            const size_t block = (pos + 31) & ~(size_t)31;
            if (block > end || end - block < 0x14 || *count >= ORRE_XD_TITLE_IMAGES) return 0;
            const size_t relative = orre_read_be32(data+block+0x10);
            if (relative < 0x14 || relative > end - block || end - block - relative < TextureHeader) return 0;
            const unsigned id = be16(data+block+2);
            if (!id) return 0;
            for (unsigned i = 0; i < *count; ++i) if (info[i].id == id) return 0;
            const uint8_t *texture = data + block + relative;
            images[*count] = (TitleImage){block + relative, end - block - relative, 0};
            info[*count] = (OrreXdTitleImageInfo){.id = id, .tag = tag, .width = be16(texture),
                .height = be16(texture + 2), .format = orre_read_be32(texture + 8)};
            ++*count;
        }
        pos = end;
    }
    if (!limit || !*count) return 0;
    for (size_t pos = FlashHeader; pos < limit;) {
        const unsigned tag = orre_read_be32(data+pos), length = orre_read_be32(data+pos+4);
        pos += 8;
        if (tag == 2 || tag == 22 || tag == 32) title_shape(data + pos, length, images, info, *count);
        pos += length;
    }
    return 1;
}

static int texture_range(size_t available, size_t offset, size_t length) {
    return offset >= TextureHeader && offset <= available && length <= available - offset;
}

static int rescale_title_pixels(uint8_t *live, const uint8_t *en, const TitleImage *in,
                                const uint8_t *ja, const TitleImage *out, unsigned format) {
    const unsigned w = be16(en), h = be16(en + 2), jw = be16(ja), jh = be16(ja + 2);
    if (w * jh != jw * h || en[5] != 1 || ja[5] != 1 ||
        orre_read_be32(en + 0x48) || orre_read_be32(ja + 0x48)) return 0;
    unsigned tile;
    switch (format) {
        case 0x43: case 0x44: case 0x90: tile = 32; break;
        case 0x45: tile = 64; break;
        default: return 0;
    }
    const size_t en_offset = orre_read_be32(en + 0x28), ja_offset = orre_read_be32(ja + 0x28);
    const unsigned en_tiles = (w + 3) / 4, ja_tiles = (jw + 3) / 4;
    const size_t en_bytes = en_tiles * ((h + 3) / 4) * tile;
    const size_t ja_bytes = ja_tiles * ((jh + 3) / 4) * tile;
    if (en_bytes > orre_read_be32(en + 0x4c) || ja_bytes > orre_read_be32(ja + 0x4c) ||
        !texture_range(in->length, en_offset, en_bytes) || !texture_range(out->length, ja_offset, ja_bytes)) return 0;
    uint8_t *dst = live + in->offset + en_offset;
    const uint8_t *src = ja + ja_offset;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned sy = y * jh / h;
        for (unsigned x = 0; x < w; ++x) {
            const unsigned sx = x * jw / w;
            const size_t d = (y / 4 * en_tiles + x / 4) * tile + ((y % 4) * 4 + x % 4) * 2;
            const size_t s = (sy / 4 * ja_tiles + sx / 4) * tile + ((sy % 4) * 4 + sx % 4) * 2;
            memcpy(dst + d, src + s, 2);
            if (tile == 64) memcpy(dst + d + 32, src + s + 32, 2);
        }
    }
    return 1;
}

static int replace_title_image(uint8_t *live, const uint8_t *english, const TitleImage *in,
                               const uint8_t *japanese, const TitleImage *out) {
    const uint8_t *en = english + in->offset, *ja = japanese + out->offset;
    const unsigned format = orre_read_be32(en+8), mips = en[5];
    if (!be16(en) || !be16(en+2) || !be16(ja) || !be16(ja+2) || be16(en) > 1024 || be16(en+2) > 1024 ||
        be16(ja) > 1024 || be16(ja+2) > 1024 || !mips || mips > 8 || memcmp(en+8, ja+8, 8)) return 0;
    if (memcmp(en, ja, 4)) return rescale_title_pixels(live, en, in, ja, out, format);
    if (memcmp(en+4, ja+4, 2) || memcmp(en+0x28, ja+0x28, 0x28)) return 0;
    const size_t texture = orre_read_be32(en+0x28), size = orre_read_be32(en+0x4c);
    if (!size || !texture_range(in->length, texture, size) || !texture_range(out->length, texture, size)) return 0;
    for (unsigned i = 1; i < mips; ++i) {
        const size_t mip = orre_read_be32(en+0x28+i*4);
        if (mip <= texture || mip - texture >= size) return 0;
    }
    const size_t palette = orre_read_be32(en+0x48);
    const size_t palette_size = format == 0 ? 32 : format == 1 ? 512 : format == 0x30 ? 2048 : 0;
    if (palette && (!palette_size || !texture_range(in->length, palette, palette_size) ||
                    !texture_range(out->length, palette, palette_size))) return 0;
    memcpy(live + in->offset + texture, ja + texture, size);
    if (palette) memcpy(live + in->offset + palette, ja + palette, palette_size);
    return 1;
}

static int title_image_match(const OrreXdTitleImageInfo *a, const TitleImage *a_use,
                             const OrreXdTitleImageInfo *b, const TitleImage *b_use) {
    if (a->tag != b->tag || a->format != b->format || !a->height || !b->height ||
        (uint64_t)a->width * b->height != (uint64_t)b->width * a->height) return 0;
    if (a->fills || b->fills) return a->fills == b->fills && a_use->role == b_use->role;
    return a->id == b->id && a->width == b->width && a->height == b->height;
}

OrreXdTitleImageResult orre_xd_title_images(uint8_t *live, const uint8_t *english, size_t english_size,
    const uint8_t *japanese, size_t japanese_size, OrreXdTitleImageReport *report) {
    *report = (OrreXdTitleImageReport){0};
    TitleImage in[ORRE_XD_TITLE_IMAGES], out[ORRE_XD_TITLE_IMAGES];
    if (!live || !english || memcmp(live, english, english_size) ||
        !title_catalog(english, english_size, in, report->english, &report->english_count)) {
        report->english_count = 0;
        return ORRE_TITLE_IMAGE_LAYOUT;
    }
    if (!title_catalog(japanese, japanese_size, out, report->japanese, &report->japanese_count)) {
        report->japanese_count = 0;
        return ORRE_TITLE_IMAGE_COUNT;
    }
    unsigned candidates[ORRE_XD_TITLE_IMAGES] = {0}, pairs[ORRE_XD_TITLE_IMAGES] = {0};
    unsigned used[ORRE_XD_TITLE_IMAGES] = {0};
    for (unsigned i = 0; i < report->english_count; ++i) {
        for (unsigned j = 0; j < report->japanese_count; ++j) {
            if (!title_image_match(&report->english[i], &in[i], &report->japanese[j], &out[j])) continue;
            ++candidates[i];
            ++used[j];
            pairs[i] = j;
        }
    }
    for (unsigned i = 0; i < report->english_count; ++i) {
        OrreXdTitleImageInfo *info = &report->english[i];
        if (!candidates[i]) continue;
        const unsigned j = pairs[i];
        if (candidates[i] != 1 || used[j] != 1) {
            info->result = ORRE_TITLE_MATCH_AMBIGUOUS;
            continue;
        }
        info->matched_id = report->japanese[j].id;
        if (replace_title_image(live, english, &in[i], japanese, &out[j])) {
            info->result = ORRE_TITLE_MATCH_REPLACED;
            ++report->replaced;
        } else info->result = ORRE_TITLE_MATCH_LAYOUT;
    }
    return ORRE_TITLE_IMAGE_OK;
}

static void scan_bank(Search *search, const uint8_t *bytes, size_t size) {
    for (size_t at = 0; at + 24 <= size && !search->failed; at += 4) {
        const uint8_t *p = bytes + at;
        const size_t remaining = size - at;
        if (p[6] != 'J' || p[7] != 'P' || p[3] != search->font || be16(p) != search->group) continue;
        const unsigned count = be16(p+4);
        if (!count || 16u + count * 8u > remaining) continue;
        const uint32_t first = orre_read_be32(p+16);
        OrreXdMessageSource probe;
        if (!orre_xd_message_source(p, remaining, (search->group << 20) | first, &probe)) continue;
        // The last string by offset determines the copy size, regardless of key ordering.
        size_t max_offset = 0;
        uint32_t last_key = first;
        for (unsigned i = 0; i < count; ++i) {
            size_t offset = orre_read_be32(p+20+i*8);
            if (offset > max_offset) {
                max_offset = offset;
                last_key = orre_read_be32(p+16+i*8);
            }
        }
        if (!orre_xd_message_source(p, remaining, (search->group << 20) | last_key, &probe)) continue;
        const size_t bank_size = max_offset + probe.length + 2;
        const size_t record_size = 4 + bank_size;
        if (record_size > MaxCatalog - search->size) { search->failed = 1; return; }
        uint8_t *catalog = realloc(search->catalog, search->size + record_size);
        if (!catalog) { search->failed = 1; return; }
        search->catalog = catalog;
        orre_write_be32(catalog + search->size, (uint32_t)bank_size);
        memcpy(catalog + search->size + 4, p, bank_size);
        search->size += record_size;
        at += ((bank_size + 3) & ~(size_t)3) - 4;
    }
}

static void scan_dol(OrreDiscReader *disc, Search *search) {
    uint8_t word[4], header[0x100];
    if (!orre_disc_reader_read(disc, 0x420, word, sizeof word)) return;
    const uint64_t dol = orre_read_be32(word);
    if (!orre_disc_reader_read(disc, dol, header, sizeof header)) return;
    for (unsigned i = 7; i < 18 && !search->failed; ++i) {
        const size_t length = orre_read_be32(header+0x90+i*4);
        if (length < 24 || length > MaxSection) continue;
        uint8_t *bytes = malloc(length);
        if (!bytes) continue;
        if (orre_disc_reader_read(disc, dol + orre_read_be32(header+i*4), bytes, length))
            scan_bank(search, bytes, length);
        free(bytes);
    }
}

static void scan_rel(Search *search, const uint8_t *bytes, size_t size) {
    if (size < 0x40 || !orre_read_be32(bytes)) return;
    const unsigned sections = orre_read_be32(bytes+0x0c), table = orre_read_be32(bytes+0x10);
    const unsigned version = orre_read_be32(bytes+0x1c);
    if (!version || version > 3 || !sections || sections > 255 ||
        table < 0x40 || table > size || sections > (size-table)/8) return;
    for (unsigned section = 0; section < sections && !search->failed; ++section) {
        const uint8_t *row = bytes+table+section*8;
        const size_t offset = orre_read_be32(row), length = orre_read_be32(row+4);
        if (offset && !(offset & 1) && (offset & ~3u) >= table + sections * 8u &&
            offset <= size && length <= size - (offset & ~3u))
            scan_bank(search, bytes+(offset & ~3u), length);
    }
}

uint8_t *orre_xd_official_banks(OrreDiscReader *jp, OrreDiscReader *us, const OrreXdTextOrigin *origin,
                              unsigned group, unsigned font, size_t *size) {
    *size = 0;
    if (!jp || !origin || group > 0xfff || font > 1) return NULL;
    Search search = {.group = group, .font = font};
    OrreDiscFile archive, english;
    Member in, out;
    if (origin->kind == ORRE_XD_ORIGIN_DOL) {
        scan_dol(jp, &search);
    } else if (origin->kind == ORRE_XD_ORIGIN_REL &&
               orre_disc_reader_find(jp, "common.fsys", &archive) &&
               (fsys_member(jp, archive, 0, "common_rel", 0, &out) ||
                fsys_member(jp, archive, 0, "common.rel", 0, &out))) {
        uint8_t *rel = load_member(jp, archive, out);
        if (rel) { scan_rel(&search, rel, out.size); free(rel); }
    } else if (origin->kind == ORRE_XD_ORIGIN_FSYS && us && origin->archive[0] &&
               orre_disc_reader_find(us, origin->archive, &english) &&
               fsys_member(us, english, origin->resource, NULL, 0, &in) &&
               orre_disc_reader_find(jp, origin->archive, &archive) &&
               fsys_member(jp, archive, 0, in.name, in.type, &out)) {
        uint8_t *bytes = load_member(jp, archive, out);
        if (bytes) { scan_bank(&search, bytes, out.size); free(bytes); }
    }
    if (search.failed) { free(search.catalog); return NULL; }
    *size = search.size;
    return search.catalog;
}

int orre_xd_official_message(const uint8_t *catalog, size_t size, uint32_t key, OrreXdMessageSource *entry) {
    int found = 0;
    while (size >= 4) {
        const size_t length = orre_read_be32(catalog);
        catalog += 4;
        size -= 4;
        if (length < 24 || length > size) return 0;
        OrreXdMessageSource located;
        if (orre_xd_message_source(catalog, length, key, &located)) {
            if (found) return 0;
            *entry = located;
            found = 1;
        }
        catalog += length;
        size -= length;
    }
    return found && !size;
}

void *orre_xd_count_translation(void *official, void *pack, uint64_t count[ORRE_XD_TEXT_CHOICES]) {
    const unsigned choice = official ? ORRE_XD_TEXT_OFFICIAL : pack ? ORRE_XD_TEXT_PACK : ORRE_XD_TEXT_ENGLISH;
    ++count[choice];
    return official ? official : pack;
}

static int next_control(const uint8_t **text, size_t *size, const uint8_t **control) {
    while (*size >= 2) {
        const unsigned code = be16(*text);
        *text += 2;
        *size -= 2;
        if (!code) return 0;
        if (code != 0xffff) continue;
        if (!*size) return -1;
        const int payload = orre_xd_message_control_payload(**text);
        if (payload < 0 || *size < (unsigned)payload + 1) return -1;
        *control = *text;
        *text += payload + 1;
        *size -= payload + 1;
        return payload + 1;
    }
    return -1;
}

/* Pinned XD handlers that expand game data or affect game state.
 * Layout, ruby, font, color, sound, waits and page controls stay in the Japanese stream. */
static int meaning_control(unsigned code) {
    return (code >= 0x0d && code <= 0x37) || code == 0x39 ||
           (code >= 0x41 && code <= 0x51) || (code >= 0x55 && code <= 0x59) ||
           (code >= 0x5f && code <= 0x6c);
}

static unsigned argument_count(const uint8_t *text, size_t size, const uint8_t *control, int length) {
    unsigned count = 0;
    const uint8_t *other;
    int bytes;
    while ((bytes = next_control(&text, &size, &other)) > 0)
        if (bytes == length && !memcmp(control, other, (size_t)length)) ++count;
    return count;
}

int orre_xd_official_same_controls(const uint8_t *original, size_t original_size,
                                   const uint8_t *candidate, size_t candidate_size, OrreXdControlDifference *difference) {
    *difference = (OrreXdControlDifference){0};
    const uint8_t *text = original, *control;
    size_t size = original_size;
    int bytes;
    while ((bytes = next_control(&text, &size, &control)) > 0) {
        const unsigned code = *control;
        if (!meaning_control(code)) continue;
        ++difference->original[code];
        if (bytes > 1 && argument_count(original, original_size, control, bytes) !=
                         argument_count(candidate, candidate_size, control, bytes))
            difference->arguments_differ[code] = 1;
    }
    difference->malformed = bytes < 0;
    text = candidate;
    size = candidate_size;
    while ((bytes = next_control(&text, &size, &control)) > 0)
        if (meaning_control(*control)) ++difference->candidate[*control];
    if (bytes < 0) difference->malformed = 1;
    if (difference->malformed) return 0;
    for (unsigned code = 0; code < ORRE_XD_CONTROL_COUNT; ++code)
        if (difference->original[code] != difference->candidate[code] || difference->arguments_differ[code]) return 0;
    return 1;
}

int orre_xd_official_move_type_difference(uint32_t key, unsigned font, const OrreXdControlDifference *d) {
    // fightMenuWazaOutMsg prepares EV_STR_BUF0 with GSmsgGetGSchar of the move type.
    if (key != 0x4f6d || font || d->malformed || d->original[0x0d] || d->candidate[0x0d] != 1) return 0;
    for (unsigned code = 0; code < ORRE_XD_CONTROL_COUNT; ++code)
        if (d->arguments_differ[code] || (code != 0x0d && d->original[code] != d->candidate[code])) return 0;
    return 1;
}
