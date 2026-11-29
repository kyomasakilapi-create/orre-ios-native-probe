#ifndef ORRE_DISC_HEADER_H
#define ORRE_DISC_HEADER_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char game_id[7];
    int rvz;
    int game;    /* 1: Colosseum、2: XD、0: その他 */
    int region;  /* 1: 日本、2: 米国、3: 欧州、0: その他 */
    int native_input_candidate;
    uint64_t decoded_size;
} OrreDiscInfo;

/* ヘッダーの構造確認のみ。ディスク全体の正当性や内容の一致を保証しない。 */
int orre_disc_identify(const unsigned char *prefix, size_t prefix_size, uint64_t file_size, OrreDiscInfo *info);
int orre_disc_header_self_test(char *message, size_t capacity);
#endif
