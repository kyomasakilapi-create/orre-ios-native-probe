#include "disc_policy.h"
#include <string.h>

int orre_import_policy(const OrreDiscLayout *layout, const OrreDiscRevision *revision, int official_source, int fixture) {
    if (!layout || !revision || memcmp(layout->game_id, revision->game_id, 7)) return 0;
    if (strcmp(revision->game_id, "GC6J01") && strcmp(revision->game_id, "GC6E01") &&
        strcmp(revision->game_id, "GXXE01") && strcmp(revision->game_id, "GXXJ01")) return 0;
    if ((!strcmp(revision->game_id, "GXXJ01")) != !!official_source) return 0;
    if (revision->disc_number || revision->revision) return 0;
    if (!fixture && layout->logical_size != UINT64_C(1459978240)) return 0;
    return layout->code_sections && layout->fst_entries && layout->physical_size &&
           (layout->rvz == 0 || layout->codec == 0 || layout->codec == 5);
}
