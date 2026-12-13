#ifndef ORRE_XD_OFFICIAL_TEXT_H
#define ORRE_XD_OFFICIAL_TEXT_H
#include "disc_reader.h"

enum { ORRE_XD_ORIGIN_UNKNOWN, ORRE_XD_ORIGIN_DOL, ORRE_XD_ORIGIN_REL, ORRE_XD_ORIGIN_FSYS };
typedef struct {
    unsigned kind, resource;
    char archive[128]; /* FSYS filename supplied by the running US game's resource loader */
} OrreXdTextOrigin;

/* Returns an owned copy of the unique bank in this source. A missing or ambiguous source returns NULL. */
uint8_t *orre_xd_official_bank(OrreDiscReader *jp, OrreDiscReader *us, const OrreXdTextOrigin *origin,
                              unsigned group, unsigned font, size_t *size);
int orre_xd_official_same_controls(const uint8_t *original, size_t original_size,
                                   const uint8_t *candidate, size_t candidate_size);
#endif
