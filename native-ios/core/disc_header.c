/* フォーマットの根拠：Dolphinのdocs/WiaAndRvz.md。実装コードは独立して作成した。 */
#include "disc_header.h"
#include <stdio.h>
#include <string.h>

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

int orre_disc_identify(const unsigned char *prefix, size_t length, uint64_t file_size, OrreDiscInfo *info) {
    if (!info) return 0;
    memset(info, 0, sizeof(*info));
    if (!prefix || length < 32) return 0;
    size_t disc_offset = 0;
    if (!memcmp(prefix, "RVZ\1", 4)) {
        /* 0x48バイトのヘッダー1と、ヘッダー2冒頭16バイトの後に原作の先頭0x80バイトがある。 */
        if (length < 0xd8) return 0;
        uint32_t header2_size = be32(prefix + 12);
        if (header2_size < 0x90 || be32(prefix + 0x48) != 1) return 0;
        uint64_t declared_size = be64(prefix + 44);
        if (declared_size < UINT64_C(0x48) + header2_size || (file_size && declared_size != file_size)) return 0;
        info->decoded_size = be64(prefix + 36);
        if (info->decoded_size < 0x80) return 0;
        info->rvz = 1;
        disc_offset = 0x58;
    } else {
        info->decoded_size = file_size;
        if (file_size && file_size < 0x80) return 0;
    }
    if (be32(prefix + disc_offset + 28) != UINT32_C(0xc2339f3d)) return 0;
    for (size_t i = 0; i < 6; ++i) {
        unsigned char c = prefix[disc_offset + i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
        info->game_id[i] = (char)c;
    }
    info->game_id[6] = 0;
    if (!memcmp(info->game_id, "GC6", 3)) info->game = 1;
    if (!memcmp(info->game_id, "GXX", 3)) info->game = 2;
    switch (info->game_id[3]) {
        case 'J': info->region = 1; break;
        case 'E': info->region = 2; break;
        case 'P': info->region = 3; break;
    }
    info->native_input_candidate = !strcmp(info->game_id, "GC6E01") || !strcmp(info->game_id, "GXXE01");
    return 1;
}

static void put32(unsigned char *p, uint32_t value) { p[0] = (unsigned char)(value >> 24); p[1] = (unsigned char)(value >> 16); p[2] = (unsigned char)(value >> 8); p[3] = (unsigned char)value; }
static void put64(unsigned char *p, uint64_t value) { put32(p, (uint32_t)(value >> 32)); put32(p + 4, (uint32_t)value); }

int orre_disc_header_self_test(char *message, size_t capacity) {
    unsigned char prefix[512] = {0};
    OrreDiscInfo info;
    int passed = 0;
#define CHECK(condition) do { if (!(condition)) { snprintf(message, capacity, "ディスク識別の検証に失敗しました（行%d）。", __LINE__); return 0; } ++passed; } while (0)
    /* 実際のゲームデータではなく、ヘッダー仕様だけの合成データを使う。 */
    memcpy(prefix, "GC6J01", 6); put32(prefix + 28, UINT32_C(0xc2339f3d));
    CHECK(orre_disc_identify(prefix, sizeof(prefix), 1459978240, &info) && info.game == 1 && info.region == 1 && !info.rvz);
    CHECK(!info.native_input_candidate && !strcmp(info.game_id, "GC6J01"));
    memcpy(prefix, "GXXE01", 6);
    CHECK(orre_disc_identify(prefix, sizeof(prefix), 1459978240, &info) && info.game == 2 && info.native_input_candidate);
    CHECK(!orre_disc_identify(prefix, 31, 1459978240, &info));
    CHECK(!orre_disc_identify(prefix, sizeof(prefix), 64, &info));
    prefix[28] = 0;
    CHECK(!orre_disc_identify(prefix, sizeof(prefix), 1459978240, &info));
    memset(prefix, 0, sizeof(prefix));
    memcpy(prefix, "RVZ\1", 4); put32(prefix + 12, 0xdc); put64(prefix + 36, 1459978240); put64(prefix + 44, 4096);
    put32(prefix + 0x48, 1); memcpy(prefix + 0x58, "GXXE01", 6); put32(prefix + 0x58 + 28, UINT32_C(0xc2339f3d));
    CHECK(orre_disc_identify(prefix, sizeof(prefix), 4096, &info) && info.rvz && info.game == 2 && info.region == 2 && info.native_input_candidate);
    CHECK(info.decoded_size == 1459978240);
    CHECK(!orre_disc_identify(prefix, 128, 4096, &info));
    CHECK(!orre_disc_identify(prefix, sizeof(prefix), 4095, &info));
    put32(prefix + 12, 1);
    CHECK(!orre_disc_identify(prefix, sizeof(prefix), 4096, &info));
    put32(prefix + 12, 0xdc); prefix[0x58] = 0xff;
    CHECK(!orre_disc_identify(prefix, sizeof(prefix), 4096, &info));
    snprintf(message, capacity, "ISO/RVZのヘッダー識別：%d項目成功。ディスク全体の内容照合は未実装です。", passed);
    return passed == 12;
#undef CHECK
}
