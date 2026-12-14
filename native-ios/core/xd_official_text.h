#ifndef ORRE_XD_OFFICIAL_TEXT_H
#define ORRE_XD_OFFICIAL_TEXT_H
#include "disc_reader.h"
#include "xd_message_source.h"

enum { ORRE_XD_ORIGIN_UNKNOWN, ORRE_XD_ORIGIN_DOL, ORRE_XD_ORIGIN_REL, ORRE_XD_ORIGIN_FSYS };
typedef struct {
    unsigned kind, resource;
    char archive[128]; /* FSYS filename supplied by the running US game's resource loader */
} OrreXdTextOrigin;

/* An owned catalog of matching banks from one source, cached by group and font. */
uint8_t *orre_xd_paired_member(OrreDiscReader *jp, OrreDiscReader *us, const char *archive,
    uint32_t resource, uint8_t **english, size_t *english_size, size_t *japanese_size);
uint32_t orre_xd_trainer_name_key(const uint8_t *english, size_t english_size,
    const uint8_t *japanese, size_t japanese_size, unsigned row, unsigned english_key);
int orre_xd_plain_name(const uint8_t *text, size_t size, unsigned limit);
enum { ORRE_XD_TITLE_IMAGES = 30 };
typedef enum { ORRE_TITLE_IMAGE_OK, ORRE_TITLE_IMAGE_LAYOUT, ORRE_TITLE_IMAGE_COUNT } OrreXdTitleImageResult;
enum { ORRE_TITLE_MATCH_NONE, ORRE_TITLE_MATCH_AMBIGUOUS, ORRE_TITLE_MATCH_LAYOUT, ORRE_TITLE_MATCH_REPLACED,
       ORRE_TITLE_MATCH_SHAPE, ORRE_TITLE_MATCH_SHAPE_UNSAFE, ORRE_TITLE_MATCH_ARCHIVE,
       ORRE_TITLE_MATCH_RESIZED, ORRE_TITLE_MATCH_FORMAT, ORRE_TITLE_MATCH_PAYLOAD };
typedef struct {
    unsigned id, tag, width, height, format, shape, fills, matched_id, result;
} OrreXdTitleImageInfo;
typedef struct {
    unsigned english_count, japanese_count, replaced;
    OrreXdTitleImageInfo english[ORRE_XD_TITLE_IMAGES], japanese[ORRE_XD_TITLE_IMAGES];
} OrreXdTitleImageReport;
OrreXdTitleImageResult orre_xd_title_images(uint8_t *live, size_t capacity, const uint8_t *english, size_t english_size,
    const uint8_t *japanese, size_t japanese_size, OrreXdTitleImageReport *report);
uint8_t *orre_xd_official_banks(OrreDiscReader *jp, OrreDiscReader *us, const OrreXdTextOrigin *origin,
                              unsigned group, unsigned font, size_t *size);
/* Reject duplicate keys in separate banks. The returned slice borrows the catalog. */
int orre_xd_official_message(const uint8_t *catalog, size_t size, uint32_t key, OrreXdMessageSource *entry);
enum { ORRE_XD_TEXT_OFFICIAL, ORRE_XD_TEXT_PACK, ORRE_XD_TEXT_ENGLISH, ORRE_XD_TEXT_CHOICES };
/* Count the returned source once, including when NULL tells the original to use English. */
void *orre_xd_count_translation(void *official, void *pack, uint64_t count[ORRE_XD_TEXT_CHOICES]);

enum { ORRE_XD_CONTROL_COUNT = 0x6f };
typedef struct {
    uint32_t original[ORRE_XD_CONTROL_COUNT], candidate[ORRE_XD_CONTROL_COUNT];
    uint8_t arguments_differ[ORRE_XD_CONTROL_COUNT];
    int malformed;
} OrreXdControlDifference;
int orre_xd_official_same_controls(const uint8_t *original, size_t original_size,
                                   const uint8_t *candidate, size_t candidate_size, OrreXdControlDifference *difference);
int orre_xd_official_move_type_difference(uint32_t key, unsigned font, const OrreXdControlDifference *difference);
#endif
